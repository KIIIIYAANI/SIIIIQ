#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "Deck.h"

// All master effects. Each one fades in/out smoothly via its own enable ramp so
// toggling from MIDI never clicks. Delay/reverb are "send" style so tails ring out.

namespace fx
{
struct Ramp
{
    float value = 0.f, step = 0.f;
    void prepare (double sr, double secs = 0.015) { step = (float) (1.0 / (sr * secs)); }
    float next (bool on) { value = on ? juce::jmin (1.f, value + step) : juce::jmax (0.f, value - step); return value; }
    bool idle (bool on) const { return ! on && value <= 0.f; }
};

// Circular stereo delay line with fractional read
struct DelayLine
{
    std::vector<float> l, r;
    int size = 1, w = 0;
    void prepare (int n) { size = n; l.assign ((size_t) n, 0.f); r.assign ((size_t) n, 0.f); w = 0; }
    void push (float a, float b) { l[(size_t) w] = a; r[(size_t) w] = b; if (++w >= size) w = 0; }
    float read (const std::vector<float>& buf, double delay) const
    {
        double p = (double) w - 1.0 - delay;
        while (p < 0) p += size;
        int i0 = (int) p; float t = (float) (p - i0);
        int i1 = i0 + 1; if (i1 >= size) i1 = 0;
        return buf[(size_t) i0] + (buf[(size_t) i1] - buf[(size_t) i0]) * t;
    }
};

// Two-tap granular pitch shifter (also used by Melt)
struct PitchShifter
{
    DelayLine dl;
    double phase = 0.0, window = 2048.0, ratio = 1.0, sr = 44100.0;
    void prepare (double sampleRate) { sr = sampleRate; dl.prepare ((int) (sampleRate * 0.5)); window = sampleRate * 0.06; }
    void process (float inL, float inR, float& outL, float& outR, double windowSecs, double modDelay = 0.0)
    {
        dl.push (inL, inR);
        window = juce::jlimit (64.0, sr * 0.2, windowSecs * sr);
        phase += (1.0 - ratio) / window;
        while (phase >= 1.0) phase -= 1.0;
        while (phase < 0.0) phase += 1.0;
        double p2 = phase + 0.5; if (p2 >= 1.0) p2 -= 1.0;
        const double d1 = phase * window + 2.0 + modDelay, d2 = p2 * window + 2.0 + modDelay;
        const float g1 = (float) std::sin (juce::MathConstants<double>::pi * phase);
        const float g2 = (float) std::sin (juce::MathConstants<double>::pi * p2);
        outL = dl.read (dl.l, d1) * g1 + dl.read (dl.l, d2) * g2;
        outR = dl.read (dl.r, d1) * g1 + dl.read (dl.r, d2) * g2;
        outL *= 0.75f; outR *= 0.75f; // sin windows overlap-sum is ~1.27
    }
    bool wrapped (double prevPhase) const { return std::abs (phase - prevPhase) > 0.5; }
};

//==============================================================================
struct PitchDistort
{
    Ramp ramp; PitchShifter ps; juce::Random rng; double jitterSemis = 0.0; double lastPhase = 0.0;
    void prepare (double sr) { ramp.prepare (sr); ps.prepare (sr); }
    void process (float* L, float* R, int n, bool on, float semis, float jitter, float mix)
    {
        if (ramp.idle (on)) return;
        for (int i = 0; i < n; ++i)
        {
            const float e = ramp.next (on) * mix;
            ps.ratio = std::pow (2.0, (semis + jitterSemis) / 12.0);
            float a, b;
            ps.process (L[i], R[i], a, b, 0.03 + jitter * 0.09);
            if (ps.wrapped (lastPhase)) jitterSemis = (rng.nextDouble() * 2.0 - 1.0) * jitter * 7.0;
            lastPhase = ps.phase;
            L[i] += (a - L[i]) * e;
            R[i] += (b - R[i]) * e;
        }
    }
};

//==============================================================================
struct Distort
{
    Ramp ramp; float holdL = 0, holdR = 0; double holdCount = 0;
    void prepare (double sr) { ramp.prepare (sr); }
    void process (float* L, float* R, int n, bool on, float drive, float crush, float mix)
    {
        if (ramp.idle (on)) return;
        const float g = 1.f + drive * drive * 40.f;
        const float comp = 1.f / std::tanh (juce::jmin (g, 3.f));
        const float bits = 16.f - crush * 13.f;
        const float q = std::pow (2.f, bits - 1.f);
        const double holdLen = 1.0 + crush * crush * 30.0;
        for (int i = 0; i < n; ++i)
        {
            const float e = ramp.next (on) * mix;
            if (++holdCount >= holdLen) { holdCount -= holdLen; holdL = L[i]; holdR = R[i]; }
            float a = crush > 0.001f ? holdL : L[i];
            float b = crush > 0.001f ? holdR : R[i];
            a = std::tanh (a * g + 0.1f * drive) - std::tanh (0.1f * drive); // slight asymmetry = even harmonics
            b = std::tanh (b * g + 0.1f * drive) - std::tanh (0.1f * drive);
            a *= comp; b *= comp;
            if (crush > 0.001f) { a = std::round (a * q) / q; b = std::round (b * q) / q; }
            L[i] += (a - L[i]) * e;
            R[i] += (b - R[i]) * e;
        }
    }
};

//==============================================================================
struct Gate
{
    Ramp ramp; float env = 1.f, coef = 0.f; juce::Random rng; long long lastStep = -1; bool randOpen = true;
    void prepare (double sr) { ramp.prepare (sr); coef = (float) (1.0 - std::exp (-1.0 / (0.002 * sr))); }
    void process (float* L, float* R, int n, bool on, float rateBeats, int pattern, float depth, const BeatContext& ctx)
    {
        if (ramp.idle (on)) return;
        static const juce::uint16 patterns[] = { 0xFFFF, 0xB6DB, 0xEEAA, 0x5555, 0 };
        const double stepBeats = juce::jmax (1.0 / 64.0, (double) rateBeats);
        for (int i = 0; i < n; ++i)
        {
            const double beat = ctx.beatPos + i * ctx.beatsPerSample;
            const long long step = (long long) std::floor (beat / stepBeats);
            const double frac = beat / stepBeats - (double) step;
            bool open;
            if (pattern == 4)
            {
                if (step != lastStep) { lastStep = step; randOpen = rng.nextFloat() < 0.55f; }
                open = randOpen && frac < 0.7;
            }
            else
            {
                const int idx = (int) (((step % 16) + 16) % 16);
                open = ((patterns[juce::jlimit (0, 3, pattern)] >> (15 - idx)) & 1) != 0 && frac < 0.6;
            }
            const float target = open ? 1.f : 1.f - depth;
            env += (target - env) * coef;
            const float e = ramp.next (on);
            const float g = 1.f + (env - 1.f) * e;
            L[i] *= g; R[i] *= g;
        }
    }
};

//==============================================================================
// Melt: sagging pitch + tape wow/flutter + darkening lowpass
struct Melt
{
    Ramp ramp; PitchShifter ps; double lfo = 0.0, flutter = 0.0, sr = 44100.0; float lpL = 0, lpR = 0;
    juce::Random rng; float flutterTarget = 0.f, flutterVal = 0.f;
    void prepare (double s) { sr = s; ramp.prepare (s); ps.prepare (s); }
    void process (float* L, float* R, int n, bool on, float amt, float wob, float mix)
    {
        if (ramp.idle (on)) return;
        ps.ratio = std::pow (2.0, -(amt * 3.0) / 12.0);
        const double lfoInc = (0.2 + wob * 3.0) / sr;
        const float cutoff = 18000.f * std::pow (0.04f, amt);
        const float a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / sr));
        for (int i = 0; i < n; ++i)
        {
            const float e = ramp.next (on) * mix;
            lfo += lfoInc; if (lfo >= 1.0) lfo -= 1.0;
            if (rng.nextFloat() < 0.0005f) flutterTarget = rng.nextFloat() * 2.f - 1.f;
            flutterVal += (flutterTarget - flutterVal) * 0.0005f;
            const double mod = (std::sin (juce::MathConstants<double>::twoPi * lfo) + 1.0) * wob * 0.008 * sr
                               + (flutterVal + 1.0) * wob * 0.002 * sr;
            float x, y;
            ps.process (L[i], R[i], x, y, 0.08, mod);
            lpL += (x - lpL) * a; lpR += (y - lpR) * a;
            L[i] += (lpL - L[i]) * e;
            R[i] += (lpR - R[i]) * e;
        }
    }
};

