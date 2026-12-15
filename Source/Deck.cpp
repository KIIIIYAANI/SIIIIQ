#include "Deck.h"
#include "Interp.h"

// Onset (transient) detection for slicing: high-frequency-weighted energy flux with an adaptive threshold,
// then each onset is pulled back to the quiet point just before the attack so a slice starts with the hit.
void SampleData::computeOnsets()
{
    onsets.clear();
    const int len = length();
    const int hop = juce::jmax (64, (int) (sampleRate * 0.0058));   // ~256 at 44.1k
    const int frames = len / hop;
    if (frames < 8) return;
    const float* L = buffer.getReadPointer (0);
    const float* R = buffer.getReadPointer (1);
    std::vector<float> e ((size_t) frames, 0.f), raw ((size_t) frames, 0.f);
    float prev = 0.f;
    for (int f = 0; f < frames; ++f)
    {
        double acc = 0.0, accRaw = 0.0;
        for (int i = f * hop, end = i + hop; i < end; ++i)
        {
            const float m = 0.5f * (L[i] + R[i]);
            const float d = m - prev;          // first difference: weights highs (snares, hats, attacks)
            prev = m;
            acc += 0.6 * d * d + 0.4 * m * m;  // keep some body so kicks register too
            accRaw += m * m;
        }
        e[(size_t) f] = (float) std::log10 (1.0e-9 + acc / hop);
        raw[(size_t) f] = (float) (accRaw / hop);
    }
    std::vector<float> flux ((size_t) frames, 0.f);
    for (int f = 2; f < frames; ++f)
        flux[(size_t) f] = juce::jmax (0.f, e[(size_t) f] - juce::jmax (e[(size_t) f - 1], e[(size_t) f - 2] * 0.5f + e[(size_t) f - 1] * 0.5f));
    const int w = juce::jmax (4, (int) (0.12 * sampleRate / hop));
    const int minGap = juce::jmax (2, (int) (0.07 * sampleRate / hop));
    double peakRaw = 1.0e-9;
    for (auto v : raw) peakRaw = juce::jmax (peakRaw, (double) v);
    int last = -minGap;
    for (int f = 2; f < frames - 1; ++f)
    {
        const float x = flux[(size_t) f];
        if (x < 0.12f || x < flux[(size_t) f - 1] || x < flux[(size_t) f + 1]) continue;
        double mean = 0.0; int cnt = 0;
        for (int j = juce::jmax (0, f - w); j < juce::jmin (frames, f + w); ++j) { mean += flux[(size_t) j]; ++cnt; }
        mean /= juce::jmax (1, cnt);
        if (x < mean * 1.6 + 0.08) continue;
        if (raw[(size_t) f] < peakRaw * 1.0e-4) continue;   // ignore noise-floor wiggles
        if (f - last < minGap) continue;
        // sample-accurate start: the first sample in the attack whose high-passed level jumps well above
        // the level just before it, then ~1 ms of pre-roll so the slice opens on the whole transient
        const int s0 = juce::jmax (1, (f - 2) * hop), s1 = juce::jmin (len - 1, (f + 1) * hop);
        double base = 0.0;
        const int b0 = juce::jmax (1, s0 - 2 * hop);
        for (int i = b0; i < s0; ++i) base += std::abs (0.5f * (L[i] + R[i]) - 0.5f * (L[i - 1] + R[i - 1]));
        base /= juce::jmax (1, s0 - b0);
        double env = base;
        int at = f * hop;
        for (int i = s0; i < s1; ++i)
        {
            env += (std::abs (0.5f * (L[i] + R[i]) - 0.5f * (L[i - 1] + R[i - 1])) - env) * 0.25;
            if (env > base * 4.0 + 1.0e-4) { at = i; break; }
        }
        onsets.push_back ((double) juce::jmax (0, at - (int) (0.001 * sampleRate)));
        last = f;
    }
}

//==============================================================================
// Beat tracking. 1) An onset-strength envelope (log-energy rises in a low band, the full band and a high band).
// 2) Coarse tempo from its autocorrelation (with a gentle preference for 120 BPM and for the true beat over
//    the off-beat), folded into 78-180 BPM. 3) Fine tempo and beat phase from the envelope's Fourier component
//    at the beat rate, searched to 0.002 BPM. 4) Beats nudged onto the real (sample-accurate) attacks.
// 5) Downbeat: the beat of the bar carrying the most low-end (kick) energy.
void SampleData::detectBeats()
{
    detectedBpm = 0.0; detectedAnchor = 0.0; beatConfidence = 0.f;
    const int len = length();
    const int hop = juce::jmax (64, (int) std::round (sampleRate * 0.0058));
    const int frames = len / hop;
    const double fps = sampleRate / hop;
    if (frames < (int) (fps * 3.0)) return;   // under 3 s: nothing to track

    const float* L = buffer.getReadPointer (0);
    const float* R = buffer.getReadPointer (1);
    const float aLo = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 150.0 / sampleRate));
    std::vector<float> eLo ((size_t) frames), eAll ((size_t) frames), eHi ((size_t) frames);
    float lp = 0.f, prev = 0.f;
    for (int f = 0; f < frames; ++f)
    {
        double sl = 0, sa = 0, sh = 0;
        for (int i = f * hop, end = i + hop; i < end; ++i)
        {
            const float m = 0.5f * (L[i] + R[i]);
            lp += (m - lp) * aLo;
            const float d = m - prev; prev = m;
            sl += lp * lp; sa += m * m; sh += d * d;
        }
        eLo[(size_t) f] = (float) (sl / hop); eAll[(size_t) f] = (float) (sa / hop); eHi[(size_t) f] = (float) (sh / hop);
    }
    auto logNorm = [&] (std::vector<float>& e)
    {
        double peak = 1.0e-12;
        for (auto v : e) peak = juce::jmax (peak, (double) v);
        for (auto& v : e) v = (float) std::log1p (1000.0 * v / peak);
    };
    logNorm (eLo); logNorm (eAll); logNorm (eHi);
    std::vector<float> on ((size_t) frames, 0.f), lowOn ((size_t) frames, 0.f);
    for (int f = 1; f < frames; ++f)
    {
        const float fl = juce::jmax (0.f, eLo[(size_t) f] - eLo[(size_t) f - 1]);
        const float fa = juce::jmax (0.f, eAll[(size_t) f] - eAll[(size_t) f - 1]);
        const float fh = juce::jmax (0.f, eHi[(size_t) f] - eHi[(size_t) f - 1]);
        on[(size_t) f] = fl + 0.6f * fa + 0.8f * fh;
        lowOn[(size_t) f] = fl;
    }
    // remove the slowly-varying part so only pulses remain
    {
        const int w = juce::jmax (2, (int) (fps * 0.4));
        std::vector<double> cs ((size_t) frames + 1, 0.0);
        for (int f = 0; f < frames; ++f) cs[(size_t) f + 1] = cs[(size_t) f] + on[(size_t) f];
        std::vector<float> o2 ((size_t) frames);
        for (int f = 0; f < frames; ++f)
        {
            const int a = juce::jmax (0, f - w), b = juce::jmin (frames, f + w + 1);
            o2[(size_t) f] = juce::jmax (0.f, on[(size_t) f] - (float) ((cs[(size_t) b] - cs[(size_t) a]) / (b - a)));
        }
        on.swap (o2);
    }
    double total = 0.0;
    for (auto v : on) total += v;
    if (total < 1.0e-6) return;

    // ---- coarse tempo: autocorrelation over 60-200 BPM ----
    const int lagMin = (int) std::floor (fps * 60.0 / 200.0), lagMax = (int) std::ceil (fps * 60.0 / 60.0);
    std::vector<double> ac ((size_t) (2 * lagMax + 2), 0.0);
    for (int lag = lagMin; lag <= juce::jmin (2 * lagMax + 1, frames - 1); ++lag)
    {
        double s = 0.0;
        for (int f = 0; f + lag < frames; ++f) s += (double) on[(size_t) f] * on[(size_t) (f + lag)];
        ac[(size_t) lag] = s / (frames - lag);
    }
    int bestLag = -1; double bestScore = -1.0;
    for (int lag = lagMin; lag <= lagMax; ++lag)
    {
        const double bpm = 60.0 * fps / lag;
        const double oct = std::log2 (bpm / 120.0);
        const double prior = std::exp (-0.5 * (oct / 0.9) * (oct / 0.9));
        const double sc = (ac[(size_t) lag] + 0.5 * (2 * lag < (int) ac.size() ? ac[(size_t) (2 * lag)] : 0.0)) * prior;
        if (sc > bestScore) { bestScore = sc; bestLag = lag; }
    }
    if (bestLag < 0) return;
    double coarse = 60.0 * fps / bestLag;
    while (coarse < 78.0) coarse *= 2.0;
    while (coarse >= 180.0) coarse *= 0.5;

    // ---- fine tempo + phase: strongest Fourier component of the envelope near the coarse tempo ----
    auto component = [&] (double bpm, double& mag, double& ang)
    {
        const double w = juce::MathConstants<double>::twoPi * (bpm / 60.0) / fps;
        const double cw = std::cos (w), sw = std::sin (w);
        double c = 1.0, s = 0.0, re = 0.0, im = 0.0;
        for (int f = 0; f < frames; ++f)
        {
            re += on[(size_t) f] * c; im -= on[(size_t) f] * s;
            const double nc = c * cw - s * sw; s = s * cw + c * sw; c = nc;
            if ((f & 1023) == 1023) { const double n = std::sqrt (c * c + s * s); c /= n; s /= n; }
        }
        mag = std::sqrt (re * re + im * im); ang = std::atan2 (im, re);
    };
    double best = coarse, bestMag = -1.0, bestAng = 0.0;
    auto search = [&] (double lo, double hi, double step)
    {
        for (double b = lo; b <= hi + 1.0e-9; b += step)
        {
            double m, a; component (b, m, a);
            if (m > bestMag) { bestMag = m; best = b; bestAng = a; }
        }
    };
    search (coarse * 0.975, coarse * 1.025, 0.02);
    const double c1 = best;
    search (c1 - 0.03, c1 + 0.03, 0.002);
    // most dance music sits on a whole (or half) BPM: prefer it when it fits as well
    for (double snapTo : { std::round (best), std::round (best * 2.0) * 0.5 })
        if (std::abs (snapTo - best) < 0.07)
        {
            double m, a; component (snapTo, m, a);
            if (m > bestMag * 0.985) { best = snapTo; bestAng = a; bestMag = juce::jmax (bestMag, m); break; }
        }
    beatConfidence = (float) juce::jlimit (0.0, 1.0, 2.0 * bestMag / total);

    // ---- beat phase: pulses peak where the component's phase is zero ----
    const double period = 60.0 / best * sampleRate;                  // source samples per beat
    const double wf = juce::MathConstants<double>::twoPi * (best / 60.0) / fps;
    double t0 = std::fmod (-bestAng / wf, period / hop);
    if (t0 < 0) t0 += period / hop;
    double beat0 = (t0 - 0.5) * hop;                                  // flux of frame f = a rise between f-1 and f
    // nudge onto the real attacks: median offset of nearby onsets
    if (! onsets.empty())
    {
        std::vector<double> offs;
        const double tol = 0.03 * sampleRate;
        for (double b = beat0; b < len && offs.size() < 256; b += period)
        {
            if (const double o = nearestOnset (b); std::abs (o - b) < tol) offs.push_back (o - b);
        }
        if (offs.size() >= 8)
        {
            std::nth_element (offs.begin(), offs.begin() + (long) offs.size() / 2, offs.end());
            beat0 += offs[offs.size() / 2];
        }
    }
    while (beat0 - period >= 0.0) beat0 -= period;
    if (beat0 < 0.0) beat0 += period;

    // ---- beat map: follow every beat (dynamic-programming beat tracking), each beat snapped to its real attack ----
    beatMap.clear();
    std::vector<double> beats;
    {
        const double P = period / hop;   // frames per beat
        double mean = 0.0, var = 0.0;
        for (auto v : on) mean += v;
        mean /= frames;
        for (auto v : on) var += (v - mean) * (v - mean);
        const double sd = std::sqrt (var / frames) + 1.0e-9;
        std::vector<double> C ((size_t) frames, 0.0);
        std::vector<int> back ((size_t) frames, -1);
        const double alpha = 300.0;   // how hard the tracker resists tempo changes
        const int dMin = (int) std::floor (0.8 * P), dMax = (int) std::ceil (1.25 * P);
        for (int f = 0; f < frames; ++f)
        {
            double bv = -1.0e30; int bi = -1;
            for (int tau = juce::jmax (0, f - dMax); tau <= f - dMin; ++tau)
            {
                const double lr = std::log ((f - tau) / P);
                const double v = C[(size_t) tau] - alpha * lr * lr;
                if (v > bv) { bv = v; bi = tau; }
            }
            C[(size_t) f] = on[(size_t) f] / sd + (bi >= 0 && bv > 0.0 ? bv : 0.0);
            back[(size_t) f] = (bi >= 0 && bv > 0.0) ? bi : -1;
        }
        int f = frames - 1;
        for (int j = juce::jmax (0, frames - (int) std::ceil (P)); j < frames; ++j) if (C[(size_t) j] > C[(size_t) f]) f = j;
        for (; f >= 0; f = back[(size_t) f]) beats.push_back ((f - 0.5) * hop);
        std::reverse (beats.begin(), beats.end());
        // snap each beat onto the attack that made it (sample-accurate onsets)
        const double tol = 0.02 * sampleRate;
        for (auto& b : beats)
            if (const double o = nearestOnset (b); std::abs (o - b) < tol) b = o;
        // gentle smoothing: a local straight-line fit over +-4 beats keeps tempo drift but drops jitter
        if (beats.size() >= 9)
        {
            std::vector<double> sm (beats.size());
            for (size_t i = 0; i < beats.size(); ++i)
            {
                const int a = std::max (0, (int) i - 4), z = std::min ((int) beats.size() - 1, (int) i + 4);
                double sx = 0, sy = 0, sxx = 0, sxy = 0; const int n = z - a + 1;
                for (int j = a; j <= z; ++j) { sx += j; sy += beats[(size_t) j]; sxx += (double) j * j; sxy += j * beats[(size_t) j]; }
                const double den = n * sxx - sx * sx;
                const double slope = den != 0.0 ? (n * sxy - sx * sy) / den : period;
                sm[i] = (sy - slope * sx) / n + slope * (double) i;
            }
            beats.swap (sm);
        }
    }
    // steady tempo? (everything within a few ms of one straight grid) then a straight grid is cleanest
    bool steady = true;
    if (beats.size() >= 16)
    {
        double worst = 0.0, sq = 0.0;
        for (auto b : beats)
        {
            double r = std::fmod (b - beat0, period);
            if (r > period * 0.5) r -= period;
            if (r < -period * 0.5) r += period;
            worst = juce::jmax (worst, std::abs (r)); sq += r * r;
        }
        steady = std::sqrt (sq / beats.size()) < 0.003 * sampleRate && worst < 0.008 * sampleRate;
    }

    // ---- downbeat: which beat of the bar has the most kick ----
    auto lowAt = [&] (double pos)
    {
        const int f = (int) std::round (pos / hop);
        float mx = 0.f;
        for (int j = juce::jmax (1, f - 2); j <= juce::jmin (frames - 1, f + 3); ++j) mx = juce::jmax (mx, lowOn[(size_t) j]);
        return mx;
    };
    double barScore[4] {};
    if (steady || beats.size() < 16)
    {
        int k = 0;
        for (double b = beat0; b < len; b += period, ++k) barScore[k % 4] += lowAt (b);
    }
    else
        for (size_t k = 0; k < beats.size(); ++k) barScore[k % 4] += lowAt (beats[k]);
    int down = 0;
    for (int o = 1; o < 4; ++o) if (barScore[o] > barScore[down] * 1.05) down = o;

    if (steady || beats.size() < 16)
    {
        detectedAnchor = beat0 + down * period;
        detectedBpm = best;
        return;
    }
    beatMap.assign (beats.begin() + down, beats.end());
    detectedAnchor = beatMap.front();
    detectedBpm = 60.0 * sampleRate * (double) (beatMap.size() - 1) / (beatMap.back() - beatMap.front());   // average tempo
}

