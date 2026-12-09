#include "StemEngine.h"
#include "StemSeparator.h"
#include "Deck.h"
#import <CoreML/CoreML.h>
#import <Foundation/Foundation.h>

static NSString* toNS (const juce::String& s) { return [NSString stringWithUTF8String: s.toRawUTF8()]; }
static juce::String fromNS (NSString* s) { return s != nil ? juce::String::fromUTF8 ([s UTF8String]) : juce::String(); }

// ---- Model geometry (htdemucs, must match Tools/export_coreml.py) ----
namespace
{
constexpr int kSR = 44100;
constexpr int kSeg = 343980;                    // 7.8 s training segment
constexpr int kHop = 1024, kFFT = 4096, kBins = 2048;
constexpr int kFrames = (kSeg + kHop - 1) / kHop;   // 336
constexpr int kSources = 4;                     // model order: drums, bass, other, vocals
constexpr int kStride = (int) (0.75 * kSeg);    // 25% overlap, like Demucs' default
constexpr int kPad = kHop / 2 * 3;              // 1536
constexpr int kExtra = kFrames * kHop - kSeg;   // right padding up to a whole number of hops
constexpr int kPadLen = kSeg + 2 * kPad + kExtra;        // 347136
constexpr int kCtrLen = kPadLen + kFFT;                  // + centre padding (n_fft/2 each side)

inline int reflectIndex (int i, int n)   // torch 'reflect' padding (edge sample not repeated)
{
    while (i < 0 || i >= n) { if (i < 0) i = -i; if (i >= n) i = 2 * (n - 1) - i; }
    return i;
}

// Demucs blends overlapping segments with a triangular weight
inline float segWeight (int i) { return (float) (i < kSeg / 2 ? i + 1 : kSeg - i) / (float) (kSeg / 2); }
}

struct StemEngine::Impl
{
    MLModel* model = nil;
    juce::dsp::FFT fft { 12 };
    std::vector<float> window, fftBuf;
    float invScale = 1.f;   // turns JUCE's inverse into an unnormalised irfft

    Impl()
    {
        window.resize (kFFT);
        for (int n = 0; n < kFFT; ++n) window[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) kFFT);
        fftBuf.resize (2 * kFFT);
        // Calibrate JUCE's inverse scaling once: forward is unnormalised; find what inverse(forward(x)) returns
        std::fill (fftBuf.begin(), fftBuf.end(), 0.f);
        fftBuf[3] = 1.f;
        fft.performRealOnlyForwardTransform (fftBuf.data());
        fft.performRealOnlyInverseTransform (fftBuf.data());
        invScale = (float) kFFT / fftBuf[3];   // inverse(forward(x)) = r*x  ->  irfft_unnorm = inverse * N / r
    }
    ~Impl() { if (model != nil) { [model release]; model = nil; } }
};

StemEngine::StemEngine() : impl (std::make_unique<Impl>()) {}
StemEngine::~StemEngine() = default;

juce::File StemEngine::modelPackage()
{
    return StemSeparator::engineFolder().getChildFile ("models/htdemucs.mlpackage");
}

bool StemEngine::load (juce::String& err)
{
    if (impl->model != nil) return true;
    @autoreleasepool
    {
        const auto pkg = modelPackage();
        if (! pkg.isDirectory()) { err = "stem model missing (run Tools/export_coreml.py)"; return false; }
        auto compiled = pkg.getSiblingFile ("htdemucs.mlmodelc");
        NSError* e = nil;
        if (! compiled.isDirectory() || compiled.getLastModificationTime() < pkg.getLastModificationTime())
        {
            NSURL* src = [NSURL fileURLWithPath: toNS (pkg.getFullPathName())];
            NSURL* tmp = [MLModel compileModelAtURL: src error: &e];
            if (tmp == nil) { err = "can't compile stem model: " + fromNS ([e localizedDescription]); return false; }
            compiled.deleteRecursively();
            juce::File (fromNS ([tmp path])).moveFileTo (compiled);
        }
        MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
        cfg.computeUnits = MLComputeUnitsCPUAndGPU;   // measured fastest for this model; keeps exact float32 maths
        NSURL* url = [NSURL fileURLWithPath: toNS (compiled.getFullPathName())];
        MLModel* m = [MLModel modelWithContentsOfURL: url configuration: cfg error: &e];
        [cfg release];
        if (m == nil) { err = "can't load stem model: " + fromNS ([e localizedDescription]); return false; }
        impl->model = [m retain];
    }
    return true;
}