//==============================================================================
// Freeze: captures the last moment and sustains it with overlapping jittered grains
struct Freeze
{
    static constexpr int numGrains = 4;
    Ramp ramp; std::vector<float> histL, histR, capL, capR; int histW = 0, histSize = 1, capLen = 1;
    bool wasOn = false; double sr = 44100.0; juce::Random rng;
    struct Grain { double start = 0, phase = 0; } grains[numGrains];
    double grainLen = 4096;
    void prepare (double s)
    {
        sr = s; ramp.prepare (s, 0.04);
        histSize = (int) (s * 2.0);
        histL.assign ((size_t) histSize, 0.f); histR.assign ((size_t) histSize, 0.f);
        capL.assign ((size_t) histSize, 0.f); capR.assign ((size_t) histSize, 0.f);
    }
    void process (float* L, float* R, int n, bool on, float size, float jitter, float mix)
    {
        if (on && ! wasOn)
        {
            capLen = juce::jlimit (256, histSize - 1, (int) ((0.05 + size * 0.9) * sr));
            for (int k = 0; k < capLen; ++k)
            {
                int idx = histW - capLen + k; if (idx < 0) idx += histSize;
                capL[(size_t) k] = histL[(size_t) idx]; capR[(size_t) k] = histR[(size_t) idx];
            }
            grainLen = juce::jmax (128.0, capLen * 0.5);
            for (int g = 0; g < numGrains; ++g) { grains[g].phase = (double) g / numGrains; grains[g].start = 0; }
        }
        wasOn = on;
        for (int i = 0; i < n; ++i)
        {
            histL[(size_t) histW] = L[i]; histR[(size_t) histW] = R[i];
            if (++histW >= histSize) histW = 0;
            if (ramp.idle (on)) continue;
            const float e = ramp.next (on) * mix;
            float a = 0, b = 0;
            for (auto& g : grains)
            {
                const double w = std::sin (juce::MathConstants<double>::pi * g.phase);
                int idx = (int) (g.start + g.phase * grainLen) % capLen;
                a += (float) (w * w) * capL[(size_t) idx];
                b += (float) (w * w) * capR[(size_t) idx];
                g.phase += 1.0 / grainLen;
                if (g.phase >= 1.0)
                {
                    g.phase -= 1.0;
                    g.start = rng.nextDouble() * jitter * (capLen - grainLen);
                    if (g.start < 0) g.start = 0;
                }
            }
            a *= 2.f / numGrains; b *= 2.f / numGrains;
            L[i] += (a - L[i]) * e;
            R[i] += (b - R[i]) * e;
        }
    }
};