double SampleData::nearestOnset (double pos) const
{
    if (onsets.empty()) return -1.0e18;
    const double pre = 0.001 * sampleRate;
    auto it = std::lower_bound (onsets.begin(), onsets.end(), pos - pre);
    double best = -1.0e18;
    if (it != onsets.end()) best = *it + pre;
    if (it != onsets.begin() && (best < -1.0e17 || std::abs (*(it - 1) + pre - pos) < std::abs (best - pos))) best = *(it - 1) + pre;
    return best;
}

double SampleData::posToBeat (double pos) const
{
    const double spb = 60.0 / juce::jmax (1.0, detectedBpm) * sampleRate;
    if (beatMap.size() < 2) return (pos - detectedAnchor) / spb;
    const auto& m = beatMap;
    if (pos <= m.front()) return (pos - m.front()) / (m[1] - m[0]);
    if (pos >= m.back()) return (double) (m.size() - 1) + (pos - m.back()) / (m.back() - m[m.size() - 2]);
    const size_t i = (size_t) (std::upper_bound (m.begin(), m.end(), pos) - m.begin()) - 1;
    return (double) i + (pos - m[i]) / (m[i + 1] - m[i]);
}

double SampleData::beatToPos (double beat) const
{
    const double spb = 60.0 / juce::jmax (1.0, detectedBpm) * sampleRate;
    if (beatMap.size() < 2) return detectedAnchor + beat * spb;
    const auto& m = beatMap;
    const double n = (double) m.size() - 1.0;
    if (beat <= 0.0) return m[0] + beat * (m[1] - m[0]);
    if (beat >= n) return m.back() + (beat - n) * (m.back() - m[m.size() - 2]);
    const size_t i = (size_t) beat;
    return m[i] + (beat - (double) i) * (m[i + 1] - m[i]);
}

void SampleData::computePeaks (int numBins)
{
    computeOnsets();
    if (numBins <= 0) numBins = juce::jlimit (1200, 400000, (int) (length() / sampleRate * 200.0));
    peaks.assign ((size_t) numBins * 2, 0.f);
    binColours.assign ((size_t) numBins, juce::Colours::grey);
    stemPeaks.assign (hasStems ? (size_t) numBins * Params::numStems : 0, 0.f);
    const int len = length();
    if (len <= 0) return;

    // 3-band split for colouring: low (<200 Hz) red, mid (200 Hz-2.5 kHz, the vocal range) green, high blue
    const float aLo = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 200.0 / sampleRate));
    const float aHi = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 2500.0 / sampleRate));
    float lo1 = 0, lo2 = 0, hi1 = 0;
    const float* L = buffer.getReadPointer (0);
    const float* R = buffer.getReadPointer (1);
    std::vector<float> eLo ((size_t) numBins), eMid ((size_t) numBins), eHi ((size_t) numBins);

    for (int b = 0; b < numBins; ++b)
    {
        const int s0 = (int) ((juce::int64) b * len / numBins);
        const int s1 = juce::jmax (s0 + 1, juce::jmin (len, (int) ((juce::int64) (b + 1) * len / numBins)));
        float mn = 0.f, mx = 0.f;
        double sl = 0, sm = 0, sh = 0;
        for (int i = s0; i < s1; ++i)
        {
            const float x = 0.5f * (L[i] + R[i]);
            mn = juce::jmin (mn, L[i], R[i]);
            mx = juce::jmax (mx, L[i], R[i]);
            lo1 += (x - lo1) * aLo; lo2 += (lo1 - lo2) * aLo;
            hi1 += (x - hi1) * aHi;
            const float low = lo2, high = x - hi1, mid = x - low - high;
            sl += low * low; sm += mid * mid; sh += high * high;
        }
        peaks[(size_t) b * 2] = mn;
        peaks[(size_t) b * 2 + 1] = mx;
        const double n = (double) (s1 - s0);
        // perceptual weighting so cymbals/hats don't vanish next to the kick
        eLo[(size_t) b] = (float) std::sqrt (sl / n);
        eMid[(size_t) b] = (float) std::sqrt (sm / n) * 1.5f;
        eHi[(size_t) b] = (float) std::sqrt (sh / n) * 3.0f;

        if (hasStems)
            for (int st = 0; st < Params::numStems; ++st)
            {
                const auto& sb = stems[(size_t) st];
                const float m = juce::jmax (sb.getMagnitude (0, s0, s1 - s0), sb.getMagnitude (1, s0, s1 - s0));
                stemPeaks[(size_t) b * Params::numStems + (size_t) st] = m;
            }
    }

    for (int b = 0; b < numBins; ++b)
    {
        const float l = eLo[(size_t) b], m = eMid[(size_t) b], h = eHi[(size_t) b];
        const float mxv = juce::jmax (1.0e-6f, l, m, h);
        // frequency scale: red = sub/bass, green = vocal/mid range, blue = highs
        binColours[(size_t) b] = juce::Colour::fromFloatRGBA (0.15f + 0.85f * l / mxv, 0.15f + 0.85f * m / mxv, 0.2f + 0.8f * h / mxv, 1.f);
    }
}

void SampleData::prepareProgressiveStems()
{
    const int len = length();
    for (auto& st : stems) { st.setSize (2, len); st.clear(); }
    for (auto* st : { &kitBass, &kitOther }) { st->setSize (2, len); st->clear(); }
    stemReadyBlocks = (len + stemBlock - 1) / stemBlock;
    stemReady.reset (new std::atomic<uint8_t>[(size_t) juce::jmax (1, stemReadyBlocks)]);
    for (int i = 0; i < stemReadyBlocks; ++i) stemReady[(size_t) i].store (0);
    stemProgress = 0.f;
    hasStems = true;
}

void SampleData::updateStemPeaks (int start, int end)
{
    const int len = length();
    const int numBins = (int) (peaks.size() / 2);
    if (numBins <= 0 || len <= 0 || stemPeaks.size() < (size_t) numBins * Params::numStems) return;
    const int b0 = juce::jlimit (0, numBins - 1, (int) ((juce::int64) start * numBins / len));
    const int b1 = juce::jlimit (b0 + 1, numBins, (int) ((juce::int64) end * numBins / len) + 1);
    for (int b = b0; b < b1; ++b)
    {
        const int s0 = (int) ((juce::int64) b * len / numBins);
        const int s1 = juce::jmax (s0 + 1, juce::jmin (len, (int) ((juce::int64) (b + 1) * len / numBins)));
        for (int st = 0; st < Params::numStems; ++st)
        {
            const auto& sb = stems[(size_t) st];
            stemPeaks[(size_t) b * Params::numStems + (size_t) st] = juce::jmax (sb.getMagnitude (0, s0, s1 - s0), sb.getMagnitude (1, s0, s1 - s0));
        }
    }
}