namespace
{
// Read element i (flattened logical index over 'shape') from an MLMultiArray honouring its strides
struct ArrayView
{
    const void* data = nullptr;
    bool half = false;
    std::vector<long> shape, strides;
    float at (std::initializer_list<long> idx) const
    {
        long off = 0; size_t k = 0;
        for (auto v : idx) off += v * strides[k++];
        return half ? (float) ((const __fp16*) data)[off] : ((const float*) data)[off];
    }
};
}

bool StemEngine::separate (SampleData& target, std::function<double()> playhead, std::function<bool()> shouldExit,
                           std::function<void (float)> progress, juce::String& err)
{
    if (! load (err)) return false;
    auto& I = *impl;
    const int srcLen = target.length();
    if (srcLen <= 0) { err = "empty track"; return false; }

    // ---- Model-rate input (44.1 kHz). Other rates are resampled in and out (non-progressive). ----
    const bool native = std::abs (target.sampleRate - kSR) < 0.5;
    const double ratio = target.sampleRate / (double) kSR;
    juce::AudioBuffer<float> resampled;
    const float* in[2];
    int len = srcLen;
    if (native) { in[0] = target.buffer.getReadPointer (0); in[1] = target.buffer.getReadPointer (1); }
    else
    {
        len = (int) ((double) srcLen / ratio) - 4;
        resampled.setSize (2, len);
        for (int c = 0; c < 2; ++c) { juce::LagrangeInterpolator li; li.process (ratio, target.buffer.getReadPointer (c), resampled.getWritePointer (c), len); }
        in[0] = resampled.getReadPointer (0); in[1] = resampled.getReadPointer (1);
    }

    // Global normalisation like `demucs.separate` (mono reference mean/std)
    double sum = 0, sum2 = 0;
    for (int i = 0; i < len; ++i) { const double m = 0.5 * (in[0][i] + in[1][i]); sum += m; sum2 += m * m; }
    const float gMean = (float) (sum / len);
    const float gStd = (float) std::sqrt (juce::jmax (1.0e-12, (sum2 - sum * sum / len) / juce::jmax (1, len - 1)));
    const float gInv = 1.f / (gStd + 1.0e-8f);

    // Accumulators. Native rate: write straight into the target stems (0 = vocals, 1 = drums, 2 = bass+other).
    juce::AudioBuffer<float> acc;
    // 3 = the model's bass alone, full range (for the KIT); bass + other minus it = the rest (kitOther)
    juce::AudioBuffer<float>* outBuf[4];
    if (native) { outBuf[0] = &target.stems[0]; outBuf[1] = &target.stems[1]; outBuf[2] = &target.stems[2]; outBuf[3] = &target.kitBass; }
    else
    {
        acc.setSize (8, len); acc.clear();
    }
    auto accPtr = [&] (int which, int ch) -> float*
    {
        return native ? outBuf[which]->getWritePointer (ch) : acc.getWritePointer (which * 2 + ch);
    };

    const int numSegs = juce::jmax (1, (len + kStride - 1) / kStride);
    std::vector<uint8_t> segDone ((size_t) numSegs, 0);
    const int numBlocks = (len + SampleData::stemBlock - 1) / SampleData::stemBlock;
    std::vector<uint8_t> blockDone ((size_t) numBlocks, 0);
    int segsFinished = 0;

    auto segLen = [&] (int k) { return juce::jmin (kSeg, len - k * kStride); };

    // ---- CoreML input buffers ----
    NSError* e = nil;
    MLMultiArray* mixArr = [[MLMultiArray alloc] initWithShape: @[ @1, @2, @(kSeg) ] dataType: MLMultiArrayDataTypeFloat32 error: &e];
    MLMultiArray* specArr = [[MLMultiArray alloc] initWithShape: @[ @1, @4, @(kBins), @(kFrames) ] dataType: MLMultiArrayDataTypeFloat32 error: &e];
    if (mixArr == nil || specArr == nil) { err = "out of memory"; [mixArr release]; [specArr release]; return false; }
    struct Releaser { MLMultiArray* a; MLMultiArray* b; ~Releaser() { [a release]; [b release]; } } releaser { mixArr, specArr };
    float* mix = (float*) mixArr.dataPointer;
    float* spec = (float*) specArr.dataPointer;
    const long mixStride = [mixArr.strides[1] longValue];
    const long specCh = [specArr.strides[1] longValue], specF = [specArr.strides[2] longValue], specT = [specArr.strides[3] longValue];

    std::vector<float> ctr ((size_t) kCtrLen);
    std::vector<float> ola ((size_t) kCtrLen), env ((size_t) kCtrLen);
    // window envelope is identical for every segment: sum of window^2 over frames (centre coordinates)
    {
        std::fill (env.begin(), env.end(), 0.f);
        for (int t = 0; t < kFrames + 4; ++t)
            for (int n = 0; n < kFFT; ++n) env[(size_t) (t * kHop + n)] += I.window[(size_t) n] * I.window[(size_t) n];
    }

    juce::dsp::LinkwitzRileyFilter<float> xo;
    xo.prepare ({ (double) kSR, 512, 2 });
    xo.setCutoffFrequency (Params::stemCrossoverHz);

    // ---- Finalise every block whose covering segments are all done ----
    auto finalizeRange = [&] (int a, int b)   // sample range [a, b), native rate only
    {
        // normalise the overlap-add by the summed segment weights
        for (int n = a; n < b; ++n)
        {
            float sw = 0.f;
            const int kHi = n / kStride;
            for (int k = juce::jmax (0, (n - kSeg) / kStride); k <= juce::jmin (numSegs - 1, kHi); ++k)
            {
                const int i = n - k * kStride;
                if (i >= 0 && i < segLen (k)) sw += segWeight (i);
            }
            const float inv = sw > 0.f ? 1.f / sw : 0.f;
            for (int w = 0; w < 4; ++w)
                for (int c = 0; c < 2; ++c) accPtr (w, c)[n] *= inv;
        }
        // bass+other -> Bass (<230 Hz) and Music (>230 Hz); warm the crossover on the finished audio just before
        xo.reset();
        const int warm = juce::jmax (0, a - 11025);
        for (int n = warm; n < a; ++n)
            if (target.stemReadyAt (n))
                for (int c = 0; c < 2; ++c) { float lo, hi; xo.processSample (c, target.stems[2].getSample (c, n) + target.stems[3].getSample (c, n), lo, hi); }
        for (int c = 0; c < 2; ++c)
        {
            float* rest = target.stems[2].getWritePointer (c);
            float* music = target.stems[3].getWritePointer (c);
            const float* kb = target.kitBass.getReadPointer (c);
            float* ko = target.kitOther.getWritePointer (c);
            for (int n = a; n < b; ++n) { float lo, hi; ko[n] = rest[n] - kb[n]; xo.processSample (c, rest[n], lo, hi); rest[n] = lo; music[n] = hi; }
        }
        target.updateStemPeaks (a, b);
    };

    auto finalizeAround = [&] (int k)
    {
        const int s0 = juce::jmax (0, k * kStride - kSeg), s1 = juce::jmin (len, k * kStride + 2 * kSeg);
        int runStart = -1;
        for (int bi = s0 / SampleData::stemBlock; bi <= juce::jmin (numBlocks - 1, s1 / SampleData::stemBlock) + 1; ++bi)
        {
            bool ok = false;
            if (bi < numBlocks && ! blockDone[(size_t) bi])
            {
                const int a = bi * SampleData::stemBlock, b = juce::jmin (len, a + SampleData::stemBlock);
                ok = true;
                for (int kk = juce::jmax (0, (a - kSeg) / kStride); kk <= juce::jmin (numSegs - 1, (b - 1) / kStride); ++kk)
                    if (kk * kStride < b && kk * kStride + segLen (kk) > a && ! segDone[(size_t) kk]) { ok = false; break; }
            }
            if (ok && runStart < 0) runStart = bi;
            if (! ok && runStart >= 0)
            {
                const int a = runStart * SampleData::stemBlock, b = juce::jmin (len, bi * SampleData::stemBlock);
                if (native) finalizeRange (a, b);
                for (int x = runStart; x < bi; ++x)
                {
                    blockDone[(size_t) x] = 1;
                    if (native) target.stemReady[(size_t) x].store (1, std::memory_order_release);
                }
                runStart = -1;
            }
        }
    };

    // ---- Main loop: always separate the next unfinished segment at / after the playhead ----
    while (segsFinished < numSegs)
    {
        if (shouldExit()) { err = "cancelled"; return false; }
        int k = -1;
        {
            const double ph = playhead ? playhead() / (native ? 1.0 : ratio) : 0.0;
            const int k0 = juce::jlimit (0, numSegs - 1, (int) (ph / kStride));
            for (int j = 0; j < numSegs && k < 0; ++j) { const int kk = (k0 + j) % numSegs; if (! segDone[(size_t) kk]) k = kk; }
        }

        @autoreleasepool
        {
            const int off = k * kStride, cl = segLen (k);
            // TensorChunk.padded(): centre the chunk inside a full segment using real neighbouring audio, zeros past the ends
            const int delta = kSeg - cl;
            const int start = off - delta / 2;
            for (int c = 0; c < 2; ++c)
            {
                float* dst = mix + c * mixStride;
                for (int i = 0; i < kSeg; ++i)
                {
                    const int n = start + i;
                    dst[i] = (n >= 0 && n < len) ? (in[c][n] - gMean) * gInv : 0.f;
                }
                // spectrogram: reflect-pad (Demucs' own padding, then STFT centre padding), Hann, ortho FFT
                for (int j = 0; j < kCtrLen; ++j) ctr[(size_t) j] = dst[reflectIndex (reflectIndex (j - kFFT / 2, kPadLen) - kPad, kSeg)];
                for (int t = 0; t < kFrames; ++t)
                {
                    const float* fr = ctr.data() + (size_t) ((t + 2) * kHop);
                    for (int n = 0; n < kFFT; ++n) I.fftBuf[(size_t) n] = fr[n] * I.window[(size_t) n];
                    std::fill (I.fftBuf.begin() + kFFT, I.fftBuf.end(), 0.f);
                    I.fft.performRealOnlyForwardTransform (I.fftBuf.data());
                    for (int f = 0; f < kBins; ++f)
                    {
                        spec[(c * 2) * specCh + f * specF + t * specT] = I.fftBuf[(size_t) (2 * f)] / 64.f;
                        spec[(c * 2 + 1) * specCh + f * specF + t * specT] = I.fftBuf[(size_t) (2 * f + 1)] / 64.f;
                    }
                }
            }

            MLDictionaryFeatureProvider* fp = [[MLDictionaryFeatureProvider alloc]
                initWithDictionary: @{ @"mix": [MLFeatureValue featureValueWithMultiArray: mixArr],
                                       @"spec": [MLFeatureValue featureValueWithMultiArray: specArr] } error: &e];
            id<MLFeatureProvider> outp = fp != nil ? [I.model predictionFromFeatures: fp error: &e] : nil;
            [fp release];
            if (outp == nil) { err = "stem model failed: " + fromNS (e != nil ? [e localizedDescription] : @"?"); return false; }
            MLMultiArray* fo = [outp featureValueForName: @"freq"].multiArrayValue;
            MLMultiArray* to = [outp featureValueForName: @"time"].multiArrayValue;
            if (fo == nil || to == nil) { err = "stem model gave no output"; return false; }

            auto view = [] (MLMultiArray* a)
            {
                ArrayView v; v.data = a.dataPointer; v.half = a.dataType == MLMultiArrayDataTypeFloat16;
                for (NSNumber* s in a.shape) v.shape.push_back ([s longValue]);
                for (NSNumber* s in a.strides) v.strides.push_back ([s longValue]);
                return v;
            };
            const ArrayView F = view (fo), T = view (to);   // F: 1,S,4,2048,336   T: 1,S,2,kSeg

            const int trim = delta / 2;   // centre_trim back to the chunk
            for (int s = 0; s < kSources; ++s)
            {
                // model sources: 0 drums, 1 bass, 2 other, 3 vocals -> 1 drums, 2 rest, 2 rest, 0 vocals
                const int dest = s == 0 ? 1 : (s == 3 ? 0 : 2);
                for (int c = 0; c < 2; ++c)
                {
                    // inverse spectrogram (frames padded by 2 zero frames each side, top bin zero)
                    std::fill (ola.begin(), ola.end(), 0.f);
                    for (int t = 0; t < kFrames; ++t)
                    {
                        for (int f = 0; f < kBins; ++f)
                        {
                            I.fftBuf[(size_t) (2 * f)] = F.at ({ 0, s, c * 2, f, t });
                            I.fftBuf[(size_t) (2 * f + 1)] = F.at ({ 0, s, c * 2 + 1, f, t });
                        }
                        I.fftBuf[(size_t) (2 * kBins)] = I.fftBuf[(size_t) (2 * kBins + 1)] = 0.f;
                        std::fill (I.fftBuf.begin() + 2 * kBins + 2, I.fftBuf.end(), 0.f);
                        I.fft.performRealOnlyInverseTransform (I.fftBuf.data());
                        float* o = ola.data() + (size_t) ((t + 2) * kHop);
                        const float sc = I.invScale / 64.f;   // unnormalised irfft, then ortho 1/sqrt(N)
                        for (int n = 0; n < kFFT; ++n) o[n] += I.fftBuf[(size_t) n] * sc * I.window[(size_t) n];
                    }
                    float* dst = accPtr (dest, c);
                    float* dstB = s == 1 ? accPtr (3, c) : nullptr;
                    for (int i = 0; i < cl; ++i)
                    {
                        const int si = trim + i;                       // index inside the model segment
                        const int ci = si + kPad + kFFT / 2;           // centre coordinates
                        const float e2 = env[(size_t) ci];
                        const float freqPart = e2 > 1.0e-11f ? ola[(size_t) ci] / e2 : 0.f;
                        const float y = (freqPart + T.at ({ 0, s, c, si })) * gStd + gMean;
                        dst[off + i] += segWeight (i) * y;
                        if (dstB != nullptr) dstB[off + i] += segWeight (i) * y;
                    }
                }
            }
        }

        segDone[(size_t) k] = 1;
        ++segsFinished;
        finalizeAround (k);
        const float p = (float) segsFinished / (float) numSegs;
        target.stemProgress = p * (native ? 1.f : 0.9f);
        if (progress) progress (target.stemProgress.load());
    }

    if (! native)
    {
        // whole track at 44.1 kHz: normalise, resample to the track's rate, then split bass/music
        for (int n = 0; n < len; ++n)
        {
            float sw = 0.f;
            for (int k = juce::jmax (0, (n - kSeg) / kStride); k <= juce::jmin (numSegs - 1, n / kStride); ++k)
            {
                const int i = n - k * kStride;
                if (i >= 0 && i < segLen (k)) sw += segWeight (i);
            }
            const float inv = sw > 0.f ? 1.f / sw : 0.f;
            for (int ch = 0; ch < 8; ++ch) acc.getWritePointer (ch)[n] *= inv;
        }
        for (int w = 0; w < 4; ++w)
            for (int c = 0; c < 2; ++c)
            {
                juce::LagrangeInterpolator li;
                const int outN = juce::jmin (srcLen, (int) (len * ratio) - 4);
                if (outN > 0) li.process (1.0 / ratio, acc.getReadPointer (w * 2 + c), (w < 3 ? target.stems[(size_t) w] : target.kitBass).getWritePointer (c), outN);
            }
        juce::dsp::LinkwitzRileyFilter<float> x2;
        x2.prepare ({ target.sampleRate, 512, 2 });
        x2.setCutoffFrequency (Params::stemCrossoverHz);
        for (int c = 0; c < 2; ++c)
        {
            float* rest = target.stems[2].getWritePointer (c);
            float* music = target.stems[3].getWritePointer (c);
            const float* kb = target.kitBass.getReadPointer (c);
            float* ko = target.kitOther.getWritePointer (c);
            for (int n = 0; n < srcLen; ++n) { float lo, hi; ko[n] = rest[n] - kb[n]; x2.processSample (c, rest[n], lo, hi); rest[n] = lo; music[n] = hi; }
        }
        target.updateStemPeaks (0, srcLen);
        for (int i = 0; i < target.stemReadyBlocks; ++i) target.stemReady[(size_t) i].store (1, std::memory_order_release);
    }
    target.stemProgress = 1.f;
    if (progress) progress (1.f);
    return true;
}