//==============================================================================
struct PingPong
{
    Ramp ramp; DelayLine dl; double sr = 44100.0, smoothDelay = 0.0; float lpL = 0, lpR = 0;
    void prepare (double s) { sr = s; ramp.prepare (s, 0.03); dl.prepare ((int) (s * 16.5)); /* 8 beats at 30 BPM */ }
    void process (float* L, float* R, int n, bool on, float timeBeats, float fb, float mix, const BeatContext& ctx)
    {
        const double target = juce::jmin ((double) dl.size - 4.0, (double) timeBeats * 60.0 / ctx.bpm * sr);
        if (smoothDelay <= 0.0) smoothDelay = target;
        for (int i = 0; i < n; ++i)
        {
            smoothDelay += (target - smoothDelay) * 0.0005;
            const float e = ramp.next (on);
            const float dL = dl.read (dl.l, smoothDelay), dR = dl.read (dl.r, smoothDelay);
            lpL += (dL - lpL) * 0.35f; lpR += (dR - lpR) * 0.35f;
            const float mono = (L[i] + R[i]) * 0.5f * e;
            dl.push (mono + lpR * fb, lpL * fb); // cross-feed: L->R->L
            L[i] += dL * mix;
            R[i] += dR * mix;
        }
    }
};

//==============================================================================
struct Reverb
{
    Ramp ramp; juce::Reverb verb; std::vector<float> wl, wr;
    void prepare (double sr, int maxBlock) { ramp.prepare (sr, 0.03); verb.setSampleRate (sr); wl.resize ((size_t) maxBlock); wr.resize ((size_t) maxBlock); }
    void process (float* L, float* R, int n, bool on, float size, float damp, float mix)
    {
        juce::Reverb::Parameters p; p.roomSize = size; p.damping = damp; p.wetLevel = 1.f; p.dryLevel = 0.f; p.width = 1.f;
        verb.setParameters (p);
        if ((size_t) n > wl.size()) { wl.resize ((size_t) n); wr.resize ((size_t) n); }
        for (int i = 0; i < n; ++i) { const float e = ramp.next (on); wl[(size_t) i] = L[i] * e; wr[(size_t) i] = R[i] * e; }
        verb.processStereo (wl.data(), wr.data(), n);
        for (int i = 0; i < n; ++i) { L[i] += wl[(size_t) i] * mix * 0.5f; R[i] += wr[(size_t) i] * mix * 0.5f; }
    }
};