Deck::Deck (int i, juce::AudioProcessorValueTreeState& s) : index (i), apvts (s)
{
    auto p = [&] (const char* n) { return apvts.getRawParameterValue (Params::d (index, n)); };
    pGain = p ("gain"); pTrim = p ("trim"); pPan = p ("pan"); pPitch = p ("pitch"); pRate = p ("rate"); pSync = p ("sync");
    pSbpm = p ("sbpm"); pKeylock = p ("keylock"); pRev = p ("rev"); pWrap = p ("wrap");
    pCueMode = p ("cueMode"); pSlices = p ("slices"); pLoop = p ("loop"); pLoopLen = p ("loopLen");
    pRepeat = p ("repeat"); pRepLen = p ("repLen"); pChop = p ("chop"); pChopRate = p ("chopRate");
    pChopLen = p ("chopLen"); pChopPos = p ("chopPos"); pQuant = p ("quant"); pJumpQ = p ("jumpQ");
    pGlitch = p ("glitch"); pGlitchAmt = p ("glitchAmt");
    pGlitchMode = p ("glitchMode"); pGlitchGrid = p ("glitchGrid"); pGlitchSize = p ("glitchSize");
    pGlitchLen = p ("glitchLen"); pGlitchPos = p ("glitchPos"); pMash = p ("mash");
    pTd = p ("tdist"); pTdMode = p ("tdMode"); pTdDepth = p ("tdDepth");
    pRepKit = p ("repKit"); pStutKit = p ("stutKit"); pChopKit = p ("chopKit"); pGlitchKit = p ("glitchKit"); pRepLoop = p ("repLoop"); pStutLoop = p ("stutLoop"); pChopLoop = p ("chopLoop"); pGlitchLoop = p ("glitchLoop"); pKitOn = p ("kit");
    pFilter = p ("filter"); pStutter = p ("stutter"); pStutRate = p ("stutRate"); pStutRoll = p ("stutRoll");
    pStutDecay = p ("stutDecay"); pSeq = p ("seq"); pSeqRate = p ("seqRate");
    pPads = p ("pads"); pSliceMode = p ("sliceMode"); pSliceGrid = p ("sliceGrid"); pHitLen = p ("hitLen");
    pHitMode = p ("hitMode"); pHitQ = p ("hitQ"); pHitVoices = p ("hitVoices"); pHitVel = p ("hitVel");
    pSeqLen = p ("seqLen"); pSeqRec = p ("seqRec"); pSeqTrack = p ("seqTrack"); pSliceSnap = p ("sliceSnap");
    pSliceRange = p ("sliceRange"); pStretch = p ("stretch");
    clearSeq (true, true);
    for (auto& c : cues) c.store (-1.0);
    for (int s = 0; s < Params::numStems; ++s)
    {
        pStemVol[s] = p (Params::stemVolIDs[s]);
        pStemMute[s] = p (Params::stemMuteIDs[s]);
    }
}

void Deck::replaceSampleKeepState (std::shared_ptr<SampleData> newSample)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (newSample != nullptr && sample != nullptr && newSample->length() == sample->length())
            sample = newSample.get();
        else
            return;
    }
    guiSample = std::move (newSample);
}

void Deck::seek (double fraction, const BeatContext& ctxIn, bool exact)
{
    const BeatContext ctx = stretched (ctxIn);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr) return;
    const double target = juce::jlimit (0.0, 1.0, fraction) * (sample->length() - 1);
    jumpTo (playing && ! exact ? quantizeJump (target, ctx) : target);
}

void Deck::jumpTo (double pos)
{
    main.pos = pos;
    loopUnwrap = 0.0;
    over.active = false;
    if (loopWasOn) loopStart = main.pos;
    if (repeatWasOn) { kitOff = 0.0; repeatStart = main.pos; over.pos = main.pos; over.loopStart = main.pos; over.active = true; }
    lastChopStep = -1;
    markJump();
    holdHead();
}

double Deck::srcPerBeat() const
{
    return sample->sampleRate * 60.0 / juce::jmax (1.0, (double) pSbpm->load());
}

Deck::Grid Deck::gridFor (const SampleData& s) const
{
    Grid g;
    g.s = &s;
    const double sbpm = juce::jmax (1.0, (double) pSbpm->load());
    g.anchor = gridAnchor.load();
    g.spb = s.sampleRate * 60.0 / sbpm;
    // the beat map is used while SMP BPM is the detected one (editing SMP BPM by hand switches to a straight grid)
    g.map = s.beatMap.size() >= 2 && std::abs (sbpm - s.detectedBpm) < 0.02;
    if (g.map) g.off = std::round (s.posToBeat (g.anchor));
    return g;
}

// Snap a jump target to the nearest grid increment and keep the deck in phase with the master clock,
// so jumping never knocks the deck off the beat.
double Deck::quantizeJump (double target, const BeatContext& ctx) const
{
    if (pQuant->load() < 0.5f) return target;
    const auto g = gridFor (*sample);
    const double q = juce::jmax (1.0 / 8.0, (double) pJumpQ->load());
    const double snapped = std::round (g.beat (target) / q) * q;
    double phase = std::fmod (ctx.beatPos, q);
    if (phase < 0) phase += q;
    double p = g.pos (snapped + phase);
    const double len = (double) sample->length();
    for (int guard = 0; p >= len && guard < 100000; ++guard) { const double pp = g.pos (g.beat (p) - q); if (pp < 0.0) break; p = pp; }
    for (int guard = 0; p < 0.0 && guard < 100000; ++guard) p = g.pos (g.beat (p) + q);
    return juce::jlimit (0.0, len - 1.0, p);
}

void Deck::setGridAnchorHere()
{
    const double here = juce::jmax (0.0, (double) uiPos.load());
    // with a beat map, GRID picks which real beat is the downbeat (snapped to the nearest tracked beat)
    if (auto s = guiSample; s != nullptr && gridFor (*s).map) gridAnchor.store (s->beatToPos (std::round (s->posToBeat (here))));
    else gridAnchor.store (here);
}

void Deck::prepare (double sr, int maxBlock)
{
    outRate = sr;
    kitTap.assign ((size_t) juce::jmax (16, maxBlock), 0.f);
    kitTapGain.assign ((size_t) juce::jmax (16, maxBlock), 1.f);
    kitLoop.assign ((size_t) juce::jmax (16, maxBlock), 0.f);
    grainLenSamples = 0.07 * sr;
    gainL.reset (sr, 0.02);
    gainR.reset (sr, 0.02);
    const juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (16, maxBlock), 2 };
    hpf.prepare (spec); lpf.prepare (spec);
    hpf.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    lpf.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    hpf.setResonance (0.8f); lpf.setResonance (0.8f);   // a touch of DJ-filter bump
    hpSm.reset (sr, 0.03); lpSm.reset (sr, 0.03);
    // 80 ms analysis block, 4x overlap: shorter blocks smear the hits less (measured on full mixes: a cleaner
    // round trip than 100 ms); latency compensated below
    stretch.configure (2, (int) (0.08 * sr), (int) (0.02 * sr));
    klTonal = (float) (8000.0 / sr);   // above 8 kHz the shift treats the sound as noise: cymbals and hats stay crisp
    stretch.reset();
    klLatency = stretch.inputLatency() + stretch.outputLatency();
    const int mb = juce::jmax (16, maxBlock);
    klIn.setSize (2, mb); klOut.setSize (2, mb); klGain.setSize (2, mb);
    klWasOn = false;
}

void Deck::setSample (std::shared_ptr<SampleData> newSample)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        sample = newSample.get();
        loopComps.clear(); compNow = nullptr;
        main = {}; over = {};
        playing = false;
        loopLen = 0.0; loopWasOn = false; repeatWasOn = false;
        pendingCue = -1; activeGateCue = -1;
        pendingPlay = false;
        startPoint.store (-1.0);
        for (auto& v : voices) v.active = false;
        hitDuck = 1.f;
        tdSpeed = 1.0;
        for (auto& c : cues) c.store (-1.0);
        sliceManual.store (0);
        if (sample != nullptr) cues[0].store (0.0);
        gridAnchor.store (0.0);
    }
    guiSample = std::move (newSample); // old sample freed here, never while audio thread holds it
    uiPos = 0.0; uiPlaying = false; uiLoopStart = -1.0;
}

double Deck::wrapPos (double p) const
{
    const double len = (double) sample->length();
    p = std::fmod (p, len);
    return p < 0 ? p + len : p;
}

float Deck::readInterp (const float* d, int len, double pos)
{
    // 16-tap windowed sinc (Interp.h): clean highs at any in-between position
    const int i = (int) std::floor (pos);
    if (i - interp::half >= 0 && i + interp::half + 1 < len)
        return interp::read ([d] (int k) { return d[k]; }, pos);
    return interp::read ([d, len] (int k) { k %= len; if (k < 0) k += len; return d[k]; }, pos);
}

void Deck::setLoopComps (LoopComps c)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        loopComps.swap (c);
        compNow = nullptr;
    }
}   // (the old ones are freed here, never while the audio thread holds the lock)

void Deck::readFrame (double pos, float& l, float& r)
{
    const int len = sample->length();
    if (compNow != nullptr && pos >= compNow->start && pos < compNow->start + compNow->len)
    {
        l = r = 0.f;
        const double at = pos - compNow->start;
        for (int s = 0; s < Params::numStems; ++s)
        {
            const auto& b = compNow->stems[(size_t) s];
            if (stemGain[s] < 1.0e-4f || b.getNumSamples() < 4) continue;
            l += stemGain[s] * readInterp (b.getReadPointer (0), b.getNumSamples(), at);
            r += stemGain[s] * readInterp (b.getReadPointer (1), b.getNumSamples(), at);
        }
        return;
    }
    if (! useStems || ! sample->stemReadyAt (pos))
    {
        l = readInterp (sample->buffer.getReadPointer (0), len, pos);
        r = readInterp (sample->buffer.getReadPointer (1), len, pos);
        return;
    }
    l = r = 0.f;
    for (int s = 0; s < Params::numStems; ++s)
    {
        if (stemGain[s] < 1.0e-4f) continue;
        const auto& b = sample->stems[(size_t) s];
        l += stemGain[s] * readInterp (b.getReadPointer (0), len, pos);
        r += stemGain[s] * readInterp (b.getReadPointer (1), len, pos);
    }
}

void Deck::cueDown (int cue, const BeatContext& ctxIn)
{
    if (slicePadsOn()) { hitDown (cue, 1.f, ctxIn); return; }
    const BeatContext ctx = stretched (ctxIn);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr) return;

    if (cues[cue].load() < 0.0)
    {
        // empty pad: store the current position (snapped to the nearest beat when quantize is on)
        double p = main.pos;
        if (pQuant->load() > 0.5f)
        {
            const auto g = gridFor (*sample);
            p = juce::jlimit (0.0, (double) sample->length() - 1.0, g.pos (std::round (g.beat (p))));
        }
        cues[cue].store (p);
        return;
    }
    // Grid lock (quantize on): launch on the next beat so the deck stays in time and starts right on the marker.
    // That applies when playing, and when stopped on a synced deck (it starts on the beat). Otherwise: instantly.
    // HIT QUANT (when set) is the deck's one quantize: hot cues wait for its next step too (1/64 ... 4 bars)
    const double hq = Params::hitQuantBeats[juce::jlimit (0, Params::hitQuants.size() - 1, (int) pHitQ->load())];
    if ((hq > 0.0 || pQuant->load() > 0.5f) && (playing || pSync->load() > 0.5f))
    {
        // the engine runs ahead by the keylock latency, so measure "next beat" in engine time
        const double nowBeat = ctx.beatPos + (pKeylock->load() > 0.5f ? klLatency * ctx.beatsPerSample : 0.0);
        const double q = hq > 0.0 ? hq : juce::jmin (1.0, juce::jmax (1.0 / 8.0, (double) pJumpQ->load()));
        const double next = std::ceil (nowBeat / q - 1.0e-6) * q;
        if (next - nowBeat > 1.0e-3)
        {
            pendingCue = cue;
            pendingBeat = next;
            activeGateCue = cue;
            return;
        }
    }
    fireCue (cue, ctx);
}

void Deck::fireCue (int cue, const BeatContext& ctx)
{
    juce::ignoreUnused (ctx);
    // Always start exactly on the marker. (Quantize timing is handled by cueDown: it waits for the next beat.)
    const double target = juce::jlimit (0.0, (double) sample->length() - 1.0, cues[cue].load());
    jumpTo (target);
    // the cue takes over: drop any repeat / chop / glitch slice and move an active loop to start here
    over.active = false;
    repeatStart = target;
    lastChopStep = lastGlitchStep = -1;
    glitchHolding = false;
    if (loopLen > 0.0) loopStart = target;
    playing = true;
    activeGateCue = cue;
}

void Deck::cueUp (int cue)
{
    if (slicePadsOn()) { hitUp (cue); return; }
    if ((int) pCueMode->load() == 1 && activeGateCue == cue)
    {
        playing = false;
        activeGateCue = -1;
    }
    if (pendingCue == cue && (int) pCueMode->load() == 1) pendingCue = -1;
}