// Squash: a simple 3-band compressor for the master bus, then a soft clipper.
// Linkwitz-Riley 4th-order crossovers at x1 / x2 (the low band also runs through the x2 allpass so the bands sum flat).
// One Squash amount sets every band's threshold and ratio together; Low / Mid / High trim each band after it.
struct Multiband
{
    struct LR { juce::dsp::LinkwitzRileyFilter<float> lp, hp; };
    LR x1, x2, apLow;
    float env[3] {}, grNow[3] {};
    std::atomic<float> uiGr[3] {};   // gain reduction per band, dB (positive)
    std::atomic<float> uiLvl[3] { -100.f, -100.f, -100.f };   // level going in per band, dB (peak envelope)
    std::atomic<float> uiOut { -100.f };                       // after the bands and the clipper, dB
    Ramp ramp;
    double sr = 44100.0;
    std::vector<float> bl[3], br[3];
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, maxBlock), 2 };
        for (auto* l : { &x1, &x2, &apLow })
        {
            l->lp.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);  l->lp.prepare (spec);
            l->hp.setType (juce::dsp::LinkwitzRileyFilterType::highpass); l->hp.prepare (spec);
        }
        for (int b = 0; b < 3; ++b) { bl[b].assign ((size_t) juce::jmax (1, maxBlock), 0.f); br[b].assign ((size_t) juce::jmax (1, maxBlock), 0.f); env[b] = 0.f; }
        ramp.prepare (sampleRate, 0.03);
    }
    void process (float* L, float* R, int n, bool on, float squash, float lowDb, float midDb, float highDb, float clip, float xo1, float xo2)
    {
        if (ramp.idle (on)) { for (auto& g : uiGr) g.store (0.f); for (auto& l : uiLvl) l.store (-100.f); uiOut.store (-100.f); return; }
        n = juce::jmin (n, (int) bl[0].size());
        x1.lp.setCutoffFrequency (xo1); x1.hp.setCutoffFrequency (xo1);
        x2.lp.setCutoffFrequency (xo2); x2.hp.setCutoffFrequency (xo2);
        apLow.lp.setCutoffFrequency (xo2); apLow.hp.setCutoffFrequency (xo2);
        const float thrDb = -4.f - 26.f * squash, ratio = 1.f + 7.f * squash, knee = 6.f;
        const float makeup = 0.5f * (-thrDb) * (1.f - 1.f / ratio) * squash;
        const float atk = (float) std::exp (-1.0 / (0.008 * sr)), rel = (float) std::exp (-1.0 / (0.15 * sr));
        const float trims[3] { lowDb, midDb, highDb };
        // clipper drive: clip 0 = clean, 1 = +18 dB into tanh
        const float drive = juce::Decibels::decibelsToGain (18.f * clip);
        float grMax[3] {}, envMax[3] {}, outPk = 0.f;
        for (int i = 0; i < n; ++i)
        {
            float x[2] { L[i], R[i] }, b[3][2];
            for (int c = 0; c < 2; ++c)
            {
                float lo = x1.lp.processSample (c, x[c]), rest = x1.hp.processSample (c, x[c]);
                lo = apLow.lp.processSample (c, lo) + apLow.hp.processSample (c, lo);
                b[0][c] = lo; b[1][c] = x2.lp.processSample (c, rest); b[2][c] = x2.hp.processSample (c, rest);
            }
            float yl = 0.f, yr = 0.f;
            for (int k = 0; k < 3; ++k)
            {
                const float lvl = juce::jmax (std::abs (b[k][0]), std::abs (b[k][1]));
                env[k] = lvl > env[k] ? atk * env[k] + (1.f - atk) * lvl : rel * env[k] + (1.f - rel) * lvl;
                const float db = juce::Decibels::gainToDecibels (env[k] + 1.0e-9f);
                const float over = db - thrDb;
                float gr = 0.f;
                if (over > knee * 0.5f) gr = over * (1.f - 1.f / ratio);
                else if (over > -knee * 0.5f) { const float t = over + knee * 0.5f; gr = (1.f - 1.f / ratio) * t * t / (2.f * knee); }
                grMax[k] = juce::jmax (grMax[k], gr);
                envMax[k] = juce::jmax (envMax[k], env[k]);
                const float g = juce::Decibels::decibelsToGain (makeup + trims[k] - gr);
                yl += b[k][0] * g; yr += b[k][1] * g;
            }
            if (clip > 0.001f) { yl = std::tanh (yl * drive) / drive * (1.f + 0.5f * clip); yr = std::tanh (yr * drive) / drive * (1.f + 0.5f * clip); }
            const float w = ramp.next (on);
            L[i] = L[i] + (yl - L[i]) * w;
            R[i] = R[i] + (yr - R[i]) * w;
            outPk = juce::jmax (outPk, std::abs (L[i]), std::abs (R[i]));
        }
        for (int k = 0; k < 3; ++k)
        {
            grNow[k] = juce::jmax (grMax[k], grNow[k] * 0.8f); uiGr[k].store (grNow[k]);
            uiLvl[k].store (juce::jmax (juce::Decibels::gainToDecibels (envMax[k] + 1.0e-9f), uiLvl[k].load() - 1.5f));
        }
        uiOut.store (juce::jmax (juce::Decibels::gainToDecibels (outPk + 1.0e-9f), uiOut.load() - 1.5f));
    }
};
} // namespace fx