void Deck::clearCue (int cue) { cues[cue].store (-1.0); }

void Deck::triggerSlice (int slice, const BeatContext& ctx) { hitDown (slice, 1.f, ctx); }

//==============================================================================
// Slices
BeatContext Deck::stretched (const BeatContext& c) const
{
    // Time stretch: the deck lives on a clock running at a multiple of the master (deck beat k = master beat
    // k / factor), so loops, quantize, the sequencer and grid lock all follow the stretched tempo
    const double f = Params::stretchFactor[juce::jlimit (0, 6, (int) pStretch->load())];
    BeatContext s = c;
    s.bpm *= f; s.beatPos *= f; s.beatsPerSample *= f;
    return s;
}

// How many slices: Grid = Range / Space; Transients = hits within Range, at least Space apart;
// Track = the Slices setting; Hot Cues = 8
int Deck::sliceCountFor (const SampleData& s) const
{
    const int mode = juce::jlimit (0, 3, (int) pSliceMode->load());
    if (mode == 3) return Params::numCues;
    if (const int m = sliceManual.load(); m > 0) return m;
    if (mode == 2) return Params::sliceN[juce::jlimit (0, 3, (int) pSlices->load())];
    const double space = juce::jmax (1.0 / 64.0, (double) pSliceGrid->load());
    const double range = juce::jmax (space, (double) pSliceRange->load());
    if (mode == 0) return juce::jlimit (1, Params::maxSlices, (int) std::floor (range / space + 1.0e-6));
    return juce::jmax (1, transientSlices (s, nullptr, Params::maxSlices));
}

double Deck::slicePos (const SampleData& s, int k) const
{
    const double len = (double) s.length();
    const int mode = juce::jlimit (0, 3, (int) pSliceMode->load());
    if (k < 0) return -1.0;
    if (const int m = sliceManual.load(); m > 0 && mode != 3)
    {
        const double v = sliceAt[k % m].load();
        return v >= 0.0 && v < len - 64.0 ? v : -1.0;
    }
    if (mode == 3) return cues[k % Params::numCues].load();                  // Hot Cues
    if (mode == 1)
    {
        double t[Params::maxSlices];
        const int nt = transientSlices (s, t, Params::maxSlices);
        return nt > 0 ? t[k % nt] : -1.0;
    }
    const int n = sliceCountFor (s);
    k %= n;
    if (mode == 2) return (double) k * len / n;                              // whole track, equal parts
    // Grid and Transients start at hot cue 1 (or at the grid downbeat when cue 1 sits at the very start)
    const double c1 = cues[0].load();
    const double start = c1 > 1.0 ? c1 : gridAnchor.load();
    if (mode == 0)
    {
        const auto g = gridFor (s);
        const double p = g.pos (g.beat (start) + k * juce::jmax (1.0 / 64.0, (double) pSliceGrid->load()));
        return p < len - 64.0 ? p : -1.0;
    }
    return -1.0;
}

// Transient slices in one pass: hits from cue 1 within Range, at least Space apart; with Snap each starts on
// the nearest 1/16 (or the Space, if finer). Fills out (may be null) and returns how many.
int Deck::transientSlices (const SampleData& s, double* out, int maxN) const
{
    const auto g = gridFor (s);
    const double c1 = cues[0].load();
    const double start = c1 > 1.0 ? c1 : gridAnchor.load();
    const double space = juce::jmax (1.0 / 64.0, (double) pSliceGrid->load());
    const double range = juce::jmax (space, (double) pSliceRange->load());
    const bool snap = pSliceSnap->load() > 0.5f;
    const double q = juce::jmin (0.25, space);
    const double len = (double) s.length();
    const double b0 = g.beat (start);
    const auto& o = s.onsets;
    double lastBeat = -1.0e18;
    int n = 0;
    for (auto it = std::lower_bound (o.begin(), o.end(), start - 0.003 * s.sampleRate); it != o.end() && n < maxN; ++it)
    {
        double p = *it, b = g.beat (p);
        if (snap) { b = std::round (b / q) * q; p = g.pos (b); }
        if (b - b0 >= range - 1.0e-6) break;
        if (p < start - 0.003 * s.sampleRate || p >= len - 64.0) continue;
        if (b < lastBeat + space - 1.0e-6) continue;        // keep slices at least Space apart
        lastBeat = b;
        if (out != nullptr) out[n] = juce::jmax (0.0, p);
        ++n;
    }
    return n;
}

// the first hit after pos (snapped like the slices), -1 = none
double Deck::nextHitAfter (const SampleData& s, double pos) const
{
    const auto g = gridFor (s);
    const bool snap = pSliceSnap->load() > 0.5f;
    const double q = juce::jmin (0.25, juce::jmax (1.0 / 64.0, (double) pSliceGrid->load()));
    for (auto it = std::upper_bound (s.onsets.begin(), s.onsets.end(), pos); it != s.onsets.end(); ++it)
    {
        const double p = snap ? g.pos (std::round (g.beat (*it) / q) * q) : *it;
        if (p > pos + 1.0) return p;
    }
    return -1.0;
}

double Deck::sliceEnd (const SampleData& s, int k) const
{
    const double len = (double) s.length();
    const double p = slicePos (s, k);
    if (p < 0.0) return -1.0;
    const int mode = juce::jlimit (0, 3, (int) pSliceMode->load());
    const int n = sliceCountFor (s);
    if (sliceManual.load() > 0 && mode != 3)   // moved slices: up to the next line after this one
    {
        double e = len;
        for (int j = 0; j < n; ++j) { const double v = sliceAt[j].load(); if (v > p + 1.0 && v < e) e = v; }
        return e;
    }
    if (mode == 3)   // next hot cue after this one
    {
        double e = len;
        for (auto& c : cues) { const double v = c.load(); if (v > p + 1.0 && v < e) e = v; }
        return e;
    }
    if (mode == 0)
    {
        const auto g = gridFor (s);
        return juce::jmin (len, g.pos (g.beat (p) + juce::jmax (1.0 / 64.0, (double) pSliceGrid->load())));
    }
    if (mode == 2) return juce::jmin (len, p + len / n);
    // transients: the next slice in the set, else the next hit after it, else the end of the track
    if (k % n + 1 < n) { const double nx = slicePos (s, k % n + 1); if (nx > p + 1.0) return nx; }
    const double e = nextHitAfter (s, p);
    return e > p ? e : len;
}

void Deck::getSlicesForGui (std::vector<double>& out) const
{
    out.clear();
    if (guiSample == nullptr) return;
    if (const int m = sliceManual.load(); m > 0 && (int) pSliceMode->load() != 3)
    {
        for (int k = 0; k < m; ++k) out.push_back (sliceAt[k].load());
        return;
    }
    if ((int) pSliceMode->load() == 1)
    {
        double t[Params::maxSlices];
        const int nt = transientSlices (*guiSample, t, Params::maxSlices);
        out.assign (t, t + nt);
        return;
    }
    const int n = sliceCountFor (*guiSample);
    for (int k = 0; k < n; ++k) out.push_back (slicePos (*guiSample, k));
}

void Deck::freezeSlices()
{
    if (sliceManual.load() > 0 || guiSample == nullptr) return;
    std::vector<double> v;
    getSlicesForGui (v);
    int n = 0;
    for (auto x : v) if (x >= 0.0 && n < Params::maxSlices) sliceAt[n++].store (x);
    sliceManual.store (n);
}

void Deck::moveSlice (int k, double pos)
{
    freezeSlices();
    const int m = sliceManual.load();
    if (guiSample == nullptr || k < 0 || k >= m) return;
    const double len = (double) guiSample->length();
    const double lo = k > 0 ? sliceAt[k - 1].load() + 64.0 : 0.0;
    const double hi = k + 1 < m ? sliceAt[k + 1].load() - 64.0 : len - 128.0;
    sliceAt[k].store (juce::jlimit (lo, juce::jmax (lo, hi), pos));
}

void Deck::shiftSlices (double delta)
{
    freezeSlices();
    const int m = sliceManual.load();
    if (guiSample == nullptr || m <= 0) return;
    const double len = (double) guiSample->length();
    // the set moves as a block and stays inside the track
    delta = juce::jlimit (-sliceAt[0].load(), juce::jmax (0.0, len - 128.0 - sliceAt[m - 1].load()), delta);
    for (int k = 0; k < m; ++k) sliceAt[k].store (sliceAt[k].load() + delta);
}

void Deck::sliceHere (double pos)
{
    freezeSlices();
    if (sliceManual.load() > 0) shiftSlices (pos - sliceAt[0].load());
}

void Deck::hitDown (int slice, float velocity, const BeatContext& ctxIn)
{
    const BeatContext ctx = stretched (ctxIn);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr || sample->length() < 64) return;
    const double p = slicePos (*sample, slice);
    if (p < 0.0) return;
    const int lenIdx = juce::jlimit (0, Params::hitLens.size() - 1, (int) pHitLen->load());
    const bool gate = (int) pHitMode->load() == 1;

    // optional timing quantize: the hit waits for the next grid step (measured on the host clock: hits bypass keylock)
    double delay = 0.0;
    const double q = Params::hitQuantBeats[juce::jlimit (0, Params::hitQuants.size() - 1, (int) pHitQ->load())];
    if (q > 0.0 && ctx.beatsPerSample > 0.0)
    {
        const double next = std::ceil (ctx.beatPos / q - 1.0e-6) * q;
        delay = (next - ctx.beatPos) / ctx.beatsPerSample;
    }

    // Rec pads: write the hit into the nearest sequencer step (it plays from there on the next pass)
    if (pSeq->load() > 0.5f && pSeqRec->load() > 0.5f && playing && ctx.beatsPerSample > 0.0)
    {
        const double stepBeats = Params::seqRateBeats[juce::jlimit (0, 3, (int) pSeqRate->load())];
        const int nSteps = seqSteps();
        const bool locked = pSync->load() > 0.5f && pQuant->load() > 0.5f;
        const double klBeats = pKeylock->load() > 0.5f ? klLatency * ctx.beatsPerSample : 0.0;
        const double heard = (locked ? ctx.beatPos + seqOff : seqBeatNow - klBeats) + delay * ctx.beatsPerSample;
        const long long abs = (long long) std::llround (heard / stepBeats);
        const int st = (int) (((abs % nSteps) + nSteps) % nSteps);
        seqSlice[st].store ((int8_t) (slice + 1));
        // the step is still to come (rounded up): the live hit is it, so don't play it twice this pass
        if ((double) abs * stepBeats > heard - 1.0e-9) seqSkipStep = st;
        for (auto& v : voices) if (v.active && v.fromSeq && ! v.started) v.active = false;
    }

    if (lenIdx == Params::hitLenHold && ! gate)
    {
        // Hold + One-Shot: the deck itself plays on from the slice (like jumping to a cue)
        jumpTo (playing ? quantizeJump (p, ctx) : p);
        playing = true;
        uiHitSlice = slice; uiHitCount.fetch_add (1);
        return;
    }
    startHit (slice, velocity, delay, false);
}

void Deck::startHit (int slice, float velocity, double delay, bool fromSeq)
{
    const double p = slicePos (*sample, slice);
    if (p < 0.0) return;
    const int lenIdx = juce::jlimit (0, Params::hitLens.size() - 1, (int) pHitLen->load());
    const bool gate = ! fromSeq && (int) pHitMode->load() == 1;
    const double len = (double) sample->length();
    const auto g = gridFor (*sample);
    double lenSrc = lenIdx == Params::hitLenToNext ? sliceEnd (*sample, slice) - p
                  : lenIdx == Params::hitLenHold ? len - p          // sequenced Hold: rings until the next hit chokes it
                                                 : g.pos (g.beat (p) + Params::hitLenBeats[lenIdx]) - p;
    lenSrc = juce::jlimit (64.0, juce::jmax (64.0, len - p), lenSrc);

    // pick a voice: a free one, else steal the oldest
    int vi = -1;
    for (int v = 0; v < maxVoices; ++v) if (! voices[v].active) { vi = v; break; }
    if (vi < 0)
    {
        vi = 0;
        for (int v = 1; v < maxVoices; ++v) if (voices[v].age < voices[vi].age) vi = v;
    }
    auto& v = voices[vi];
    v.active = true; v.releasing = false; v.started = false; v.gate = gate; v.slice = slice; v.fromSeq = fromSeq;
    v.pos = p; v.left = lenSrc; v.delay = delay; v.env = 0.f; v.age = ++voiceAge;
    const float vel = juce::jlimit (0.f, 1.f, velocity);
    v.gain = pHitVel->load() > 0.5f ? std::pow (vel, 0.7f) : 1.f;
    uiHitSlice = slice;
    uiHitCount.fetch_add (1);
    uiEventPos = (float) (p / len);
    uiEventCount.fetch_add (1);
}

void Deck::clearSeq (bool slices, bool fx)
{
    if (slices) for (auto& v : seqSlice) v.store (0);
    if (fx) for (auto& ln : seqLit) for (auto& v : ln) v.store (0);
}

void Deck::moveLoop (double deltaBeats)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr || loopLen <= 0.0) return;
    const auto g = gridFor (*sample);
    const double len = (double) sample->length();
    const double b0 = g.beat (loopStart) + deltaBeats;
    const double ns = g.pos (b0);
    const double nl = g.pos (b0 + (double) pLoopLen->load()) - ns;
    if (ns < 0.0 || ns + nl > len) return;
    const double into = juce::jlimit (0.0, nl, main.pos - loopStart);
    const double before = g.beat (main.pos);
    loopStart = ns; loopLen = juce::jlimit (64.0, len, nl);
    main.pos = loopStart + into;
    loopUnwrap -= g.beat (main.pos) - before;   // the deck's beat count carries on: it stays on the master beat
    markJump();
}

void Deck::hitUp (int slice)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked()) return;
    for (auto& v : voices)
        if (v.active && v.gate && v.slice == slice)
        {
            if (! v.started) v.active = false;   // released before its quantized start: never plays
            else v.releasing = true;
        }
}

void Deck::renderHits (float* L, float* R, int n, double speed, double adv, float gl, float gr)
{
    const bool stretchHits = std::abs (adv / juce::jmax (1.0e-6, speed) - 1.0) > 0.004;
    const double grainLen = 0.03 * outRate;                     // 30 ms grains, two of them 50% apart
    bool any = false;
    for (auto& v : voices) any |= v.active;
    if (! any && hitDuck >= 1.f) { uiHitPos = -1.0; return; }

    const int len = sample->length();
    const float att = (float) (1.0 / (0.0012 * outRate));      // ~1 ms attack: keeps the transient, no click
    const float rel = (float) (1.0 / (0.006 * outRate));       // ~6 ms release
    const float duckCoef = (float) (1.0 - std::exp (-1.0 / (0.002 * outRate)));
    const bool mono = (int) pHitVoices->load() == 0;
    const double relSrc = speed / rel;                          // source samples a release takes
    double shownPos = -1.0;
    unsigned shownAge = 0;

    for (int i = 0; i < n; ++i)
    {
        float hl = 0.f, hr = 0.f;
        bool holding = false;
        for (auto& v : voices)
        {
            if (! v.active) continue;
            if (! v.started)
            {
                if (v.delay >= 1.0) { v.delay -= 1.0; continue; }
                v.started = true;
                // grain A starts at its loudest point right on the slice start, so the attack is kept
                v.gPhase = 0.5; v.gStart[0] = v.pos - 0.5 * grainLen * speed; v.gStart[1] = v.pos;
                if (mono)   // choke: every other sounding hit fades out now
                    for (auto& o : voices)
                        if (&o != &v && o.active && o.started) o.releasing = true;
            }
            if (! v.releasing && (v.left <= relSrc * adv / juce::jmax (1.0e-6, speed) || v.pos >= len - 2)) v.releasing = true;
            v.env = v.releasing ? v.env - rel : juce::jmin (1.f, v.env + att);
            if (v.env <= 0.f && v.releasing) { v.active = false; continue; }
            float l, r;
            if (stretchHits)
            {
                // two Hann grains, half a grain apart (their windows add up to 1); each restarts at the
                // hit's current place in the slice, reading at the pitch speed
                l = r = 0.f;
                for (int gi = 0; gi < 2; ++gi)
                {
                    const double ph = std::fmod (v.gPhase + 0.5 * gi, 1.0);
                    const float w = (float) std::pow (std::sin (juce::MathConstants<double>::pi * ph), 2.0);
                    float gl2, gr2;
                    readFrame (juce::jlimit (0.0, (double) len - 1.0, v.gStart[gi] + ph * grainLen * speed), gl2, gr2);
                    l += gl2 * w; r += gr2 * w;
                }
                const double before = v.gPhase;
                v.gPhase += 1.0 / grainLen;
                if (v.gPhase >= 1.0) { v.gPhase -= 1.0; v.gStart[0] = v.pos; }            // grain A wraps
                if (before < 0.5 && v.gPhase >= 0.5) v.gStart[1] = v.pos;                // grain B wraps
            }
            else readFrame (juce::jlimit (0.0, (double) len - 1.0, v.pos), l, r);
            const float g = juce::jmax (0.f, v.env) * v.gain;
            hl += l * g; hr += r * g;
            v.pos += stretchHits ? adv : speed; v.left -= stretchHits ? adv : speed;
            if (! v.releasing) holding = true;
            if (v.age >= shownAge) { shownAge = v.age; shownPos = v.pos; }
        }
        // hits play on top of the track: the loop / track and the kit play independently (no slip mute)
        juce::ignoreUnused (holding, duckCoef);
        L[i] += hl * gl;
        R[i] += hr * gr;
    }
    uiHitPos = shownPos;
}

double Deck::startPos() const
{
    if (sample == nullptr) return 0.0;
    const double sp = startPoint.load();
    return juce::jlimit (0.0, (double) sample->length() - 1.0, sp >= 0.0 ? sp : juce::jmax (0.0, (double) gridAnchor.load()));
}

void Deck::pauseDeck()
{
    pendingPlay = false;
    playing = false;
    // back to the start: where the running loop begins (LOOP on), else the START marker
    if (pauseToStart && sample != nullptr) { main.pos = (loopWasOn && loopLen > 0.0) ? loopStart : startPos(); over.active = false; markJump(); }
}

void Deck::launchAt (double masterBeat, const BeatContext& ctxIn)
{
    juce::ignoreUnused (ctxIn);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr) return;
    playing = false;
    over.active = false;
    main.pos = startPos();
    markJump();
    holdHead();
    const double f = Params::stretchFactor[juce::jlimit (0, 6, (int) pStretch->load())];
    pendingPlay = true;
    pendingPlayBeat = masterBeat * f;
}

void Deck::togglePlay (const BeatContext& ctxIn)
{
    const BeatContext ctx = stretched (ctxIn);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr) return;
    if (pendingPlay) { pendingPlay = false; return; }   // pressed again while waiting: cancel
    if (playing) { pauseDeck(); return; }
    const bool ahead = pKeylock->load() > 0.5f || pitchKl;   // the engine runs klLatency ahead of what you hear
    // TO START: PLAY always begins at START (or the loop's start), also right after a load or a jump while stopped
    if (pauseToStart || main.pos >= sample->length() - 1 || main.pos < 0) main.pos = (loopWasOn && loopLen > 0.0) ? loopStart : startPos();
    holdHead();
    if (launchBeats > 0.0)
    {
        // launch magnet: start from START on the next boundary of the launch grid (master clock)
        const double nowBeat = ctxIn.beatPos + (ahead ? klLatency * ctxIn.beatsPerSample : 0.0);
        const double next = std::ceil (nowBeat / launchBeats - 1.0e-6) * launchBeats;
        markJump();
        if (next - nowBeat > 1.0e-3)
        {
            const double f = Params::stretchFactor[juce::jlimit (0, 6, (int) pStretch->load())];
            pendingPlay = true;
            pendingPlayBeat = next * f;
            return;
        }
        playing = true;
        seqAnchor = true; lastSeqStepAbs = LLONG_MIN;
        return;
    }
    if (pauseToStart && pSync->load() > 0.5f)
    {
        // start from the start marker exactly: a synced deck waits for the next master beat (at most one beat), so the
        // marker lands on the beat (moving the playhead to the master's phase would start it somewhere else)
        const double nowBeat = ctxIn.beatPos + (ahead ? klLatency * ctxIn.beatsPerSample : 0.0);   // (else a press just before a beat started late and lost its first part)
        const double next = std::ceil (nowBeat - 1.0e-6);
        markJump();
        if (next - nowBeat > 1.0e-3)
        {
            const double f = Params::stretchFactor[juce::jlimit (0, 6, (int) pStretch->load())];
            pendingPlay = true;
            pendingPlayBeat = next * f;
            return;
        }
        playing = true;
        seqAnchor = true; lastSeqStepAbs = LLONG_MIN;
        return;
    }
    playing = true;
    if (playing) { seqAnchor = true; lastSeqStepAbs = LLONG_MIN; }
    // starting a synced deck lines its grid up with the master beat
    if (playing && pSync->load() > 0.5f) main.pos = quantizeJump (main.pos, ctx);
    markJump();
    holdHead();
}

void Deck::stop()
{
    playing = false;
    pendingPlay = false;
    main.pos = sample != nullptr ? startPos() : 0.0;   // STOP goes back to the START marker
    over.active = false;
}

// DATA MASH: corrupts the glitch like a broken codec. The sound is cut into blocks (32-1024 samples);
// each block gets one kind of damage, chosen at random, more often and harsher as Mash goes up:
//   repeat an earlier block (datamosh frame smear) / bit-crush + flipped bits / byte-swapped 16-bit words /
//   sample-and-hold decimation / clean pass-through.
void Deck::mashSample (float& l, float& r)
{
    const float m = mashNow;
    if (mashBlockLeft <= 0)
    {
        mashBlockLen = 32 << rng.nextInt (6);                      // 32 ... 1024 samples
        mashBlockLeft = mashBlockLen;
        mashKind = rng.nextFloat() < 0.15f + 0.8f * m ? 1 + rng.nextInt (4) : 0;
        mashReadBack = juce::jlimit (1, mashHist - 1, mashBlockLen * (1 + rng.nextInt (3)));
        mashHoldLeft = 0;
    }
    --mashBlockLeft;
    const float inL = l, inR = r;
    switch (mashKind)
    {
        case 1:   // smear: replay audio from a block or three ago
        {
            int idx = mashW - mashReadBack; if (idx < 0) idx += mashHist;
            l = mashBufL[idx]; r = mashBufR[idx];
            break;
        }
        case 2:   // bit damage: drop to a few bits and flip random ones
        {
            const int bits = juce::jlimit (3, 16, 16 - (int) (m * 12.f));
            const float q = (float) (1 << (bits - 1));
            auto dmg = [&] (float x)
            {
                int v = (int) std::round (juce::jlimit (-1.f, 1.f, x) * q);
                if (rng.nextFloat() < m * 0.04f) v ^= 1 << rng.nextInt (juce::jmax (1, bits - 2));
                return (float) v / q;
            };
            l = dmg (l); r = dmg (r);
            break;
        }
        case 3:   // byte swap: read each 16-bit sample with its bytes the wrong way round
        {
            auto swp = [&] (float x)
            {
                const auto v = (juce::uint16) (juce::int16) juce::jlimit (-32767.f, 32767.f, x * 32767.f);
                const auto s = (juce::int16) (juce::uint16) ((v >> 8) | (v << 8));
                return (float) s / 32767.f * (0.25f + 0.35f * m);
            };
            l = swp (l); r = swp (r);
            break;
        }
        case 4:   // decimate: hold samples for up to 24 at a time
        {
            if (mashHoldLeft-- <= 0) { mashHoldLeft = 1 + (int) (m * 23.f * rng.nextFloat()); mashHoldL = l; mashHoldR = r; }
            l = mashHoldL; r = mashHoldR;
            break;
        }
        default: break;
    }
    mashBufL[mashW] = inL; mashBufR[mashW] = inR;
    if (++mashW >= mashHist) mashW = 0;
}

// Each time the stutter slice comes round: Roll shortens the next repeat (down to 1/64 beat), Decay fades it
void Deck::stutterWrapped()
{
    ++stutCount;
    const double minLen = srcPerBeat() / 64.0;
    const double shrink = std::pow (0.5, (double) stutRollNow * stutCount / 4.0);   // full Roll halves it every 4 repeats
    over.loopLen = juce::jmax (minLen, stutBaseLen * shrink);
    over.pos = over.loopStart;
    over.gain = (float) std::pow (1.0 - 0.45 * stutDecayNow, (double) stutCount);
    over.gain = juce::jmax (stutDecayNow > 0.99f ? 0.f : 0.05f, over.gain);
}

void Deck::markJump()
{
    declickCount = declickLen;
    grainNeedsReset = true;
}

void Deck::render (juce::AudioBuffer<float>& out, int numSamples, const BeatContext& hostCtx)
{
    out.clear();
    kitTapUsed = false;
    // With keylock the engine runs ahead by the stretcher's latency, so what you hear is exactly on the grid
    // KEY on: tempo changes keep the pitch, PITCH keeps the tempo. KEY off: tempo changes bend the pitch (varispeed),
    // but PITCH still keeps the tempo (the stretcher moves the pitch only)
    const bool keyOn = pKeylock->load() > 0.5f;
    if (std::abs (pPitch->load()) > 0.005f) pitchKl = true;
    else if (! uiPlaying.load()) pitchKl = false;
    const bool klOn = keyOn || pitchKl;
    BeatContext ctx = stretched (hostCtx);
    if (klOn) ctx.beatPos += klLatency * ctx.beatsPerSample;
    {
        const double f = Params::stretchFactor[juce::jlimit (0, 6, (int) pStretch->load())];
        if (f != lastStretch) { lastStretch = f; seqAnchor = true; lastSeqStepAbs = LLONG_MIN; }
    }
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || sample == nullptr || sample->length() < 4)
    {
        uiPlaying = false;
        kitClockOk = false;
        return;
    }

    const double len = (double) sample->length();
    const double srcRatio = sample->sampleRate / outRate;
    // the grid: every real beat of the track (beat map) or a straight one; the local beat length drives the
    // speed, so a drifting track is played back exactly on the master beat, beat by beat
    const Grid g = gridFor (*sample);
    const double spbLocal = g.spbAt (main.pos);
    const bool sync = pSync->load() > 0.5f;
    const double tempoRatio = sync ? ctx.bpm / (sample->sampleRate * 60.0 / spbLocal) : (double) pRate->load();
    const double pitchRatio = std::pow (2.0, pPitch->load() / 12.0);
    const bool keylock = klOn && numSamples <= klIn.getNumSamples();
    const double dir = pRev->load() > 0.5f ? -1.0 : 1.0;
    const bool wrap = pWrap->load() > 0.5f || pKitOn->load() > 0.5f;   // KIT ON: the track always loops (the kit keeps its clock)
    const double headSpeed = srcRatio * tempoRatio * (keylock ? 1.0 : pitchRatio);
    kitClockOk = spbLocal > 1.0;
    kitTrackBpm = kitClockOk ? sample->sampleRate * 60.0 / spbLocal : 0.0;
    kitClockBps = kitClockOk ? headSpeed / spbLocal : 0.0;
    kitClockBeat = kitClockOk ? g.beat (main.pos) : 0.0;

    bool allUnity = true;
    for (int s = 0; s < Params::numStems; ++s)
    {
        stemTarget[s] = pStemMute[s]->load() > 0.5f ? 0.f : pStemVol[s]->load();
        if (std::abs (stemTarget[s] - 1.f) > 1.0e-4f || std::abs (stemGain[s] - 1.f) > 1.0e-4f) allUnity = false;
    }
    // Play the original mix when every stem is at unity: identical sound, quarter of the CPU
    useStems = sample->hasStems && ! allUnity;
    const float stemCoef = (float) (1.0 - std::exp (-1.0 / (0.01 * outRate)));

    const float gain = pGain->load() * juce::Decibels::decibelsToGain (pTrim->load()), pan = pPan->load();
    gainL.setTargetValue (gain * juce::jmin (1.f, 1.f - pan));
    gainR.setTargetValue (gain * juce::jmin (1.f, 1.f + pan));

    // ---- Loop (on main head) ----
    const bool loopOn = pLoop->load() > 0.5f;
    if (loopOn && ! loopWasOn)
    {
        loopStart = main.pos;
        // Quantize: the loop starts on the grid point at or just before the playhead, so it stays in time
        if (pQuant->load() > 0.5f)
        {
            const double q = juce::jmin (1.0, juce::jmax (1.0 / 8.0, (double) pLoopLen->load()));
            loopStart = g.pos (std::floor (g.beat (main.pos) / q + 1.0e-6) * q);
        }
    }
    // the loop is exactly Loop Len beats of the track's own grid, so it cuts on the music's beats
    const double loopBeats = (double) pLoopLen->load();
    if (loopOn) loopLen = juce::jlimit (64.0, len, g.pos (g.beat (loopStart) + loopBeats) - loopStart);
    else loopLen = 0.0;
    if (loopOn != loopWasOn) loopUnwrap = 0.0;
    loopWasOn = loopOn;
    {
        // TAKE LANES on this very loop: play its comp
        int ci = compForced;
        if (loopLen > 0.0)
            for (int i = 0; i < (int) loopComps.size() && ci < 0; ++i)
                if (std::abs (loopComps[(size_t) i]->start - loopStart) < 64.0 && std::abs (loopComps[(size_t) i]->len - loopLen) < 0.02 * loopLen) ci = i;
        const auto* was = compNow;
        compNow = ci >= 0 && ci < (int) loopComps.size() ? loopComps[(size_t) ci].get() : nullptr;
        if (compNow != was) markJump();
        uiComp = compNow != nullptr ? ci : -1;
    }

    // ---- Repeat (beat repeat with slip) ----
    const bool repeatParam = pRepeat->load() > 0.5f;
    const double repBeats = (double) pRepLen->load();
    auto repLenAt = [&] (double st) { return juce::jmax (16.0, g.pos (g.beat (st) + repBeats) - st); };

    // ---- Step sequencer: runs on the master clock (grid-locked) or along with the track (free) ----
    const bool seqOn = pSeq->load() > 0.5f;
    const double seqBeats = Params::seqRateBeats[juce::jlimit (0, 3, (int) pSeqRate->load())];
    const int nSteps = seqSteps();
    bool laneAny[Params::numLanes] {};
    bool sliceAny = false;
    if (seqOn)
        for (int st = 0; st < nSteps; ++st)
        {
            sliceAny |= seqSlice[st].load (std::memory_order_relaxed) > 0;
            for (int ln = 0; ln < Params::numLanes; ++ln) laneAny[ln] |= seqLit[ln][st].load (std::memory_order_relaxed) != 0;
        }
    const bool seqLocked = sync && pQuant->load() > 0.5f;
    if (seqAnchor || ! seqOn)
    {
        // step 1 = the track's beat at the playhead when it starts (its downbeat if started from a bar)
        seqOff = std::round (g.beat (main.pos) + loopUnwrap - ctx.beatPos);
        seqFree = g.beat (main.pos);
        if (playing) seqAnchor = false;
    }
    auto stepOf = [&] (double b) { const long long a = (long long) std::floor (b / seqBeats + 1.0e-9); return (int) (((a % nSteps) + nSteps) % nSteps); };
    auto laneUsed = [&] (int ln) { return laneAny[ln]; };
    int curStep = 0;   // set per sample below
    auto litAt = [&] (int ln, double) { return laneAny[ln] && seqLit[ln][curStep].load (std::memory_order_relaxed) != 0; };

    const bool stutParam = pStutter->load() > 0.5f;
    stutRollNow = pStutRoll->load(); stutDecayNow = pStutDecay->load();
    bool repeatOn = repeatParam;   // re-evaluated per sample below

    const bool chopOn = pChop->load() > 0.5f || laneUsed (Params::laneChop);
    const double chopBeat = juce::jmax (1.0 / 64.0, (double) pChopRate->load());
    const double chopLenSrc = juce::jmax (1.0 / 8.0, (double) pChopLen->load()) * spbLocal;
    const double chopPos = juce::jlimit (-1.0, 1.0, (double) pChopPos->load());
    const bool glitchOn = pGlitch->load() > 0.5f || laneUsed (Params::laneGlitch);
    const bool glitchSeq = laneUsed (Params::laneGlitch), chopSeq = laneUsed (Params::laneChop);
    const float glitchAmt = pGlitchAmt->load();
    const int glitchMode = (int) pGlitchMode->load();
    const double glitchGrid = juce::jmax (1.0 / 64.0, (double) pGlitchGrid->load());
    const double glitchSizeSrc = juce::jmax (1.0 / 256.0, (double) pGlitchSize->load()) * spbLocal;
    const double glitchLenSrc = juce::jmax (1.0 / 8.0, (double) pGlitchLen->load()) * spbLocal;
    const double glitchPos = juce::jlimit (-1.0, 1.0, (double) pGlitchPos->load());
    const float mashKnob = pMash->load();
    if (! repeatOn && ! chopOn && ! glitchOn && ! stutParam && ! laneUsed (Params::laneRepeat) && ! laneUsed (Params::laneStutter) && over.active)
    { over.active = false; stutActive = false; markJump(); }

    const bool tdOn = pTd->load() > 0.5f;
    const int tdMode = (int) pTdMode->load();
    const double tdDepth = pTdDepth->load();
    const double smoothFast = 1.0 - std::exp (-1.0 / (0.06 * outRate));
    const double smoothSlow = 1.0 - std::exp (-1.0 / (0.15 * outRate));

    float* L = out.getWritePointer (0);
    float* R = out.getWritePointer (1);

    // ---- Keylock switched: keep what you hear continuous (the engine now runs ahead / no longer does) ----
    if (keylock != klWasOn)
    {
        if (playing && over.active == false)
            main.pos = wrapPos (main.pos + (keylock ? 1.0 : -1.0) * klLatency * srcRatio * tempoRatio * dir);
        stretch.reset();
        markJump();
    }

    // ---- Grid lock: keep a synced deck on the master beat phase ----
    phaseNudge = 1.0;
    uiPhaseErr = 0.f;
    if (sync && playing && pQuant->load() > 0.5f)
    {
        double e = g.beat (main.pos) + loopUnwrap - ctx.beatPos;
        e -= std::round (e);                                  // -0.5 .. 0.5 beats
        uiPhaseErr = (float) e;
        const bool free = ! over.active && dir > 0.0 && ! tdOn && std::abs (tdSpeed - 1.0) < 1.0e-3;
        if (free)
        {
            if (std::abs (e) > 0.06)
            {
                // an effect or a manual move threw it off: snap back onto the grid (de-clicked)
                const double unwrapped = g.beat (main.pos) + loopUnwrap - e;
                main.pos = g.pos (g.beat (main.pos) - e);
                if (loopLen > 0.0) { while (main.pos >= loopStart + loopLen) main.pos -= loopLen; while (main.pos < loopStart) main.pos += loopLen; }
                main.pos = wrapPos (main.pos);
                loopUnwrap = unwrapped - g.beat (main.pos);
                markJump();
            }
            else
            {
                // small drift: bend the speed slightly (max 2%) to pull it back within about half a second
                const double beatsPerSec = juce::jmax (1.0, ctx.bpm) / 60.0;
                phaseNudge = 1.0 - juce::jlimit (-0.02, 0.02, e / (0.5 * beatsPerSec));
            }
        }
    }
    bool klTdPitch = true;
    double dirHeard = dir;

    for (int i = 0; i < numSamples; ++i)
    {
        const double beat = ctx.beatPos + i * ctx.beatsPerSample;

        if (pendingPlay && beat >= pendingPlayBeat)
        {
            // the launch boundary: start right here, from where the deck was placed (its START marker)
            pendingPlay = false;
            playing = true;
            seqAnchor = true; lastSeqStepAbs = LLONG_MIN;
        }
        if (pendingCue >= 0 && beat >= pendingBeat)
        {
            const int c = pendingCue;
            pendingCue = -1;
            if (cues[c].load() >= 0.0) fireCue (c, ctx);
        }

        for (int s = 0; s < Params::numStems; ++s) stemGain[s] += (stemTarget[s] - stemGain[s]) * stemCoef;

        if (! playing)
        {
            if (keylock) { klGain.setSample (0, i, gainL.getNextValue()); klGain.setSample (1, i, gainR.getNextValue()); }
            else { gainL.skip (1); gainR.skip (1); }
            continue;
        }

        // ---- Sequencer step: slice hits are scheduled to sound exactly on the step (after keylock) ----
        const double seqB = seqLocked ? beat + seqOff : seqFree;
        seqBeatNow = seqB;
        {
            const long long a = (long long) std::floor (seqB / seqBeats + 1.0e-9);
            curStep = (int) (((a % nSteps) + nSteps) % nSteps);
            if (seqOn && a != lastSeqStepAbs)
            {
                if (lastSeqStepAbs != LLONG_MIN && sliceAny)
                {
                    const int sl = seqSlice[curStep].load (std::memory_order_relaxed);
                    if (sl > 0 && curStep != seqSkipStep) startHit (sl - 1, 1.f, (double) i + (keylock ? (double) klLatency : 0.0), true);
                }
                if (curStep != seqSkipStep || lastSeqStepAbs == LLONG_MIN) seqSkipStep = -1;
                lastSeqStepAbs = a;
            }
        }
        const double stepBeat = seqB;
        const bool stutNow = stutParam || litAt (Params::laneStutter, stepBeat);
        if (stutNow && ! stutWas)
        {
            // capture a slice that starts on the grid (Stutter Rate) at or just before the playhead
            double st = main.pos;
            const double stutBeats = juce::jmax (1.0 / 64.0, (double) pStutRate->load());
            if (pQuant->load() > 0.5f) st = g.pos (std::floor (g.beat (main.pos) / stutBeats + 1.0e-6) * stutBeats);
            const double stutLenHere = juce::jmax (16.0, g.pos (g.beat (st) + stutBeats) - st);
            stutActive = true; stutCount = 0; stutBaseLen = stutLenHere;
            over.active = true; over.pos = wrapPos (st); over.loopStart = over.pos; over.loopLen = stutLenHere; kitOff = 0.0;
            over.speedMul = 1.0; over.gain = 1.f; over.kind = okStutter;
            uiEventPos = (float) (over.pos / len); uiEventCount.fetch_add (1);
            markJump();
        }
        if (! stutNow && stutWas) { stutActive = false; over.active = false; lastGlitchStep = lastChopStep = -1; repeatWasOn = false; markJump(); }
        stutWas = stutNow;

        // ---- Repeat (beat repeat with slip; the sequencer can trigger it per step) ----
        repeatOn = ! stutActive && (repeatParam || litAt (Params::laneRepeat, stepBeat));
        if (! stutActive)
        {
            if (repeatOn && ! repeatWasOn)
            {
                repeatStart = main.pos;
                over.pos = main.pos; kitOff = 0.0;
                over.speedMul = 1.0;
                over.gain = 1.f;
                markJump();
            }
            if (! repeatOn && repeatWasOn) { over.active = false; lastGlitchStep = lastChopStep = -1; markJump(); }
            repeatWasOn = repeatOn;
            if (repeatOn) { over.active = true; over.loopStart = repeatStart; over.loopLen = repLenAt (repeatStart); over.kind = okRepeat; }
        }
        const bool revNow = dir < 0.0 || litAt (Params::laneRev, stepBeat);
        const double dirNow = revNow ? -1.0 : 1.0;
        dirHeard = dirNow;
        const bool mashLit = litAt (Params::laneMash, stepBeat);

        // ---- Step-based playhead effects ----
        if (! repeatOn && ! stutActive)
        {
            // GLITCH: every Glitch Rate step, roll the dice (Glitch Chance). A hit replaces the sound until the next step
            // with one glitch (Glitch Mode, or a random one in Mix). Steps without a glitch fall through to Chop / normal play.
            if (glitchOn)
            {
                const long long step = (long long) std::floor (beat / glitchGrid);
                if (step != lastGlitchStep)
                {
                    lastGlitchStep = step;
                    glitchHolding = glitchSeq ? litAt (Params::laneGlitch, stepBeat) : rng.nextFloat() < glitchAmt;
                    if (glitchHolding)
                    {
                        // Mirrors Chop: the glitch is taken from a beat-aligned point inside a window of Glitch Len,
                        // placed behind / around / ahead of the playhead by Glitch Pos, on the Glitch Step grid.
                        const double ws = main.pos - glitchLenSrc * (1.0 - glitchPos) * 0.5;
                        const double we = ws + glitchLenSrc;
                        const long long k0 = (long long) std::ceil (g.beat (ws) / glitchGrid - 1e-6);
                        const long long k1 = (long long) std::floor (g.beat (we) / glitchGrid + 1e-6) - 1;
                        const double src = k1 >= k0 ? wrapPos (g.pos ((double) (k0 + (long long) rng.nextInt ((int) juce::jmin<long long> (1 << 20, k1 - k0 + 1))) * glitchGrid))
                                                    : main.pos;
                        over.active = true; kitOff = 0.0;
                        over.pos = src;
                        over.speedMul = 1.0;
                        over.loopLen = 0.0;
                        over.gain = 1.f;
                        const int type = glitchMode == 0 ? 1 + rng.nextInt (mashKnob > 0.01f ? 7 : 6) : glitchMode;
                        mashNow = type == 7 ? juce::jmax (0.75f, mashKnob) : mashKnob;
                        mashBlockLeft = 0;
                        switch (type)
                        {
                            case 1:   // stutter: loop a tiny slice (Glitch Size; Any Glitch sometimes halves it)
                                over.loopStart = src;
                                over.loopLen = glitchSizeSrc * (glitchMode == 0 && rng.nextBool() ? 0.5 : 1.0);
                                over.kind = okStutter; break;
                            case 2: over.speedMul = -1.0; over.kind = okReverse; break;
                            case 3: over.speedMul = 2.0;  over.kind = okOctUp; break;
                            case 4: over.speedMul = 0.5;  over.kind = okOctDown; break;
                            case 5: over.gain = 0.f;      over.kind = okDropout; break;
                            case 6:   // jump: play straight on from the picked point (a single chop)
                                over.kind = okJump; break;
                            default:  // mash: datamosh the picked point hard
                                over.kind = okMash; break;
                        }
                        uiEventPos = (float) (over.pos / len);
                        uiEventCount.fetch_add (1);
                        markJump();
                    }
                    else { mashNow = 0.f; if (over.active) { over.active = false; markJump(); } }
                }
            }
            else { glitchHolding = false; mashNow = 0.f; }

            if (chopOn && ! glitchHolding)
            {
                const long long step = (long long) std::floor (beat / chopBeat);
                if (step != lastChopStep)
                {
                    lastChopStep = step;
                    // window of length Chop Len placed behind / around / ahead of the playhead by Chop Pos;
                    // a grid-aligned slice from inside it plays on every step (15% of steps play straight through)
                    const double ws = main.pos - chopLenSrc * (1.0 - chopPos) * 0.5;
                    const double we = ws + chopLenSrc;
                    const long long k0 = (long long) std::ceil (g.beat (ws) / chopBeat - 1e-6);
                    const long long k1 = (long long) std::floor (g.beat (we) / chopBeat + 1e-6) - 1;
                    if (k1 >= k0 && (chopSeq ? litAt (Params::laneChop, stepBeat) : rng.nextFloat() > 0.15f))
                    {
                        const long long k = k0 + (long long) rng.nextInt ((int) juce::jmin<long long> (1 << 20, k1 - k0 + 1));
                        over.active = true; kitOff = 0.0;
                        over.pos = wrapPos (g.pos ((double) k * chopBeat));
                        over.speedMul = 1.0;
                        over.loopLen = 0.0;
                        over.gain = 1.f;
                        over.kind = okChop;
                        uiEventPos = (float) (over.pos / len);
                        uiEventCount.fetch_add (1);
                        markJump();
                    }
                    else if (over.active) { over.active = false; markJump(); }
                }
            }
        }

        // ---- Time distortion ----
        bool tdApplyToPitch = false;
        if (tdOn)
        {
            switch (tdMode)
            {
                case 0: tdSpeed = juce::jmax (0.0, tdSpeed - 1.0 / ((0.15 + tdDepth * 2.0) * outRate)); tdApplyToPitch = true; break;
                case 1: tdSpeed = 1.0 + tdDepth * 0.7 * std::sin (juce::MathConstants<double>::twoPi * beat); break;
                case 2: tdSpeed += (0.5 - tdSpeed) * smoothFast; break;
                case 3:
                {
                    const long long hb = (long long) std::floor (beat * 2.0);
                    if (hb != lastWarpBeat) { lastWarpBeat = hb; warpTarget = 1.0 + tdDepth * 0.8 * (rng.nextDouble() * 2.0 - 1.0); }
                    tdSpeed += (warpTarget - tdSpeed) * smoothSlow;
                    break;
                }
                default: tdSpeed += (-(1.0 + tdDepth * 3.0) - tdSpeed) * smoothFast; tdApplyToPitch = true; break;
            }
        }
        else
        {
            tdSpeed += (1.0 - tdSpeed) * smoothFast;
            tdApplyToPitch = true;
        }

        // the loop part reads the effect's head only when the effect cuts the loop (AUDIO: KIT = the loop plays on as normal)
        const bool overLoop = over.active && (over.kind == okRepeat ? pRepLoop->load() > 0.5f
                                              : over.kind == okStutter && stutActive ? pStutLoop->load() > 0.5f
                                              : over.kind == okChop ? pChopLoop->load() > 0.5f
                                              : over.kind == okStutter || over.kind == okReverse || over.kind == okOctUp || over.kind == okOctDown
                                                || over.kind == okDropout || over.kind == okJump || over.kind == okMash ? pGlitchLoop->load() > 0.5f : true);
        if (overLoop != lastOverLoop) { lastOverLoop = overLoop; markJump(); }
        Head& h = overLoop ? over : main;
        const double headStep = headSpeed * dirNow * tdSpeed * (over.active ? over.speedMul : main.speedMul);

        // ---- The kit follows Repeat / Stutter / Chop / Glitch: read its own output this far back ----
        if ((size_t) i < kitTap.size())
        {
            const bool stutK = over.kind == okStutter && stutActive;
            const bool follow = over.active && (over.kind == okRepeat ? pRepKit->load() > 0.5f
                                               : stutK ? pStutKit->load() > 0.5f
                                               : over.kind == okChop ? pChopKit->load() > 0.5f
                                               : pGlitchKit->load() > 0.5f);
            if (follow && playing)
            {
                const double ms = headSpeed * dirNow * tdSpeed * phaseNudge;
                if (std::abs (ms) > 1.0e-3) kitTapNow = (main.pos + kitOff - over.pos) / ms;
                kitTap[(size_t) i] = (float) juce::jmax (0.0, kitTapNow);
                kitTapGain[(size_t) i] = over.gain;
                // the loop on the master clock: its length in beats of the track's grid, as master-time samples
                const double lb = over.loopLen > 0.0 ? g.beat (over.loopStart + over.loopLen) - g.beat (over.loopStart) : 0.0;
                kitLoop[(size_t) i] = (lb > 0.0 && over.speedMul == 1.0) ? (float) (lb / juce::jmax (1.0e-9, ctx.beatsPerSample)) : 0.f;
                kitTapUsed = true;
            }
            else { kitTap[(size_t) i] = 0.f; kitTapGain[(size_t) i] = 1.f; kitLoop[(size_t) i] = 0.f; kitTapNow = 0.0; }
        }

        // ---- Read ----
        float l = 0.f, r = 0.f;
        readFrame (wrapPos (h.pos), l, r);
        klTdPitch = tdApplyToPitch;
        l *= h.gain; r *= h.gain;
        if (mashLit && ! (glitchHolding && mashNow > 0.001f)) { mashNow = juce::jmax (0.8f, pMash->load()); mashSample (l, r); }
        else if (glitchHolding && mashNow > 0.001f && pGlitchLoop->load() > 0.5f) mashSample (l, r);

        // ---- De-click after discontinuities ----
        if (declickCount > 0)
        {
            const float k = 1.f - (float) declickCount / (float) declickLen;
            l = lastL + (l - lastL) * k;
            r = lastR + (r - lastR) * k;
            --declickCount;
        }
        lastL = l; lastR = r;

        if (keylock)
        {
            // raw into the stretcher; volume/pan applied after it so the faders respond instantly
            L[i] = l; R[i] = r;
            klGain.setSample (0, i, gainL.getNextValue());
            klGain.setSample (1, i, gainR.getNextValue());
        }
        else
        {
            L[i] = l * gainL.getNextValue();
            R[i] = r * gainR.getNextValue();
        }

        // ---- Advance heads ----
        const double mainStep = headSpeed * dirNow * tdSpeed * phaseNudge;
        main.pos += mainStep;
        seqFree += std::abs (mainStep) / juce::jmax (1.0, spbLocal);
        if (loopLen > 0.0)
        {
            if (main.pos >= loopStart + loopLen) { main.pos -= loopLen; kitOff += loopLen; loopUnwrap += loopBeats; if (! over.active) markJump(); }
            else if (main.pos < loopStart) { main.pos += loopLen; kitOff -= loopLen; loopUnwrap -= loopBeats; if (! over.active) markJump(); }
        }
        else if (main.pos >= len || main.pos < 0.0)
        {
            if (wrap) { const double w = wrapPos (main.pos); kitOff += main.pos - w; main.pos = w; }
            else { playing = false; main.pos = mainStep >= 0 ? 0.0 : len - 1.0; over.active = false; }
        }

        if (over.active)
        {
            over.pos += headStep;
            if (over.loopLen > 0.0)
            {
                if (over.pos >= over.loopStart + over.loopLen) { over.pos -= over.loopLen; markJump(); if (stutActive) stutterWrapped(); }
                else if (over.pos < over.loopStart) { over.pos += over.loopLen; markJump(); }
            }
            else over.pos = wrapPos (over.pos);
        }
    }

    // ---- Keylock: put the pitch back (tempo and nudges change speed only; effects that bend pitch keep their pitch) ----
    if (keylock)
    {
        const double heard = tempoRatio * phaseNudge * (klTdPitch ? 1.0 : juce::jmax (0.05, std::abs (tdSpeed)));
        stretch.setTransposeFactor ((float) juce::jlimit (0.25, 4.0, keyOn ? pitchRatio / heard : pitchRatio), klTonal);
        const float* ins[2] { L, R };
        float* outs[2] { klOut.getWritePointer (0), klOut.getWritePointer (1) };
        stretch.process (ins, numSamples, outs, numSamples);
        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::multiply (out.getWritePointer (c), klOut.getReadPointer (c), klGain.getReadPointer (c), numSamples);
    }
    klWasOn = keylock;

    // ---- A slice pattern replaces the track (unless Track Under Slices is on): the track runs on silently ----
    {
        const float target = (playing && ((seqOn && sliceAny && pSeqTrack->load() < 0.5f) || kitReplaces.load())) ? 0.f : 1.f;
        if (target != trackGainNow || target < 1.f)
        {
            const float step = (float) (1.0 / (0.004 * outRate));
            for (int i = 0; i < numSamples; ++i)
            {
                trackGainNow = target > trackGainNow ? juce::jmin (target, trackGainNow + step) : juce::jmax (target, trackGainNow - step);
                L[i] *= trackGainNow; R[i] *= trackGainNow;
            }
        }
    }
    // ---- Finger-drum hits: their own voices, after keylock, so a pad sounds the instant you hit it ----
    {
        const float pan = pPan->load(), g = pGain->load() * juce::Decibels::decibelsToGain (pTrim->load());
        // keylock: hits keep their pitch and follow the tempo (time-stretched); off: varispeed, like the deck
        // (PITCH with KEY off: the pitch moves, the time follows the tempo, varispeed for tempo changes)
        const bool hk = keylock && keyOn;
        renderHits (L, R, numSamples, srcRatio * pitchRatio * (hk ? 1.0 : tempoRatio), srcRatio * tempoRatio * (keylock ? 1.0 : pitchRatio),
                    g * juce::jmin (1.f, 1.f - pan), g * juce::jmin (1.f, 1.f + pan));
    }

    // ---- HP / LP filters ----
    {
        const float nyq = (float) (outRate * 0.45);
        // one DJ filter knob: left of centre sweeps a low pass down to 80 Hz, right sweeps a high pass up to 8 kHz
        const float fk = pFilter->load();
        const float hpHz = fk > 0.02f ? 20.f * std::pow (400.f, (fk - 0.02f) / 0.98f) : 20.f;
        const float lpHz = fk < -0.02f ? 20000.f * std::pow (0.004f, (-fk - 0.02f) / 0.98f) : 20000.f;
        hpSm.setTargetValue (juce::jlimit (20.f, nyq, hpHz));
        lpSm.setTargetValue (juce::jlimit (20.f, nyq, lpHz));
        const bool hpActive = hpSm.getTargetValue() > 21.f || hpSm.isSmoothing();
        const bool lpActive = lpSm.getTargetValue() < 19900.f || lpSm.isSmoothing();
        if (hpActive && ! hpWasActive) hpf.reset();
        if (lpActive && ! lpWasActive) lpf.reset();
        hpWasActive = hpActive; lpWasActive = lpActive;
        if (hpActive || lpActive)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                if ((i & 15) == 0)
                {
                    if (hpActive) hpf.setCutoffFrequency (hpSm.skip (juce::jmin (16, numSamples - i)));
                    if (lpActive) lpf.setCutoffFrequency (lpSm.skip (juce::jmin (16, numSamples - i)));
                }
                float l = L[i], r = R[i];
                if (hpActive) { l = hpf.processSample (0, l); r = hpf.processSample (1, r); }
                if (lpActive) { l = lpf.processSample (0, l); r = lpf.processSample (1, r); }
                L[i] = l; R[i] = r;
            }
        }
        else { hpSm.setCurrentAndTargetValue (hpSm.getTargetValue()); lpSm.setCurrentAndTargetValue (lpSm.getTargetValue()); }
    }

    if (glitchOn) { uiGlitchStart = main.pos - glitchLenSrc * (1.0 - glitchPos) * 0.5; uiGlitchEnd = uiGlitchStart.load() + glitchLenSrc; }
    else { uiGlitchStart = -1.0; uiGlitchEnd = -1.0; }
    uiMash = (glitchHolding && playing) ? mashNow : 0.f;
    if (chopOn) { uiChopStart = main.pos - chopLenSrc * (1.0 - chopPos) * 0.5; uiChopEnd = uiChopStart.load() + chopLenSrc; }
    else { uiChopStart = -1.0; uiChopEnd = -1.0; }
    // (the scope is fed by the processor with the deck's whole output: track + kit + inserts)
    // what you hear lags the engine by the keylock latency
    const double klBack = keylock ? klLatency * headSpeed * dir * tdSpeed : 0.0;
    if (over.active) { uiPos = wrapPos (over.pos - klBack); uiHoldLeft = 0; }
    else if (! playing) uiPos = wrapPos (main.pos);                          // stopped or waiting: PLAY begins exactly here
    else if (keylock && uiHoldLeft > 0) uiPos = wrapPos (uiHoldPos);         // started, but not heard yet
    else uiPos = wrapPos (main.pos - klBack);
    if (playing) uiHoldLeft = juce::jmax (0, uiHoldLeft - numSamples);
    {
        const double sm = over.active ? over.speedMul : 1.0;
        uiOverKind = over.active ? (over.gain < 0.01f ? (int) okDropout : over.kind) : (int) okNone;
        uiSpeed = playing ? (float) (dirHeard * tdSpeed * sm) : 0.f;
        const double heard = pitchRatio * std::abs (sm) * (std::abs (tdSpeed) > 1.0e-3 ? std::abs (tdSpeed) : 1.0);
        uiSemis = playing ? (float) (12.0 * std::log2 (juce::jmax (1.0e-3, heard))) : 0.f;
        uiRepeatPhase = (over.active && over.loopLen > 0.0) ? (float) juce::jlimit (0.0, 1.0, (over.pos - over.loopStart) / over.loopLen) : 0.f;
    }
    uiPlaying = playing;
    uiPending = pendingPlay;
    uiStutter = stutActive;
    {
        // step you hear now (the engine runs ahead by the keylock latency)
        const double hb = seqBeatNow - (keylock ? klLatency * ctx.beatsPerSample * (seqLocked ? 1.0 : tempoRatio) : 0.0);
        uiSeqStep = (seqOn && playing) ? stepOf (hb) : -1;
    }
    uiLoopStart = loopLen > 0.0 ? loopStart : (repeatOn ? repeatStart : -1.0);
    uiLoopLen = loopLen > 0.0 ? loopLen : (repeatOn ? repLenAt (repeatStart) : 0.0);
}

void Deck::bounceFrom (const Deck& live, double startPos, int outLen, double outRate, int fxMode, juce::AudioBuffer<float>& out)
{
    out.setSize (2, juce::jmax (0, outLen));
    out.clear();
    auto smp = live.getSampleForGui();
    if (smp == nullptr || outLen <= 0) return;
    setSample (smp);
    prepare (outRate, 512);
    setLoopComps (live.loopComps);
    compForced = live.uiComp.load();
    gridAnchor.store (live.gridAnchor.load());
    for (int c = 0; c < Params::numCues; ++c) cues[c].store (live.cues[c].load());
    for (int st = 0; st < Params::maxSeqSteps; ++st)
    {
        seqSlice[st].store (live.seqSlice[st].load());
        for (int l = 0; l < Params::numLanes; ++l) seqLit[l][st].store (live.seqLit[l][st].load());
    }
    int k = 0;
    auto fix = [&] (std::atomic<float>*& ptr, float v) { ovr[k].store (v); ptr = &ovr[k]; ++k; };
    fix (pSync, 0.f); fix (pRate, 1.f); fix (pPitch, 0.f); fix (pKeylock, 0.f); fix (pRev, 0.f);
    fix (pStretch, 3.f);   // 1x
    fix (pLoop, 0.f); fix (pKitOn, 0.f); fix (pWrap, 1.f); fix (pSeqRec, 0.f); fix (pGain, 1.f); fix (pTrim, 0.f); fix (pPan, 0.f);
    fix (pPads, 0.f);
    if (fxMode >= 0)
    {
        fix (pRepeat, fxMode == 1 ? 1.f : 0.f); fix (pStutter, fxMode == 2 ? 1.f : 0.f); fix (pChop, fxMode == 3 ? 1.f : 0.f);
        fix (pGlitch, fxMode == 4 ? 1.f : 0.f); fix (pTd, fxMode == 5 ? 1.f : 0.f); fix (pSeq, 0.f);
    }
    const Grid g = gridFor (*smp);
    const double spb = juce::jmax (1.0, g.spbAt (startPos));
    BeatContext ctx;
    ctx.sampleRate = outRate;
    ctx.bpm = smp->sampleRate * 60.0 / spb;
    ctx.beatsPerSample = ctx.bpm / 60.0 / outRate;
    ctx.beatPos = g.beat (startPos);
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        main.pos = startPos;
        playing = true;
        seqAnchor = true; lastSeqStepAbs = LLONG_MIN;
    }
    juce::AudioBuffer<float> blk (2, 512);
    for (int done = 0; done < outLen; )
    {
        const int n = juce::jmin (512, outLen - done);
        render (blk, n, ctx);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, done, blk, c, 0, n);
        ctx.beatPos += n * ctx.beatsPerSample;
        done += n;
    }
}
