#include "Breakdown.h"
#include "Interp.h"
#include <juce_dsp/juce_dsp.h>

namespace bd
{
//==============================================================================
void Biquad::set (int type, double fs, double f0, double q, double dB)
{
    const double A = std::pow (10.0, dB / 40.0), w = juce::MathConstants<double>::twoPi * juce::jlimit (10.0, fs * 0.45, f0) / fs;
    const double cw = std::cos (w), sw = std::sin (w), alpha = sw / (2.0 * q);
    double B0 = 1, B1 = 0, B2 = 0, A0 = 1, A1 = 0, A2 = 0;
    if (type == 1)       { B0 = 1 + alpha * A; B1 = -2 * cw; B2 = 1 - alpha * A; A0 = 1 + alpha / A; A1 = -2 * cw; A2 = 1 - alpha / A; }
    else if (type == 0 || type == 2)
    {
        const double s = type == 0 ? -1.0 : 1.0, sq = 2.0 * std::sqrt (A) * alpha;
        B0 = A * ((A + 1) + s * (A - 1) * cw + sq);
        B1 = -2 * s * A * ((A - 1) + s * (A + 1) * cw);
        B2 = A * ((A + 1) + s * (A - 1) * cw - sq);
        A0 = (A + 1) - s * (A - 1) * cw + sq;
        A1 = 2 * s * ((A - 1) - s * (A + 1) * cw);
        A2 = (A + 1) - s * (A - 1) * cw - sq;
    }
    else if (type == 3)  { B0 = (1 - cw) / 2; B1 = 1 - cw; B2 = (1 - cw) / 2; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; }
    else if (type == 4)  { B0 = (1 + cw) / 2; B1 = -(1 + cw); B2 = (1 + cw) / 2; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; }
    b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
}

juce::String rowTitle (int row)
{
    auto t = juce::String (rowNames[juce::jlimit (0, numRows - 1, row)]).toLowerCase();
    juce::String o;
    bool up = true;
    for (auto ch : t) { o << juce::String::charToString (up ? juce::CharacterFunctions::toUpperCase (ch) : ch); up = ch == ' '; }
    return o;
}

juce::String takesToString (const Takes& t)
{
    if (! t.on()) return {};
    juce::StringArray st;
    for (auto x : t.starts) st.add (juce::String (x, 1));
    juce::String o = "T" + juce::String (t.len, 1) + "/" + juce::String (t.cells) + "/" + st.joinIntoString (",");
    for (auto& p : t.pick)
    {
        o << "/";
        for (int c = 0; c < t.cells; ++c) { const int x = c < (int) p.size() ? p[(size_t) c] : 0; o << (x < 0 ? juce::String ("-") : juce::String::charToString ((juce::juce_wchar) ('a' + x))); }
    }
    return o;
}

bool takesFromString (const juce::String& s, Takes& t)
{
    t = {};
    if (! s.startsWith ("T")) return false;
    auto f = juce::StringArray::fromTokens (s.substring (1), "/", {});
    if (f.size() < 3 + Takes::numLanes) return false;
    t.len = f[0].getDoubleValue();
    t.cells = juce::jlimit (1, 64, f[1].getIntValue());
    for (auto& x : juce::StringArray::fromTokens (f[2], ",", {})) t.starts.push_back (x.getDoubleValue());
    if (t.starts.size() > (size_t) Takes::maxTakes) t.starts.resize ((size_t) Takes::maxTakes);
    const int nt = (int) t.starts.size();
    for (int k = 0; k < Takes::numLanes; ++k)
    {
        t.pick[k].assign ((size_t) t.cells, 0);
        const auto& ln = f[3 + k];
        for (int c = 0; c < t.cells && c < ln.length(); ++c)
        {
            const auto ch = ln[c];
            t.pick[k][(size_t) c] = (int8_t) (ch == '-' ? -1 : juce::jlimit (0, juce::jmax (0, nt - 1), (int) (ch - 'a')));
        }
    }
    if (! t.on()) { t = {}; return false; }
    return true;
}

void KitData::buildMix (Hit& h) const
{
    h.mixBuf.reset();
    h.mixOff = 0.0;
    if (h.takes.on() && canMix())
    {
        auto& tk = h.takes;
        const int total = src->length();
        const double sr = src->sampleRate;
        h.start = juce::jlimit (0.0, (double) juce::jmax (0, total - 16), tk.starts[0]);
        h.len = juce::jmax (16.0, tk.len);
        const int L = (int) std::ceil (h.len), tail = (int) (2.0 * sr), N = L + tail;
        const double cellLen = h.len / juce::jmax (1, tk.cells);
        const int xf = juce::jmax (8, (int) (0.003 * sr));   // 3 ms crossfade where a lane changes take
        float g[numMixStems];
        if (h.mixed()) for (int k = 0; k < numMixStems; ++k) g[k] = h.stemMix[k];
        else for (auto& x : g) x = 1.f;   // (setSliceTakes always sets the levels; this is only a fallback)
        auto buf = std::make_shared<juce::AudioBuffer<float>> (2, N);
        buf->clear();
        const int nt = (int) tk.starts.size();
        for (int k = 0; k < numMixStems; ++k)
        {
            const float gk = juce::jlimit (0.f, 2.f, g[k]);
            if (gk < 0.0005f || (int) tk.pick[k].size() < tk.cells) continue;
            const auto& st = mixStem (k);
            const int sn = st.getNumSamples();
            if (sn == 0) continue;
            auto takeOf = [&] (int c) { const int x = tk.pick[k][(size_t) juce::jlimit (0, tk.cells - 1, c)]; return x >= 0 && x < nt ? x : -1; };
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* in = st.getReadPointer (juce::jmin (ch, st.getNumChannels() - 1));
                float* out = buf->getWritePointer (ch);
                auto at = [&] (int t, int i) { if (t < 0) return 0.f; const juce::int64 p = (juce::int64) tk.starts[(size_t) t] + i; return p >= 0 && p < sn ? in[p] : 0.f; };
                for (int i = 0; i < N; ++i)
                {
                    const int c = juce::jmin (tk.cells - 1, (int) (i / cellLen));
                    const int t = takeOf (c);
                    float v = at (t, i);
                    const int d = i - (int) (c * cellLen);
                    if (c > 0 && d < xf && i < L)
                        if (const int tp = takeOf (c - 1); tp != t)
                        {
                            const float w = (float) d / (float) xf;
                            v = at (tp, i) * (1.f - w) + v * w;
                        }
                    out[i] += v * gk;
                }
            }
        }
        // the tail (past the comp) fades out over its 2 s
        for (int ch = 0; ch < 2; ++ch) buf->applyGainRamp (ch, L, tail, 1.f, 0.f);
        h.mixBuf = std::move (buf);
        h.mixOff = h.start;
        return;
    }
    if (! h.mixed() || ! canMix()) return;
    const int total = src->length();
    const int a = juce::jlimit (0, total, (int) (h.start - 0.05 * src->sampleRate));
    const int b = juce::jlimit (a, total, (int) std::ceil (h.start + h.len + 20.0 * src->sampleRate));
    if (b - a < 16) return;
    auto buf = std::make_shared<juce::AudioBuffer<float>> (2, b - a);
    buf->clear();
    for (int k = 0; k < numMixStems; ++k)
    {
        const float g = juce::jlimit (0.f, 2.f, h.stemMix[k]);
        if (g < 0.0005f) continue;
        const auto& st = mixStem (k);
        if (st.getNumSamples() < b || st.getNumChannels() == 0) continue;
        for (int c = 0; c < 2; ++c) buf->addFrom (c, 0, st, juce::jmin (c, st.getNumChannels() - 1), a, b - a, g);
    }
    h.mixBuf = std::move (buf);
    h.mixOff = (double) a;
}

bool renderSlice (const KitData& kit, int row, int hit, bool bands, juce::AudioBuffer<float>& out, int range)
{
    if (row < 0 || row >= numRows || hit < 0 || hit >= (int) kit.rows[row].size() || kit.src == nullptr) return false;
    const auto& h = kit.rows[row][(size_t) hit];
    const bool mix = h.mixBuf != nullptr && h.mixBuf->getNumSamples() > 0;
    const auto& src = mix ? *h.mixBuf : kit.bufferFor (row);
    const int s0 = juce::jlimit (0, src.getNumSamples(), (int) (h.start - (mix ? h.mixOff : 0.0)));
    const int n = juce::jlimit (0, src.getNumSamples() - s0, (int) std::ceil (h.len));
    if (n < 16 || src.getNumChannels() == 0) return false;
    out.setSize (2, n);
    for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, src, juce::jmin (c, src.getNumChannels() - 1), s0, n);
    const double fs = kit.src->sampleRate;
    const auto own = h.ownBand();
    const auto b = own.hp > 0.f ? own : bandFor (row, range);
    if ((bands || own.hp > 0.f) && (b.hp > 0.f || b.lp > 0.f))
    {
        Biquad hp[2], lp[2];
        for (auto& f : hp) f.set (4, fs, juce::jmax (10.0, (double) b.hp), 0.707, 0.0);
        for (auto& f : lp) f.set (3, fs, juce::jmin (fs * 0.45, (double) (b.lp > 0.f ? b.lp : 20000.f)), 0.707, 0.0);
        // MID BASS / BASSLINE keep the pluck: ~30 ms after the start skips the low-pass (as the kit plays them)
        const bool keepAttack = row == midb || row == bass;
        const float tDec = (float) std::exp (-1.0 / (0.03 * fs));
        float env = 1.f;
        auto* L = out.getWritePointer (0); auto* R = out.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            if (b.hp > 0.f) for (auto& f : hp) { l = f.process (l, 0); r = f.process (r, 1); }
            const float dl = l, dr = r;
            if (b.lp > 0.f) for (auto& f : lp) { l = f.process (l, 0); r = f.process (r, 1); }
            if (keepAttack && env > 1.0e-4f) { l += (dl - l) * env; r += (dr - r) * env; env *= tDec; }
            L[i] = l; R[i] = r;
        }
    }
    const int fi = juce::jmin (n / 4, (int) (0.0005 * fs)), fo = juce::jmin (n / 2, (int) (0.005 * fs));
    for (int c = 0; c < 2; ++c)
    {
        if (fi > 0) out.applyGainRamp (c, 0, fi, 0.f, 1.f);
        if (fo > 0) out.applyGainRamp (c, n - fo, fo, 1.f, 0.f);
        out.setSample (c, n - 1, 0.f);   // (the ramp stops one step short of 0)
    }
    return true;
}

juce::String susText (float v)
{
    if (v < 0.02f) return "STAB";
    if (v < susNatural - 0.01f) return "TAIL " + juce::String ((int) std::round (100.f * (0.04f + 0.96f * std::pow (v / susNatural, 2.f)))) + "%";
    if (v <= susNatural + 0.01f) return "AS CUT";
    const double steps = std::pow (64.0, (v - susNatural) / (1.0 - susNatural));
    if (steps >= 15.5) { const double bars = steps / 16.0; return juce::String (bars, bars < 3.95 ? 1 : 0) + (bars < 1.05 ? " BAR" : " BARS"); }
    return juce::String (steps, 1) + "/16";
}

juce::String noteName (float hz)
{
    if (hz <= 0.f) return {};
    static const char* n[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int m = juce::roundToInt (69.0 + 12.0 * std::log2 (hz / 440.0));
    return juce::String (n[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1);
}

//==============================================================================
namespace
{
constexpr int hop = 256;

struct Bands { std::vector<float> lo, mid, hi, tot; };

// energy per hop in three bands: < 150 Hz, 150 Hz - 5 kHz, > 5 kHz
Bands bandFrames (const juce::AudioBuffer<float>& b, double sr)
{
    Bands f;
    const int len = b.getNumSamples(), nf = len / hop;
    f.lo.resize ((size_t) nf); f.mid.resize ((size_t) nf); f.hi.resize ((size_t) nf); f.tot.resize ((size_t) nf);
    Biquad lp, hp;
    lp.set (3, sr, 150.0, 0.707, 0.0);
    hp.set (4, sr, 5000.0, 0.707, 0.0);
    const float* l = b.getReadPointer (0);
    const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    for (int t = 0; t < nf; ++t)
    {
        float el = 0, em = 0, eh = 0, et = 0;
        for (int i = t * hop; i < (t + 1) * hop; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]);
            const float lo = lp.process (m, 0), hi = hp.process (m, 0), mi = m - lo - hi;
            el += lo * lo; em += mi * mi; eh += hi * hi; et += m * m;
        }
        f.lo[(size_t) t] = el; f.mid[(size_t) t] = em; f.hi[(size_t) t] = eh; f.tot[(size_t) t] = et;
    }
    return f;
}

// kick bands (energy per frame), after common kick-mixing practice: the low end / punch (40-200 Hz),
// the boxy "mud" band a clean kick dips in (200-500 Hz) and the beater click (1.2-6 kHz)
struct KickBands { std::vector<float> punch, mud, click; };
KickBands kickFrames (const juce::AudioBuffer<float>& b, double sr)
{
    KickBands f;
    const int len = b.getNumSamples(), nf = len / hop;
    f.punch.resize ((size_t) nf); f.mud.resize ((size_t) nf); f.click.resize ((size_t) nf);
    Biquad pH, pL, mH, mL, cH, cL;
    pH.set (4, sr, 40.0, 0.707, 0.0);   pL.set (3, sr, 200.0, 0.707, 0.0);
    mH.set (4, sr, 200.0, 0.707, 0.0);  mL.set (3, sr, 500.0, 0.707, 0.0);
    cH.set (4, sr, 1200.0, 0.707, 0.0); cL.set (3, sr, 6000.0, 0.707, 0.0);
    const float* l = b.getReadPointer (0);
    const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    for (int t = 0; t < nf; ++t)
    {
        float ep = 0, em = 0, ec = 0;
        for (int i = t * hop; i < (t + 1) * hop; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]);
            const float pv = pL.process (pH.process (m, 0), 0), mv = mL.process (mH.process (m, 0), 0), cv = cL.process (cH.process (m, 0), 0);
            ep += pv * pv; em += mv * mv; ec += cv * cv;
        }
        f.punch[(size_t) t] = ep; f.mud[(size_t) t] = em; f.click[(size_t) t] = ec;
    }
    return f;
}

// onset frames from an energy curve: a jump well above the recent average, at least minGap frames apart
std::vector<int> onsetFrames (const std::vector<float>& energy, int minGap, float relThresh)
{
    std::vector<float> env (energy.size());
    float mx = 0.f;
    for (size_t i = 0; i < energy.size(); ++i) { env[i] = std::sqrt (energy[i] / hop); mx = juce::jmax (mx, env[i]); }
    std::vector<int> out;
    if (mx <= 1.0e-5f) return out;
    const float thr = mx * relThresh;
    int last = -minGap;
    double run = 0.0;
    const int win = 10;
    for (int t = 1; t < (int) env.size(); ++t)
    {
        run += env[(size_t) t - 1];
        if (t > win) run -= env[(size_t) (t - 1 - win)];
        const float avg = (float) (run / juce::jmin (t, win));
        if (env[(size_t) t] > thr && env[(size_t) t] > avg * 1.8f + thr * 0.25f && env[(size_t) t] - env[(size_t) t - 1] > 0.15f * env[(size_t) t]
            && t - last >= minGap)
        {
            out.push_back (t);
            last = t;
        }
    }
    return out;
}

float sumRange (const std::vector<float>& v, int a, int b)
{
    float s = 0.f;
    for (int i = juce::jmax (0, a); i < juce::jmin ((int) v.size(), b); ++i) s += v[(size_t) i];
    return s;
}

// normalised autocorrelation pitch over a window starting at pos; 0 = no clear pitch
float detectPitch (const juce::AudioBuffer<float>& b, double pos, double sr, float lo, float hi)
{
    const int N = 4096;
    const int start = (int) pos + (int) (0.03 * sr);
    if (start < 0 || start + N + (int) (sr / lo) >= b.getNumSamples()) return 0.f;
    std::vector<float> x ((size_t) (N + (int) (sr / lo) + 2));
    const float* l = b.getReadPointer (0);
    const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    Biquad lp; lp.set (3, sr, hi * 2.0, 0.707, 0.0);
    for (size_t i = 0; i < x.size(); ++i) x[i] = lp.process (0.5f * (l[start + (int) i] + r[start + (int) i]), 0);
    const int minLag = (int) (sr / hi), maxLag = (int) (sr / lo);
    double e0 = 0; for (int i = 0; i < N; ++i) e0 += x[(size_t) i] * x[(size_t) i];
    if (e0 < 1.0e-6) return 0.f;
    float best = 0.f; int bestLag = 0;
    std::vector<float> c ((size_t) maxLag + 2);
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double s = 0, e1 = 0;
        for (int i = 0; i < N; ++i) { s += x[(size_t) i] * x[(size_t) (i + lag)]; e1 += x[(size_t) (i + lag)] * x[(size_t) (i + lag)]; }
        c[(size_t) lag] = (float) (s / std::sqrt (e0 * e1 + 1e-12));
    }
    // first strong peak (avoids octave errors from picking a later multiple)
    float mx = 0.f; for (int lag = minLag; lag <= maxLag; ++lag) mx = juce::jmax (mx, c[(size_t) lag]);
    if (mx < 0.5f) return 0.f;
    for (int lag = minLag + 1; lag < maxLag; ++lag)
        if (c[(size_t) lag] >= 0.9f * mx && c[(size_t) lag] >= c[(size_t) lag - 1] && c[(size_t) lag] >= c[(size_t) lag + 1]) { best = c[(size_t) lag]; bestLag = lag; break; }
    if (bestLag == 0) return 0.f;
    const float y0 = c[(size_t) bestLag - 1], y1 = c[(size_t) bestLag], y2 = c[(size_t) bestLag + 1];
    const float d = (y0 - 2 * y1 + y2) != 0.f ? 0.5f * (y0 - y2) / (y0 - 2 * y1 + y2) : 0.f;
    juce::ignoreUnused (best);
    return (float) (sr / (bestLag + d));
}

struct Cand { double start; float level; int row; float hz; int print = -1; };

// keep the best maxHits, best first (slice 1 = the one that stands out most). Tonal rows: one per pitch first
std::vector<int> pickHits (const std::vector<Cand>& c, bool byPitch)
{
    std::vector<int> idx ((size_t) c.size());
    for (size_t i = 0; i < c.size(); ++i) idx[i] = (int) i;
    std::stable_sort (idx.begin(), idx.end(), [&] (int a, int b) { return c[(size_t) a].level > c[(size_t) b].level; });
    std::vector<int> out;
    auto taken = [&] (int i) { return std::find (out.begin(), out.end(), i) != out.end(); };
    if (byPitch)
    {
        juce::StringArray seen;
        for (int i : idx)
        {
            const auto nm = noteName (c[(size_t) i].hz);
            if (nm.isEmpty() || seen.contains (nm)) continue;
            seen.add (nm); out.push_back (i);
            if ((int) out.size() >= maxHits) break;
        }
    }
    for (int i : idx)
    {
        if ((int) out.size() >= maxHits) break;
        if (! taken (i)) out.push_back (i);
    }
    return out;
}

// energy per sample of a window of b (from pos, secs long) through a 24 dB/oct band (hp / lp in Hz, 0 = open)
float bandE (const juce::AudioBuffer<float>& b, double pos, double secs, float hp, float lp, double sr)
{
    const int len = b.getNumSamples();
    const int p0 = juce::jlimit (0, len, (int) pos), p1 = juce::jlimit (0, len, (int) (pos + secs * sr));
    const int w0 = juce::jmax (0, p0 - (int) (0.01 * sr));
    if (p1 <= p0) return 0.f;
    Biquad h[2], l[2];
    for (auto& f : h) f.set (4, sr, juce::jmax (10.0, (double) hp), 0.707, 0.0);
    for (auto& f : l) f.set (3, sr, juce::jmin (sr * 0.45, (double) (lp > 0.f ? lp : 20000.f)), 0.707, 0.0);
    const float* dl = b.getReadPointer (0);
    const float* dr = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    double e = 0.0;
    for (int i = w0; i < p1; ++i)
    {
        float x = 0.5f * (dl[i] + dr[i]);
        if (hp > 0.f) for (auto& f : h) x = f.process (x, 0);
        if (lp > 0.f) for (auto& f : l) x = f.process (x, 0);
        if (i >= p0) e += (double) x * x;
    }
    return (float) (e / (double) (p1 - p0));
}

// a clap is a few quick bursts (hands not quite together): count the peaks of the 1.2-5 kHz envelope in ~40 ms
int clapBursts (const juce::AudioBuffer<float>& b, double pos, double sr)
{
    const int len = b.getNumSamples(), blk = juce::jmax (8, (int) (0.001 * sr));
    const int p0 = juce::jlimit (0, len, (int) pos - (int) (0.005 * sr)), p1 = juce::jlimit (0, len, (int) pos + (int) (0.045 * sr));
    Biquad h, l; h.set (4, sr, 1200.0, 0.707, 0.0); l.set (3, sr, 5000.0, 0.707, 0.0);
    const float* dl = b.getReadPointer (0);
    const float* dr = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    std::vector<float> env;
    float acc = 0.f; int k = 0;
    for (int i = p0; i < p1; ++i)
    {
        const float x = l.process (h.process (0.5f * (dl[i] + dr[i]), 0), 0);
        acc += x * x;
        if (++k == blk) { env.push_back (std::sqrt (acc / (float) blk)); acc = 0.f; k = 0; }
    }
    float mx = 0.f; for (float v : env) mx = juce::jmax (mx, v);
    if (mx <= 1.0e-6f) return 0;
    int peaks = 0; float lastPk = 0.f, minSince = 1e9f; int lastAt = -100;
    for (int i = 1; i + 1 < (int) env.size(); ++i)
    {
        minSince = juce::jmin (minSince, env[(size_t) i]);
        if (env[(size_t) i] >= env[(size_t) i - 1] && env[(size_t) i] > env[(size_t) i + 1] && env[(size_t) i] > 0.45f * mx && i - lastAt >= 4)
        {
            if (peaks == 0 || minSince < 0.5f * juce::jmin (lastPk, env[(size_t) i])) { ++peaks; lastPk = env[(size_t) i]; lastAt = i; minSince = 1e9f; }
        }
    }
    return peaks;
}

// ---- how a drum hit sounds, for telling sounds apart: 24 mel bands in 3 time windows (attack, body, tail), in dB under
// the hit's loudest band (so level does not matter). Two hits of one sample are ~2-4 dB apart, different sounds 8+
struct Print
{
    static constexpr int bands = 24, wins = 3, above200 = 4;   // bands 0-3 are under ~200 Hz
    float v[wins][bands] {};
    int valid = 0;                                              // windows before the next hit starts
};
class Printer
{
public:
    explicit Printer (double rate) : sr (rate)
    {
        auto mel = [] (double f) { return 2595.0 * std::log10 (1.0 + f / 700.0); };
        auto hz = [] (double m) { return 700.0 * (std::pow (10.0, m / 2595.0) - 1.0); };
        // the first 4 bands cover 40-200 Hz evenly, the rest 200 Hz - 16 kHz in mel steps
        edge[0] = 40.0; edge[1] = 75.0; edge[2] = 110.0; edge[3] = 150.0;
        const double top = juce::jmin (16000.0, sr * 0.45);
        for (int k = 0; k <= Print::bands - Print::above200; ++k)
            edge[Print::above200 + k] = hz (mel (200.0) + (mel (top) - mel (200.0)) * k / (Print::bands - Print::above200));
        for (int i = 0; i < N; ++i) win[i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
    }
    Print make (const juce::AudioBuffer<float>& b, double pos, double next)
    {
        Print p;
        static constexpr double from[] { 0.0, 0.02, 0.06, 0.14 };
        const float* l = b.getReadPointer (0);
        const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
        const int len = b.getNumSamples();
        for (int w = 0; w < Print::wins; ++w)
        {
            if (w > 0 && pos + (from[w] + 0.6 * (from[w + 1] - from[w])) * sr > next) break;
            double e[Print::bands] {}; int n = 0;
            for (int st = (int) (pos + from[w] * sr); st < (int) (pos + from[w + 1] * sr); st += N / 2)
            {
                if (w > 0 && n > 0 && st + N / 2 > next) break;
                std::fill (buf.begin(), buf.end(), 0.f);
                for (int i = 0; i < N; ++i) if (st + i >= 0 && st + i < len) buf[(size_t) i] = 0.5f * (l[st + i] + r[st + i]) * win[i];
                fft.performFrequencyOnlyForwardTransform (buf.data(), true);
                int k = 0;
                for (int i = 1; i < N / 2; ++i)
                {
                    const double f = i * sr / N;
                    if (f < edge[0]) continue;
                    while (k < Print::bands && f >= edge[k + 1]) ++k;
                    if (k >= Print::bands) break;
                    e[k] += (double) buf[(size_t) i] * buf[(size_t) i];
                }
                ++n;
            }
            for (int k = 0; k < Print::bands; ++k) p.v[w][k] = (float) (e[k] / juce::jmax (1, n));
            p.valid = w + 1;
        }
        return p;
    }
    // dB RMS between two prints over the bands from firstBand, each one against its own loudest band there
    static float dist (const Print& a, const Print& b, int firstBand)
    {
        const int nw = juce::jmin (a.valid, b.valid);
        float ma = 1.0e-12f, mb = 1.0e-12f;
        for (int w = 0; w < nw; ++w) for (int k = firstBand; k < Print::bands; ++k) { ma = juce::jmax (ma, a.v[w][k]); mb = juce::jmax (mb, b.v[w][k]); }
        float d2 = 0.f;
        for (int w = 0; w < nw; ++w)
            for (int k = firstBand; k < Print::bands; ++k)
            {
                const float d = 10.f * (std::log10 (a.v[w][k] / ma + 1.0e-4f) - std::log10 (b.v[w][k] / mb + 1.0e-4f));
                d2 += d * d;
            }
        return nw > 0 ? std::sqrt (d2 / (float) (nw * (Print::bands - firstBand))) : 99.f;
    }
private:
    static constexpr int N = 1024;
    double sr;
    double edge[Print::bands + 1] {};
    float win[N] {};
    juce::dsp::FFT fft { 10 };
    std::vector<float> buf = std::vector<float> (2 * N);
};

// the real start of a note found at pos: back over the attack (1 ms steps, up to maxSecs) to where it begins to rise,
// so the pluck is in the slice
double attackStart (const juce::AudioBuffer<float>& b, double pos, double sr, double maxSecs)
{
    const int blk = juce::jmax (8, (int) (0.001 * sr)), steps = (int) (maxSecs * 1000.0);
    const float* l = b.getReadPointer (0);
    const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    // (first difference: follows the pluck, not the swing of a low note still ringing)
    auto env = [&] (int at)
    {
        float e = 0.f;
        for (int i = juce::jmax (1, at - blk); i < juce::jmin (b.getNumSamples(), at + 2 * blk); ++i) { const float d = l[i] + r[i] - l[i - 1] - r[i - 1]; e += d * d; }
        return std::sqrt (e);
    };
    float pk = 0.f;
    for (int k = 0; k < 12; ++k) pk = juce::jmax (pk, env ((int) pos + k * blk));
    int at = (int) pos, best = at;
    float lo = env (at);
    for (int k = 1; k <= steps && at - blk > 0; ++k)
    {
        at -= blk;
        const float e = env (at);
        if (e < lo * 0.97f) { lo = e; best = at; }
        else if (e > lo * 1.6f) break;          // the sound before this one
        if (lo < 0.05f * pk) break;             // silence: far enough
    }
    return juce::jmax (0.0, (double) best - 0.001 * sr);
}

// ---- the lead line of a stem: per frame (~12 ms) the strongest pitch by its harmonics, how tonal the sound is, its level
struct Lead { std::vector<int> note; std::vector<float> tonal, level; double hopSecs = 0.0; };
Lead leadLine (const juce::AudioBuffer<float>& b, double sr)
{
    constexpr int order = 12, N = 1 << order, H = 512;
    constexpr int lowNote = 53, highNote = 96, nn = highNote - lowNote + 1;   // F3 (175 Hz) .. C7
    Lead o;
    o.hopSecs = H / sr;
    const int nf = juce::jmax (0, (b.getNumSamples() - N) / H);
    o.note.assign ((size_t) nf, 0); o.tonal.assign ((size_t) nf, 0.f); o.level.assign ((size_t) nf, 0.f);
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) (2 * N)), win ((size_t) N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
    const float* l = b.getReadPointer (0);
    const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    const int k0 = (int) (160.0 * N / sr), k1 = juce::jmin (N / 2 - 4, (int) (5000.0 * N / sr));
    std::vector<float> prev ((size_t) nn, 0.f), cur ((size_t) nn);
    std::vector<int> back ((size_t) (nf * nn), 0);
    for (int t = 0; t < nf; ++t)
    {
        std::fill (buf.begin(), buf.end(), 0.f);
        double e = 0.0;
        for (int i = 0; i < N; ++i) { const float m = 0.5f * (l[t * H + i] + r[t * H + i]); buf[(size_t) i] = m * win[(size_t) i]; e += (double) buf[(size_t) i] * buf[(size_t) i]; }
        o.level[(size_t) t] = (float) std::sqrt (e / N);
        float sal[nn] {}; float salMax = 0.f;
        if (o.level[(size_t) t] > 1.0e-5f)
        {
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            // tonal: the share of the energy in clear narrow peaks (a note or a chord), not spread out (noise, a drum)
            double all = 1.0e-12, pk = 0.0;
            for (int k = k0; k < k1; ++k)
            {
                const double p = (double) buf[(size_t) k] * buf[(size_t) k];
                all += p;
                const float m = buf[(size_t) k];
                if (m > buf[(size_t) k - 1] && m >= buf[(size_t) k + 1] && m > 4.f * juce::jmin (buf[(size_t) k - 3], buf[(size_t) k + 3]) && m > 2.5f * juce::jmax (buf[(size_t) k - 4], buf[(size_t) k + 4]))
                    for (int q = -2; q <= 2; ++q) pk += (double) buf[(size_t) (k + q)] * buf[(size_t) (k + q)];
            }
            o.tonal[(size_t) t] = (float) juce::jmin (1.0, pk / all);
            for (int n = 0; n < nn; ++n)
            {
                const double f0 = 440.0 * std::pow (2.0, (lowNote + n - 69) / 12.0);
                float g = 1.f;
                for (int h = 1; h <= 5; ++h, g *= 0.7f)
                {
                    const double c = f0 * h * N / sr, w = juce::jmax (1.0, c * 0.025);
                    if (c + w >= k1) break;
                    float m = 0.f;
                    for (int k = (int) std::ceil (c - w); k <= (int) std::floor (c + w); ++k) m = juce::jmax (m, buf[(size_t) k]);
                    sal[n] += g * std::sqrt (m) * (h == 1 ? 1.5f : 1.f);   // (the note itself must be there: no low ghosts)
                }
                salMax = juce::jmax (salMax, sal[n]);
            }
        }
        // the line moves only when a new pitch is clearly stronger for a while (a path over time, not frame by frame)
        int top = 0;
        for (int n = 1; n < nn; ++n) if (prev[(size_t) n] > prev[(size_t) top]) top = n;
        for (int n = 0; n < nn; ++n)
        {
            const float stay = prev[(size_t) n], move = prev[(size_t) top] - 2.f;
            back[(size_t) (t * nn + n)] = stay >= move ? n : top;
            cur[(size_t) n] = juce::jmax (stay, move) + (salMax > 0.f ? sal[n] / salMax : 0.f);
        }
        const float base = *std::max_element (cur.begin(), cur.end());
        for (int n = 0; n < nn; ++n) prev[(size_t) n] = cur[(size_t) n] - base;
    }
    int n = nf > 0 ? (int) (std::max_element (prev.begin(), prev.end()) - prev.begin()) : 0;
    for (int t = nf - 1; t >= 0; --t) { o.note[(size_t) t] = lowNote + n; n = back[(size_t) (t * nn + n)]; }
    return o;
}
} // namespace

std::shared_ptr<KitData> analyse (std::shared_ptr<SampleData> s, Deck::Grid grid, int source, int kitStems, bool mixOnly, int version)
{
    auto kit = std::make_shared<KitData>();
    kit->src = s;
    if (s == nullptr || s->length() < 4096) return kit;
    const double sr = s->sampleRate;
    kit->fromStems = s->hasStems && s->stemProgress.load() >= 0.999f && source != 4 && ! mixOnly;
    // a chosen stem: every rank is cut from it (reslice your own sample by stem)
    const int forced = kit->fromStems && source >= 0 && source < Params::numStems ? source : -2;
    const int drumStem = forced > -2 ? forced : (kit->fromStems ? 1 : -1);
    const int bassStem = forced > -2 ? forced : (kit->fromStems ? 2 : -1), musStem = forced > -2 ? forced : (kit->fromStems ? 3 : -1),
              voxStem = forced > -2 ? forced : (kit->fromStems ? 0 : -1);
    int stemFor[numRows];
    for (int r = 0; r < numRows; ++r)
        stemFor[r] = isDrumRow (r) || r == fill || r == brk ? drumStem
                   : (r == sub || r == midb || r == bass) ? bassStem
                   : (r == vox || r == adlib) ? voxStem : musStem;
    // the splitter's own full-range bass, and the music without it. (The Bass stem stops at 230 Hz: a mid bass cut from it
    // has no growl and no pluck; the Music stem has the bass's upper half in it, which is not melody)
    int lineStem = bassStem, melStem = musStem;
    if (kit->fromStems && forced == -2 && s->hasKitStems() && kitStems != 0)
    {
        kit->usedKitStems = true;
        melStem = kitOtherSrc;
        double eOwn = 0.0, eLow = 0.0;
        for (int c = 0; c < 2; ++c)
        {
            const float* a = s->kitBass.getReadPointer (c); const float* b = s->stems[2].getReadPointer (c);
            for (int i = 0; i < s->length(); i += 3) { eOwn += (double) a[i] * a[i]; eLow += (double) b[i] * b[i]; }
        }
        lineStem = kitBassSrc;
        if (eOwn < 0.2 * eLow)
        {
            // the splitter heard this track's bass as "other" (often a synth bass): bass and other together are the bass part
            kit->ownBass.makeCopyOf (s->kitBass);
            for (int c = 0; c < 2; ++c) kit->ownBass.addFrom (c, 0, s->kitOther, c, 0, s->length());
            lineStem = kitOwnBassSrc;
        }
        stemFor[midb] = stemFor[bass] = lineStem;
        stemFor[notes] = stemFor[uniq] = melStem;
    }
    for (int r = 0; r < numRows; ++r) kit->stemOf[r] = stemFor[r];
    auto buf = [&] (int stem) -> const juce::AudioBuffer<float>& { return kit->bufferOf (stem); };
    const double framesPerSec = sr / hop;
    constexpr float sameHat = 3.5f;   // hats are all close: small differences (open, closed, tight) count
    constexpr float sameSound = 5.f, otherSound = 8.f;   // dB between two prints: under = the same sound / over = another kind of sound
    auto toPos = [&] (int frame) { return juce::jmax (0.0, frame * (double) hop - 0.001 * sr); };

    // ---- drums: onsets, sorted into kick / snare / hat / cymbal / perc by where the energy sits and how it rings ----
    const auto drums = bandFrames (buf (drumStem), sr);
    const auto kb = kickFrames (buf (drumStem), sr);
    std::vector<int> dOn = onsetFrames (drums.tot, (int) (0.045 * framesPerSec), 0.05f);
    {
        // kicks can hide under the rest in the total energy: onsets of the low band are added too
        const auto kOn = onsetFrames (kb.punch, (int) (0.09 * framesPerSec), 0.08f);
        const int near = (int) (0.03 * framesPerSec) + 1;
        for (int t : kOn)
        {
            auto it = std::lower_bound (dOn.begin(), dOn.end(), t - near);
            if (it == dOn.end() || *it > t + near) dOn.insert (it, t);
        }
    }
    std::vector<Cand> cand[numRows];
    std::vector<double> drumOnsetPos;
    const auto& dbuf = buf (drumStem);
    auto maxLenOf = [] (int r) { return r == kick ? 0.45 : r == hat ? 0.18 : r == cym ? 1.2 : r == perc ? 0.35 : 0.4; };
    // how much a hit stands out in its row's band: band energy of the hit, times its share of the band
    // (with stems: of the same band in the full mix, so a sound buried in the mix ranks lower)
    auto presence = [&] (int row, double pos, double secs) -> float
    {
        const auto bdr = rowBand[row];
        const int st = stemFor[row];
        const float e = bandE (buf (st), pos, secs, bdr.hp, bdr.lp, sr);
        const float ref = kit->fromStems ? bandE (s->buffer, pos, secs, bdr.hp, bdr.lp, sr) : bandE (buf (st), pos, secs, 0.f, 0.f, sr);
        const float share = juce::jlimit (0.f, 1.5f, e / (ref + 1.0e-12f));
        return std::sqrt (e) * (0.3f + share);
    };
    struct DrumF { double pos; float lvl, low, body, crack, air, kickness, clapness; int row; int bursts; };
    std::vector<DrumF> feat;
    for (size_t k = 0; k < dOn.size(); ++k)
    {
        const int t = dOn[k];
        const double pos = toPos (t);
        const int a = (int) (0.035 * framesPerSec), b2 = (int) (0.15 * framesPerSec);
        const float tail = sumRange (drums.tot, t + a, t + b2), head = sumRange (drums.tot, t, t + a) + 1.0e-9f;
        const float decay = tail / head;
        // where the hit's energy sits: low (<150), body (150-400), mid (400-1.2k), crack (1.2-5k), air (>5k)
        const float eL = bandE (dbuf, pos, 0.035, 0.f, 150.f, sr), eB = bandE (dbuf, pos, 0.035, 150.f, 400.f, sr);
        const float eM = bandE (dbuf, pos, 0.035, 400.f, 1200.f, sr), eC = bandE (dbuf, pos, 0.035, 1200.f, 5000.f, sr);
        const float eA = bandE (dbuf, pos, 0.035, 5000.f, 0.f, sr);
        const float sum = eL + eB + eM + eC + eA + 1.0e-12f;
        const float low = eL / sum, body = eB / sum, mid = eM / sum, crack = eC / sum, air = eA / sum;
        // kick: the low end jumps (a hit, not a held bass note), carries the hit, beats the mud band (a kick dips
        // at 200-500 Hz) and dies away fast; a beater click (1.2-6 kHz) adds to the score
        const int pre = (int) (0.05 * framesPerSec) + 1, w = juce::jmax (1, a);
        const float P = sumRange (kb.punch, t, t + w), Mud = sumRange (kb.mud, t, t + w), C = sumRange (kb.click, t, t + w);
        const float Pbefore = sumRange (kb.punch, juce::jmax (0, t - pre), t) * (float) w / (float) juce::jmax (1, juce::jmin (pre, t));
        const float Plate = sumRange (kb.punch, t + w + (int) (0.1 * framesPerSec), t + 2 * w + (int) (0.1 * framesPerSec));
        const float rise = P / (Pbefore + 1.0e-9f), lowDies = Plate / (P + 1.0e-9f), pf = P / (head + 1.0e-9f);
        const float clickF = C / (head + 1.0e-9f);
        const float kickness = pf * juce::jlimit (0.f, 2.f, P / (2.f * Mud + 1.0e-9f)) * juce::jlimit (0.f, 1.f, (rise - 1.f) / 3.f)
                               * juce::jlimit (0.f, 1.f, 1.2f - lowDies) * (1.f + juce::jmin (1.f, clickF * 4.f));
        const int bursts = (crack + mid > 0.3f) ? clapBursts (dbuf, pos, sr) : 0;
        const float clapness = (crack + 0.5f * mid) * (1.f - juce::jmin (1.f, 3.f * body)) * (1.f - low) * (bursts >= 2 ? 1.6f : 1.f);
        int row = perc;
        if ((low > 0.5f && rise > 1.5f && lowDies < 0.9f) || (pf > 0.3f && P > 1.5f * Mud && rise > 2.f && lowDies < 0.7f)) row = kick;
        else if (air > 0.5f) row = decay > 0.9f ? cym : hat;
        else if (crack + air + mid > 0.4f && low < 0.25f && crack + air > 0.2f) row = snare;   // crack hits: snare or clap (below)
        const float lvl = std::sqrt (sumRange (drums.tot, t, t + 2) / (2 * hop));
        DrumF f { pos, lvl, low, body, crack, air, kickness, clapness, row, bursts };
        feat.push_back (f);
        drumOnsetPos.push_back (pos);
    }
    // ---- sounds, not hits: hits that sound alike make one group, and a whole group goes in ONE rank. So the same snare can
    // never be in SNARE, CLAP and PERC at once
    Printer printer (sr);
    std::vector<Print> prints;
    for (size_t i = 0; i < feat.size(); ++i)
        prints.push_back (printer.make (dbuf, feat[i].pos, i + 1 < feat.size() ? feat[i + 1].pos : (double) s->length()));
    struct Group { int lead; std::vector<int> members; int row = perc; float weight = 0.f, body = 0.f, low = 0.f, clappy = 0.f, crack = 0.f, air = 0.f, back = 0.f; };
    std::vector<Group> groups;
    {
        std::vector<int> order (feat.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
        std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return feat[(size_t) a].lvl > feat[(size_t) b].lvl; });
        for (int i : order)
        {
            const bool isKick = feat[(size_t) i].row == kick;
            const int fb = isKick ? 0 : Print::above200;
            int best = -1; float bd2 = sameSound;
            for (size_t g = 0; g < groups.size(); ++g)
            {
                if ((feat[(size_t) groups[g].lead].row == kick) != isKick) continue;
                const float d = Printer::dist (prints[(size_t) i], prints[(size_t) groups[g].lead], fb);
                if (d < bd2) { bd2 = d; best = (int) g; }
            }
            if (best < 0) { best = (int) groups.size(); groups.push_back ({ i, {} }); }
            groups[(size_t) best].members.push_back (i);
        }
        for (auto& g : groups)
        {
            int votes[numRows] {}; const float n = (float) g.members.size();
            for (int i : g.members)
            {
                const auto& f = feat[(size_t) i];
                ++votes[f.row];
                g.body += f.body / n; g.low += f.low / n; g.crack += f.crack / n; g.air += f.air / n;
                g.clappy += (f.bursts >= 2 ? 1.f : 0.f) / n;
                // the backbeat (beats 2 and 4; beat 3 in half time) is where a snare or a clap lives
                const double b = grid.beat (f.pos), in4 = b - 4.0 * std::floor (b / 4.0), near = std::round (in4);
                const int beat = std::abs (in4 - near) < 0.12 ? (int) near % 4 : -1;
                g.back += (beat == 1 || beat == 2 || beat == 3 ? 1.f : 0.f) / n;
                g.weight += f.lvl * (beat == 1 || beat == 3 ? 3.f : beat == 2 ? 2.f : 1.f);
            }
            g.row = (int) (std::max_element (votes, votes + numRows) - votes);
            // a hat the splitter made dull: still all top and no body, and not on the backbeat
            if ((g.row == snare || g.row == perc) && g.body < 0.03f && g.low < 0.05f && g.crack + g.air > 0.85f && g.air > 0.15f && g.back < 0.5f) g.row = hat;
        }
    }
    auto apart = [&] (const Group& a, const Group& b) { return Printer::dist (prints[(size_t) a.lead], prints[(size_t) b.lead], Print::above200); };
    {
        // SNARE and CLAP each get an anchor: the track's main sound of that kind. Every other crack sound joins the anchor it
        // is close to; one that is like neither is PERC
        auto clapLike = [] (const Group& g) { return (g.crack + 0.3f * g.air) * (1.f - juce::jmin (1.f, 4.f * g.body)) * (1.f - g.low) * (0.4f + g.clappy); };
        int aS = -1, aC = -1;
        auto crackGroup = [] (const Group& g) { return g.row == snare || g.row == perc; };
        float best = 0.f;
        for (size_t i = 0; i < groups.size(); ++i)
            if (const auto& g = groups[i]; crackGroup (g))   // loud, often, on the backbeat, with some crack
                if (const float sc = g.weight * (g.row == snare ? 1.f : 0.5f) * juce::jmin (1.f, 3.f * (g.crack + g.air)) * (0.3f + g.back); sc > best) { best = sc; aS = (int) i; }
        if (aS >= 0 && groups[(size_t) aS].body < 0.06f && groups[(size_t) aS].clappy > 0.6f)
        {
            // the backbeat itself is a clap: it goes in CLAP, SNARE gets the main other crack sound (with the most body)
            aC = aS; aS = -1; best = 0.f;
            for (size_t i = 0; i < groups.size(); ++i)
                if (const auto& g = groups[i]; (int) i != aC && crackGroup (g) && apart (g, groups[(size_t) aC]) > otherSound)
                    if (const float sc = g.weight * (0.05f + g.body) * (g.crack + g.air); sc > best) { best = sc; aS = (int) i; }
        }
        else if (aS >= 0)
        {
            best = 0.f;
            for (size_t i = 0; i < groups.size(); ++i)
                if (const auto& g = groups[i]; (int) i != aS && crackGroup (g) && apart (g, groups[(size_t) aS]) > otherSound)
                    if (const float sc = std::sqrt (g.weight) * clapLike (g); sc > best) { best = sc; aC = (int) i; }
        }
        for (size_t i = 0; i < groups.size(); ++i)
        {
            auto& g = groups[i];
            if (! crackGroup (g)) continue;
            const float dS = aS >= 0 ? apart (g, groups[(size_t) aS]) : 99.f, dC = aC >= 0 ? apart (g, groups[(size_t) aC]) : 99.f;
            g.row = (int) i == aS ? (int) snare : (int) i == aC ? (int) clap : juce::jmin (dS, dC) > otherSound ? (int) perc : dS <= dC ? (int) snare : (int) clap;
        }
    }
    // an empty KICK or HAT rank takes the sound most like one (a whole group)
    for (int want : { (int) kick, (int) hat })
    {
        bool any = false;
        for (auto& g : groups) any |= g.row == want;
        if (any || feat.size() < 4) continue;
        int bi = -1; float best = 0.02f;
        for (size_t i = 0; i < groups.size(); ++i)
        {
            const auto& g = groups[i];
            if (g.row != perc && g.row != cym) continue;
            float sc = 0.f;
            for (int m : g.members) sc += (want == kick ? feat[(size_t) m].kickness + 0.1f * feat[(size_t) m].low : feat[(size_t) m].air) / (float) g.members.size();
            if (sc > best) { best = sc; bi = (int) i; }
        }
        if (bi >= 0) groups[(size_t) bi].row = want;
    }
    for (auto& g : groups)
        for (int i : g.members) { auto& f = feat[(size_t) i]; f.row = g.row; cand[g.row].push_back ({ f.pos, presence (g.row, f.pos, 0.06), g.row, 0.f, i }); }
    auto nextDrumAfter = [&] (double p)
    {
        auto it = std::upper_bound (drumOnsetPos.begin(), drumOnsetPos.end(), p + 1.0);
        return it == drumOnsetPos.end() ? (double) s->length() : *it;
    };
    // the slices: best first, and only sounds that differ from the ones picked before. A rank with few different sounds is
    // short; it is not filled up with copies. Snares, claps and percs must also differ from each other
    std::vector<int> printOf[numRows];
    for (int r : { (int) kick, (int) snare, (int) clap, (int) hat, (int) cym, (int) perc })
    {
        auto& c = cand[r];
        std::vector<int> order (c.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
        std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return c[(size_t) a].level > c[(size_t) b].level; });
        const int fb = r == kick ? 0 : Print::above200;
        for (int i : order)
        {
            if ((int) kit->rows[r].size() >= maxHits) break;
            const auto& x = c[(size_t) i];
            const auto& pr = prints[(size_t) x.print];
            if (! kit->rows[r].empty() && (x.level < 0.12f * kit->rows[r].front().level || pr.valid < 2)) continue;   // too quiet, or cut off at once
            bool ok = true;
            for (int j : printOf[r]) ok = ok && Printer::dist (pr, prints[(size_t) j], fb) > (r == hat || r == cym ? sameHat : sameSound);
            for (int o : { (int) snare, (int) clap, (int) perc, (int) hat, (int) cym })
                if (o != r && r != kick) for (int j : printOf[o]) ok = ok && Printer::dist (pr, prints[(size_t) j], Print::above200) > (r == hat || r == cym ? sameSound : otherSound - 1.f);
            if (! ok) continue;
            Hit h;
            h.start = x.start;
            h.len = juce::jmax (0.03 * sr, juce::jmin (maxLenOf (r) * sr, nextDrumAfter (x.start) - x.start));
            h.level = x.level;
            h.name = juce::String (r == cym ? "CYM" : rowNames[r]) + " " + juce::String ((int) kit->rows[r].size() + 1);
            kit->rows[r].push_back (h);
            printOf[r].push_back (x.print);
        }
    }
    // hit positions already used by a row (a sound goes in one row only)
    auto usedNear = [&] (std::initializer_list<int> rowsToCheck, double p, double secs)
    {
        for (int r : rowsToCheck)
            for (auto& h : kit->rows[r]) if (std::abs (h.start - p) < secs * sr) return true;
        return false;
    };
    auto drumNear = [&] (double p, double secs)
    {
        auto it = std::lower_bound (drumOnsetPos.begin(), drumOnsetPos.end(), p - secs * sr);
        return it != drumOnsetPos.end() && *it < p + secs * sr;
    };

    // ---- fills / rolls and breaks: from how busy the drums are per beat ----
    const double firstBeat = std::ceil (grid.beat (0.0)), lastBeat = std::floor (grid.beat ((double) s->length()));
    auto onsetsIn = [&] (double b0, double b1)
    {
        const double p0 = grid.pos (b0), p1 = grid.pos (b1);
        return (int) (std::lower_bound (drumOnsetPos.begin(), drumOnsetPos.end(), p1) - std::lower_bound (drumOnsetPos.begin(), drumOnsetPos.end(), p0));
    };
    {
        std::vector<Cand> fills, breaks;
        for (double bar = std::ceil (firstBeat / 4.0) * 4.0; bar + 4.0 <= lastBeat; bar += 4.0)
        {
            const int barIdx = (int) std::floor (bar / 4.0);
            const int lastBeatHits = onsetsIn (bar + 3.0, bar + 4.0), last2 = onsetsIn (bar + 2.0, bar + 4.0);
            if (last2 >= 8) fills.push_back ({ grid.pos (bar + 2.0), (float) last2 + 100.f, fill, 2.f });       // roll: two busy beats
            else if (lastBeatHits >= 4 || ((barIdx % 4) == 3 && lastBeatHits >= 3))
                fills.push_back ({ grid.pos (bar + 3.0), (float) lastBeatHits + ((barIdx % 4) == 3 ? 10.f : 0.f), fill, 1.f });
            const int all = onsetsIn (bar, bar + 4.0);
            if (all >= 6) breaks.push_back ({ grid.pos (bar), (float) all, brk, 4.f });
        }
        for (int i : pickHits (fills, false))
        {
            const auto& c = fills[(size_t) i];
            Hit h; h.start = c.start; h.len = grid.pos (grid.beat (c.start) + c.hz) - c.start; h.level = c.level;
            h.name = (c.hz > 1.5f ? "ROLL " : "FILL ") + juce::String ((int) (grid.beat (c.start) / 4.0) + 1);
            kit->rows[fill].push_back (h);
        }
        for (int i : pickHits (breaks, false))
        {
            const auto& c = breaks[(size_t) i];
            Hit h; h.start = c.start; h.len = grid.pos (grid.beat (c.start) + 4.0) - c.start; h.level = c.level;
            h.name = "BAR " + juce::String ((int) (grid.beat (c.start) / 4.0) + 1);
            kit->rows[brk].push_back (h);
        }
    }

    // ---- tonal rows: sub bass (<80 Hz), mid bass (80-300 Hz), the bassline (the rest of the bass part), melody ----
    auto addHits = [&] (int row, std::vector<Cand>& c, bool byPitch, float maxSec, float minSec, const juce::String& prefix)
    {
        std::vector<double> starts;
        for (auto& x : c) starts.push_back (x.start);
        for (int i : pickHits (c, byPitch))
        {
            const auto& x = c[(size_t) i];
            auto it = std::upper_bound (starts.begin(), starts.end(), x.start + 1.0);
            const double nxt = it == starts.end() ? (double) s->length() : *it;
            // ends where the next note starts (no overlap); the minimum only applies when the next note is further away
            Hit h; h.start = x.start; h.len = juce::jmax (0.03 * sr, juce::jmin ((double) maxSec * sr, juce::jmax (juce::jmin ((double) minSec * sr, nxt - x.start), nxt - x.start))); h.level = x.level; h.hz = x.hz;
            h.name = byPitch ? prefix + noteName (x.hz) : prefix + juce::String ((int) kit->rows[row].size() + 1);
            kit->rows[row].push_back (h);
        }
    };
    {
        // every bass note is weighed by where its energy sits: mostly under 80 Hz -> SUB, mostly 80-300 -> MID BASS,
        // the notes left over -> BASSLINE (so the three rows don't play the same slices)
        const int stem = lineStem;
        const auto fr = bandFrames (buf (stem), sr);
        const auto& curve = kit->fromStems ? fr.tot : fr.lo;
        const auto on = onsetFrames (curve, (int) (0.09 * framesPerSec), 0.06f);
        std::vector<Cand> subC, midC, bassC;
        std::vector<float> shares;
        struct BassN { double p; float hz, share; };
        std::vector<BassN> notesFound;
        for (int t : on)
        {
            const double p = kit->fromStems ? attackStart (buf (stem), toPos (t), sr, 0.03) : toPos (t);
            if (! kit->fromStems && drumNear (p, 0.03)) continue;   // in the mix, a low hit right on a drum is the drum
            const float hz = detectPitch (buf (stem), p, sr, 30.f, 300.f);
            if (hz <= 0.f) continue;
            const float eS = bandE (buf (stem), p, 0.15, 0.f, 80.f, sr), eM = bandE (buf (stem), p, 0.15, 80.f, 300.f, sr);
            const float subShare = eS / (eS + eM + 1.0e-12f);
            bassC.push_back ({ p, presence (bass, p, 0.15), bass, hz });
            notesFound.push_back ({ p, hz, subShare });
            shares.push_back (subShare);
        }
        // split at the track's own middle: the bass stem is mostly low, so "sub" = the notes heaviest under 80 Hz,
        // "mid bass" = the ones with the most 80-300 Hz in them (without stems: only clear sub notes)
        float split = 0.55f;
        if (kit->fromStems && ! shares.empty())
        {
            auto sorted = shares;
            std::nth_element (sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
            split = sorted[sorted.size() / 2];
        }
        for (auto& nf : notesFound)
        {
            if (nf.share >= split && nf.share > 0.3f) subC.push_back ({ nf.p, presence (sub, nf.p, 0.15), sub, nf.hz });
            else if (kit->fromStems) midC.push_back ({ nf.p, presence (midb, nf.p, 0.15), midb, nf.hz });
        }
        addHits (sub, subC, true, 1.5f, 0.05f, "SUB ");
        auto notUsed = [&] (std::vector<Cand>& c, std::initializer_list<int> rowsToCheck)
        {
            std::vector<Cand> out;
            for (auto& x : c) if (! usedNear (rowsToCheck, x.start, 0.04)) out.push_back (x);
            return out;
        };
        auto mids = notUsed (midC, { (int) sub });
        addHits (midb, mids, true, 1.5f, 0.05f, "");
        auto rest = notUsed (bassC, { (int) sub, (int) midb });
        addHits (bass, rest.size() >= 4 ? rest : bassC, true, 1.5f, 0.05f, "");
    }
    {
        // melody: the lead line of the music (chords count: their strongest note leads), cut where the line moves to a new
        // pitch or the note is struck again
        const int stem = melStem;
        const auto& mb = buf (stem);
        const auto lead = leadLine (mb, sr);
        const int nf = (int) lead.note.size();
        const double fps = 1.0 / juce::jmax (1.0e-6, lead.hopSecs);
        float loud = 0.f;
        if (nf > 0) { auto v = lead.level; std::nth_element (v.begin(), v.begin() + (long) (nf * 9 / 10), v.end()); loud = v[(size_t) (nf * 9 / 10)]; }
        auto sounding = [&] (int t) { return lead.level[(size_t) t] > 0.12f * loud && lead.tonal[(size_t) t] > 0.3f; };
        const double mid = 2048.0;   // a frame's time is its middle
        std::vector<int> struck;
        { const auto fr = bandFrames (mb, sr); for (int t : onsetFrames (fr.tot, (int) (0.09 * framesPerSec), 0.06f)) struck.push_back ((int) ((t * (double) hop - mid) / 512.0)); }
        struct MelN { double start, end; int note; float level, tonal; };
        std::vector<MelN> mel;
        size_t sk = 0;
        for (int t = 0; t < nf;)
        {
            if (! sounding (t)) { ++t; continue; }
            int e = t + 1, gap = 0; double ton = lead.tonal[(size_t) t], lv = lead.level[(size_t) t];
            while (sk < struck.size() && struck[sk] <= t + 5) ++sk;
            while (e < nf && lead.note[(size_t) e] == lead.note[(size_t) t] && ! (sk < struck.size() && e >= struck[sk]))
            {
                gap = sounding (e) ? 0 : gap + 1;
                if (gap > 4) break;
                ton += lead.tonal[(size_t) e]; lv += lead.level[(size_t) e]; ++e;
            }
            const int n = e - t;
            if (n >= (int) (0.07 * fps))
                mel.push_back ({ t * 512.0 + mid, e * 512.0 + mid, lead.note[(size_t) t], (float) (lv / n), (float) (ton / n) });
            t = e;
        }
        // a bit under ~1/16 that runs straight on into the next note is a slide or a passing ghost: the note before keeps it
        {
            const double tiny = 0.8 * grid.spbAt (0.5 * s->length()) / 4.0;
            std::vector<MelN> joined;
            for (auto& m : mel)
            {
                if (! joined.empty() && m.end - m.start < tiny && m.start - joined.back().end < 0.03 * sr) joined.back().end = m.end;
                else joined.push_back (m);
            }
            mel = std::move (joined);
        }
        std::vector<Cand> c;
        for (auto& m : mel)
        {
            if (! kit->fromStems && usedNear ({ (int) kick, (int) snare, (int) clap, (int) hat, (int) cym, (int) perc }, m.start, 0.02)) continue;
            m.start = attackStart (mb, m.start, sr, 0.04);
            c.push_back ({ m.start, m.level * m.tonal, notes, (float) (440.0 * std::pow (2.0, (m.note - 69) / 12.0)) });
        }
        // version 3: the melody as CHOPS: the phrase where the music sounds most fully (8 bars, or 4 in a short track),
        // cut on the grid into 16 equal parts that join up and never overlap (pads 1, 2, 3 ... play the phrase back)
        const double cb0 = std::ceil (grid.beat (0.0)), cb1 = std::floor (grid.beat ((double) s->length()));
        if (version >= 3 && cb1 - cb0 >= 16.0)
        {
            const double span = cb1 - cb0 >= 40.0 ? 32.0 : 16.0;
            auto rms = [&] (double p0, double p1)
            {
                const int a = juce::jlimit (0, mb.getNumSamples(), (int) p0), e = juce::jlimit (0, mb.getNumSamples(), (int) p1);
                if (e <= a) return 0.f;
                double sum = 0.0;
                for (int ch = 0; ch < mb.getNumChannels(); ++ch) { const float* d = mb.getReadPointer (ch); for (int i = a; i < e; i += 4) sum += (double) d[i] * d[i]; }
                return (float) std::sqrt (sum / (((e - a) / 4 + 1) * juce::jmax (1, mb.getNumChannels())));
            };
            std::vector<float> beatLv;
            for (double b = cb0; b < cb1; b += 1.0) beatLv.push_back (rms (grid.pos (b), grid.pos (b + 1.0)));
            float ref = 0.f;
            { auto v = beatLv; std::nth_element (v.begin(), v.begin() + (long) (v.size() * 9 / 10), v.end()); ref = v[v.size() * 9 / 10]; }
            // a full phrase: loud, and sounding on (nearly) every beat, so each chop holds a whole part of the wave
            const int firstBar = (int) (std::ceil (cb0 / 4.0) * 4.0 - cb0);
            int best = -1; float bestSc = 0.f;
            for (int k = firstBar; k + (int) span <= (int) beatLv.size(); k += 4)
            {
                float sum = 0.f; int full = 0;
                for (int j = 0; j < (int) span; ++j) { const float l = beatLv[(size_t) (k + j)]; sum += juce::jmin (l, ref); if (l >= 0.35f * ref) ++full; }
                const float cover = (float) full / (float) span;
                const float sc = sum / (float) span * cover * cover;
                if (sc > bestSc * 1.02f) { bestSc = sc; best = k; }
            }
            if (best >= 0 && bestSc > 0.f)
            {
                const double b0 = cb0 + best, step = span / (double) maxHits;
                for (int k = 0; k < maxHits; ++k)
                {
                    const double p0 = grid.pos (b0 + k * step), p1 = juce::jmin ((double) s->length(), grid.pos (b0 + (k + 1) * step));
                    if (p1 - p0 < 0.03 * sr) break;
                    Hit h;
                    h.start = p0; h.len = p1 - p0;
                    h.level = rms (p0, p1);
                    h.hz = detectPitch (mb, p0 + 0.02 * sr, sr, 80.f, 2000.f);
                    h.name = "CHOP " + juce::String (k + 1);
                    kit->rows[notes].push_back (h);
                }
            }
        }
        // the melody as a PHRASE: the 4 bars that are most a tune (clear, present notes that move over several pitches), cut
        // from note to note, in time order, so the slices join up (pads 1, 2, 3 ... play the melody back)
        std::sort (c.begin(), c.end(), [] (const Cand& x, const Cand& y) { return x.start < y.start; });
        const double fb = std::ceil (grid.beat (0.0) / 4.0) * 4.0, lb = std::floor (grid.beat ((double) s->length()));
        double bestB = fb; float bestS = 0.f;
        auto tune = [&] (double b)
        {
            const double p0 = grid.pos (b), p1 = grid.pos (b + 16.0);
            float sum = 0.f; int n = 0, moves = 0; float lastHz = 0.f; std::vector<float> pit;
            for (auto& cc : c)
            {
                if (cc.start < p0) continue;
                if (cc.start >= p1 || n >= maxHits) break;
                sum += cc.level; ++n;
                if (const float jump = lastHz > 0.f ? std::abs (std::log2 (cc.hz / lastHz)) : 0.f; jump > 0.04f && jump < 0.8f) ++moves;   // steps and small leaps make a tune
                lastHz = cc.hz;
                bool seen = false; for (float q : pit) seen |= std::abs (std::log2 (cc.hz / q)) < 0.04f;
                if (! seen) pit.push_back (cc.hz);
            }
            if (n < 3) return 0.f;
            return sum / (float) n * std::sqrt ((float) n) * (0.3f + juce::jmin (5.f, (float) pit.size())) * (0.5f + (float) moves / (float) n);
        };
        for (double b = fb; b + 16.0 <= lb; b += 4.0) if (const float sc = tune (b); sc > bestS) { bestS = sc; bestB = b; }
        if (! kit->rows[notes].empty()) {}   // cut as chops (above)
        else if (bestS > 0.f)
        {
            const double p1 = grid.pos (bestB + 16.0);
            std::vector<const Cand*> in;
            for (auto& cc : c) if (cc.start >= grid.pos (bestB) && cc.start < p1) in.push_back (&cc);
            const double cutEnd = (int) in.size() > maxHits ? in[(size_t) maxHits]->start : p1;
            if ((int) in.size() > maxHits) in.resize ((size_t) maxHits);   // the phrase from its start, 16 notes at most
            for (size_t k = 0; k < in.size(); ++k)
            {
                Hit h;
                h.start = in[k]->start;
                const double barEnd = grid.pos (grid.beat (in[k]->start) + 4.0);   // a slice is one bar at most
                const double end = juce::jmin (barEnd, k + 1 < in.size() ? in[k + 1]->start : juce::jmin (cutEnd, in[k]->start + 2.0 * sr));
                h.len = juce::jmax (0.05 * sr, end - h.start);
                h.level = in[k]->level;
                h.hz = in[k]->hz;
                h.name = "PHR " + juce::String ((int) k + 1) + " " + noteName (h.hz);
                kit->rows[notes].push_back (h);
            }
        }
        else addHits (notes, c, true, 2.f, 0.05f, "");
    }

    // ---- vocals: long phrases (VOX) and short shouts / one-word ad-libs (ADLIB), by how long each one sounds ----
    if (kit->fromStems)
    {
        const auto fr = bandFrames (buf (voxStem), sr);
        const auto on = onsetFrames (fr.tot, (int) (0.12 * framesPerSec), 0.07f);
        std::vector<Cand> phrases, shouts;
        for (size_t k = 0; k < on.size(); ++k)
        {
            const int t = on[k];
            const int lim = k + 1 < on.size() ? on[k + 1] : (int) fr.tot.size();
            float pk = 0.f;
            for (int i = t; i < juce::jmin (lim, t + (int) (0.1 * framesPerSec)); ++i) pk = juce::jmax (pk, fr.tot[(size_t) i]);
            int e = t;
            while (e < lim && fr.tot[(size_t) e] > pk * 0.03f) ++e;   // -15 dB
            const double secs = (e - t) / framesPerSec;
            const float lvl = std::sqrt (pk / hop);
            if (secs < 0.07) continue;
            (secs < 0.9 ? shouts : phrases).push_back ({ toPos (t), lvl, secs < 0.9 ? adlib : vox, (float) secs });
        }
        // only real voice: the vocal stem also holds a little of the rest (hats, synths, reverb) -- a slice is a vocal when the
        // vocal stem is a good part of the track there (at least 30% of the voice band, 200 Hz - 5 kHz) and loud next to the song's own singing
        std::vector<float> lv;
        for (auto* v : { &phrases, &shouts }) for (auto& x : *v) lv.push_back (x.level);
        float loud = 0.f;
        if (! lv.empty()) { std::sort (lv.begin(), lv.end()); loud = lv[(size_t) ((lv.size() - 1) * 9 / 10)]; }
        const auto& vb = buf (voxStem);
        auto voice = [&] (const Cand& x)
        {
            const double secs = juce::jlimit (0.25, 0.6, (double) x.hz);   // (at least a quarter second: a short burst of bleed does not pass)
            const float ev = bandE (vb, x.start, secs, 200.f, 5000.f, sr), em = bandE (s->buffer, x.start, secs, 200.f, 5000.f, sr);
            const float fv = bandE (vb, x.start, secs, 0.f, 0.f, sr), fm = bandE (s->buffer, x.start, secs, 0.f, 0.f, sr);
            return x.level >= loud * 0.18f && ev >= 0.3f * em && fv >= 0.15f * fm;   // (and a fair part of the whole sound)
        };
        if (version >= 2) for (auto* v : { &phrases, &shouts }) v->erase (std::remove_if (v->begin(), v->end(), [&] (const Cand& x) { return ! voice (x); }), v->end());
        for (auto& x : phrases) { x.hz = 0.f; x.level = presence (vox, x.start, 0.3); }
        addHits (vox, phrases, false, 2.5f, 0.25f, "VOX ");
        for (auto& x : shouts) { x.hz = 0.f; x.level = presence (adlib, x.start, 0.2); }
        addHits (adlib, shouts, false, 0.9f, 0.08f, "AD ");
    }

    // ---- unique: the sounds in the music that are least like the rest (a riser, a stab, a sweep, a one-off FX) ----
    {
        const auto fr = bandFrames (buf (melStem), sr);
        const auto on = onsetFrames (fr.tot, (int) (0.2 * framesPerSec), 0.05f);
        struct F { double pos; float f[5]; float lvl; };
        std::vector<F> fs;
        for (int t : on)
        {
            const int a = (int) (0.05 * framesPerSec), b2 = (int) (0.4 * framesPerSec);
            const float L = sumRange (fr.lo, t, t + a), M = sumRange (fr.mid, t, t + a), H = sumRange (fr.hi, t, t + a);
            const float sum = L + M + H + 1.0e-9f;
            const float tail = sumRange (fr.tot, t + a, t + b2) / (sumRange (fr.tot, t, t + a) + 1.0e-9f);
            const float lvl = std::sqrt (sumRange (fr.tot, t, t + 4) / (4 * hop));
            if (lvl < 1.0e-4f) continue;
            fs.push_back ({ toPos (t), { L / sum, M / sum, H / sum, std::log (tail + 1.0e-3f), std::log (lvl) }, lvl });
        }
        if (fs.size() >= 4)
        {
            float mean[5] {}, sd[5] {};
            for (auto& x : fs) for (int k = 0; k < 5; ++k) mean[k] += x.f[k] / (float) fs.size();
            for (auto& x : fs) for (int k = 0; k < 5; ++k) sd[k] += (x.f[k] - mean[k]) * (x.f[k] - mean[k]) / (float) fs.size();
            for (auto& v : sd) v = std::sqrt (v) + 1.0e-3f;
            std::vector<Cand> c;
            for (size_t i = 0; i < fs.size(); ++i)
            {
                float z = 0.f;
                for (int k = 0; k < 5; ++k) { const float d = (fs[i].f[k] - mean[k]) / sd[k]; z += d * d; }
                // rarity: few other events sound like this one
                int alike = 0;
                for (size_t j = 0; j < fs.size(); ++j)
                {
                    if (j == i) continue;
                    float d2 = 0.f;
                    for (int k = 0; k < 5; ++k) { const float d = (fs[i].f[k] - fs[j].f[k]) / sd[k]; d2 += d * d; }
                    alike += d2 < 1.0f ? 1 : 0;
                }
                const float score = z / (1.f + (float) alike);
                if (score > 1.5f && ! usedNear ({ (int) kick, (int) snare, (int) clap, (int) hat, (int) cym, (int) perc, (int) sub, (int) midb, (int) bass,
                                                       (int) notes, (int) vox, (int) adlib }, fs[i].pos, 0.04)) c.push_back ({ fs[i].pos, score, uniq, 0.f });
            }
            addHits (uniq, c, false, 1.5f, 0.1f, "FX ");
        }
    }

    // ---- the track's own groove: its busiest 4 bars, every onset placed on the nearest 1/16 ----
    double bestBar = std::ceil (firstBeat / 4.0) * 4.0;
    {
        int best = -1;
        for (double bar = bestBar; bar + 16.0 <= lastBeat; bar += 16.0)
            if (const int n = onsetsIn (bar, bar + 16.0); n > best) { best = n; bestBar = bar; }
    }
    auto place = [&] (int row, double pos, float level, float hz, int print)
    {
        if (kit->rows[row].empty()) return;
        const double b = grid.beat (pos) - bestBar;
        const int st = (int) std::round (b * 4.0);
        if (st < 0 || st >= grooveSteps) return;
        // the selected hit that sounds most like this one
        int bi = 0; float bd = 1e9f;
        for (int k = 0; k < (int) kit->rows[row].size(); ++k)
        {
            const auto& h = kit->rows[row][(size_t) k];
            if (std::abs (h.start - pos) < 1.0) { bi = k; break; }
            const float d = print >= 0 && k < (int) printOf[row].size() ? Printer::dist (prints[(size_t) print], prints[(size_t) printOf[row][(size_t) k]], row == kick ? 0 : Print::above200)
                          : hz > 0.f && h.hz > 0.f ? std::abs (std::log2 (hz / h.hz)) * 10.f : std::abs (h.level - level) / juce::jmax (0.001f, level);
            if (d < bd) { bd = d; bi = k; }
        }
        kit->groove[row][st] = (int8_t) (bi + 1);
    };
    for (int r = 0; r < numRows; ++r)
        if (isDrumRow (r)) for (auto& c : cand[r]) place (r, c.start, c.level, 0.f, c.print);
    for (int r : { (int) bass, (int) sub, (int) midb, (int) notes, (int) vox, (int) adlib })
        for (auto& h : kit->rows[r]) place (r, h.start, h.level, h.hz, -1);
    for (int k = 0; k < (int) kit->rows[fill].size(); ++k)   // a fill at the end of the 4-bar groove if one is there
    {
        const double b = grid.beat (kit->rows[fill][(size_t) k].start) - bestBar;
        if (b >= 0.0 && b < 16.0) kit->groove[fill][(int) std::round (b * 4.0)] = (int8_t) (k + 1);
    }
    return kit;
}

//==============================================================================
void RowEngine::trigger (const Hit& h, int hitIx, double speed, double adv, float velGain, float sus, double spStep, double srcLen, double outRate, bool reversed, double forceLen)
{
    // the next hit on the row cuts the one before it (a fast fade, no click), also one already in its release
    for (auto& vc : v) if (vc.active) vc.fadeStep = juce::jmax (vc.fadeStep, 1.f / 96.f);
    stopLeft = -1;   // a new hit after pause: the FX ring as normal again
    auto& nv = v[next];
    next ^= 1;
    transEnv = 1.f;
    { const auto ob = h.ownBand(); hitHp = ob.hp; hitLp = ob.lp; }   // a slice with its own band (SLICE EDIT) plays through it
    nv.hit = hitIx; nv.active = true; nv.pos = h.start; nv.speed = speed; nv.adv = adv; nv.fade = 1.f; nv.fadeStep = 0.f; nv.t = 0.0; nv.vg = velGain;
    nv.gran = std::abs (adv / juce::jmax (1.0e-6, speed) - 1.0) > 0.004;   // pitch and tempo differ: time-stretch
    const double natural = h.len / juce::jmax (1.0e-6, adv);   // the slice in output samples (at the tempo)
    nv.end = h.start + h.len;
    nv.gate = -1.0;
    nv.dir = reversed ? -1 : 1;
    if (reversed) { nv.pos = h.start + h.len - 2.0; nv.end = h.start; }   // from the slice's end back to its start
    {
        // grain A starts at its loudest point right on the slice start, so the attack is kept
        const double gl = 0.03 * outRate;
        nv.gPhase = 0.5; nv.gStart[0] = nv.pos - nv.dir * 0.5 * gl * speed; nv.gStart[1] = nv.pos;
    }
    if (sus < susNatural - 0.01f)
    {
        // shorter tail: hold part of the slice, then fade over a release that grows with it (0 = a sharp stab)
        const float x = juce::jmax (0.f, sus) / susNatural;
        const double len = natural * (0.04 + 0.96 * x * x);
        const double rel = juce::jmax (0.004 * outRate, len * 0.45);
        nv.gate = juce::jmax (0.002 * outRate, len - rel);
        nv.relStep = (float) (1.0 / rel);
    }
    else if (sus > susNatural + 0.01f)
    {
        // held: 1/16 up to 4 bars, never shorter than the slice; plays on through the source
        const double held = spStep * std::pow (64.0, (sus - susNatural) / (1.0 - susNatural));
        nv.gate = juce::jmax (natural, held);
        nv.relStep = (float) (1.0 / (0.012 * outRate));
        nv.end = reversed ? 0.0 : srcLen;   // held: plays on through the source (backwards when reversed)
    }
    if (forceLen > 0.0)
    {
        // pad SLICE LEN: exactly this long (a short fade at the end); longer than the slice plays on through the source
        const double rel = juce::jmin (0.006 * outRate, forceLen * 0.3);
        nv.gate = juce::jmax (1.0, forceLen - rel);
        nv.relStep = (float) (1.0 / juce::jmax (1.0, rel));
        nv.end = forceLen > natural ? (reversed ? 0.0 : srcLen) : (reversed ? h.start : h.start + h.len);
    }
}

void RowEngine::render (const KitData& kit, int row, const RowSettings& rs, float* L, float* R, int n, double outRate, double spStep,
                        float gL, float gR, const std::vector<int>& trigAt, const std::vector<int>& trigHit, float* sL, float* sR)
{
    const auto& hits = kit.rows[row];
    const auto& b = kit.bufferFor (row);
    const int len = b.getNumSamples();
    const float* dl = b.getReadPointer (0);
    const float* dr = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    // PIT moves the pitch only; the time runs at the tempo (fit): they differ = the slice is time-stretched
    const double base = kit.src->sampleRate / outRate;
    const double speed = std::pow (2.0, rs.pitch.load() / 12.0) * base, adv = base * juce::jlimit (0.25, 4.0, fit);
    const double grainLen = 0.03 * outRate;   // 30 ms grains, two of them half a grain apart
    const float atk = juce::jlimit (-1.f, 1.f, rs.attack.load());
    const float sus = juce::jlimit (0.f, 1.f, rs.sustain.load());
    // attack: left = fade in over up to ~300 ms, right = transient punch (up to +12 dB, falling away over ~60 ms)
    const double fadeIn = atk < 0.f ? 0.0015 + 0.3 * atk * atk : 0.0015;
    const float punch = atk > 0.f ? 3.f * atk : 0.f;
    size_t ti = 0;
    const float fRev = dry ? 0.f : rs.rev.load(), fDly = dry ? 0.f : rs.dly.load(), fDrv = dry ? 0.f : rs.drive.load(),
                fCru = dry ? 0.f : rs.crush.load(), fFlt = dry ? 0.f : rs.filt.load();
    const bool sends = fRev > 0.001f || fDly > 0.001f;
    bool any = v[0].active || v[1].active || ! trigAt.empty();
    if (any) tail = sends ? (stopLeft >= 0 ? stopLeft : (int) (6.0 * outRate)) : 0;
    if (! any && tail <= 0 && stopLeft < 0) { level *= 0.5f; return; }
    if (! any) tail -= n;
    for (int i = 0; i < n; ++i)
    {
        while (ti < trigAt.size() && trigAt[ti] <= i)
        {
            const int code = trigHit[ti++];
            const int h = code & 0xff, vl = (code >> 8) & 0x7f;
            const bool rv = (((code >> 15) & 1) != 0) != rs.backward.load();   // the step's flag flips the row's
            const float vg = vl > 0 ? std::pow ((float) vl / (float) defVel, 1.4f) : 1.f;
            const int pl = (code >> 16) & 7;   // pad SLICE LEN (0 = full)
            const double force = pl > 0 && pl < numPadLens ? padLenBeats[pl] * 4.0 * spStep : 0.0;
            // (a note made when the rank had more slices plays one that is there, not silence)
            const int ss = KitPlayer::semisOf (code);   // the step's own pitch
            if (h >= 0 && ! hits.empty()) trigger (hits[(size_t) h % hits.size()], h % (int) hits.size(), ss == 0 ? speed : speed * std::pow (2.0, ss / 12.0), adv, vg, sus, spStep, (double) len, outRate, rv, force);
        }
        float l = 0.f, r = 0.f;
        for (auto& vc : v)
        {
            if (! vc.active) continue;
            const int ip = (int) vc.pos;
            if (ip < 0 || ip + 1 >= len || (vc.dir > 0 ? vc.pos >= vc.end : vc.pos <= vc.end) || vc.fade <= 0.f) { vc.active = false; continue; }
            // the slice's own stem mix (SLICE EDIT), looked up in this kit each time (never a pointer into an old kit)
            const float* vdl = dl; const float* vdr = dr;
            int vlen = len; double voff = 0.0; bool window = false;
            if (vc.hit >= 0 && vc.hit < (int) hits.size())
                if (const auto& mb = hits[(size_t) vc.hit].mixBuf; mb != nullptr && mb->getNumSamples() > 0)
                {
                    vdl = mb->getReadPointer (0); vdr = mb->getReadPointer (juce::jmin (1, mb->getNumChannels() - 1));
                    vlen = mb->getNumSamples(); voff = hits[(size_t) vc.hit].mixOff; window = true;
                }
            // 16-tap windowed sinc (Interp.h): linear reading dulled the slices' highs and transients
            auto readAt = [&] (double p, float& ol, float& orr)
            {
                p -= voff;
                const int q = (int) p;
                if (q - interp::half >= 0 && q + interp::half + 1 < vlen)
                {
                    ol = interp::read ([vdl] (int k) { return vdl[k]; }, p);
                    orr = vdl == vdr ? ol : interp::read ([vdr] (int k) { return vdr[k]; }, p);
                }
                else if (window)
                {
                    // outside the mix window: silence (not the edge sample held)
                    const int last = vlen - 1;
                    if (p < -interp::half || p > last + interp::half) { ol = orr = 0.f; return; }
                    ol = interp::read ([vdl, last] (int k) { return k < 0 || k > last ? 0.f : vdl[k]; }, p);
                    orr = vdl == vdr ? ol : interp::read ([vdr, last] (int k) { return k < 0 || k > last ? 0.f : vdr[k]; }, p);
                }
                else
                {
                    const int last = vlen - 1;
                    p = juce::jlimit (0.0, (double) last, p);
                    ol = interp::read ([vdl, last] (int k) { return vdl[k < 0 ? 0 : (k > last ? last : k)]; }, p);
                    orr = vdl == vdr ? ol : interp::read ([vdr, last] (int k) { return vdr[k < 0 ? 0 : (k > last ? last : k)]; }, p);
                }
            };
            float xl, xr;
            if (vc.gran)
            {
                // two Hann grains (their windows add up to 1); each restarts at the voice's place in the slice
                // (which moves at the tempo) and reads at the pitch speed
                xl = xr = 0.f;
                for (int gi = 0; gi < 2; ++gi)
                {
                    const double ph = std::fmod (vc.gPhase + 0.5 * gi, 1.0);
                    const float w = (float) std::pow (std::sin (juce::MathConstants<double>::pi * ph), 2.0);
                    float a, b2;
                    readAt (vc.gStart[gi] + vc.dir * ph * grainLen * vc.speed, a, b2);
                    xl += a * w; xr += b2 * w;
                }
                const double before = vc.gPhase;
                vc.gPhase += 1.0 / grainLen;
                if (vc.gPhase >= 1.0) { vc.gPhase -= 1.0; vc.gStart[0] = vc.pos; }
                if (before < 0.5 && vc.gPhase >= 0.5) vc.gStart[1] = vc.pos;
            }
            else readAt (vc.pos, xl, xr);
            // attack on the hit's own clock
            const double t = vc.t;
            float g = vc.vg;
            if (punch > 0.f && t < 0.06) g *= 1.f + punch * (float) (t < 0.012 ? 1.0 : std::pow (1.0 - (t - 0.012) / 0.048, 2.0));
            if (t < fadeIn) g *= (float) std::pow (t / fadeIn, 1.5);
            if (vc.gate > 0.0)
            {
                vc.gate -= 1.0;
                if (vc.gate <= 0.0 && vc.fadeStep == 0.f) vc.fadeStep = vc.relStep;   // the tail fades out
            }
            const double left = (vc.dir > 0 ? vc.end - vc.pos : vc.pos - vc.end) / juce::jmax (1.0e-6, vc.adv);
            if (left < 96.0) g *= (float) (left / 96.0);             // fade at the end of the slice
            if (vc.fadeStep > 0.f) { vc.fade -= vc.fadeStep; g *= juce::jmax (0.f, vc.fade); }
            l += xl * g; r += xr * g;
            vc.pos += (vc.gran ? vc.adv : vc.speed) * vc.dir;
            vc.t += 1.0 / outRate;
        }
        sL[i] = l; sR[i] = r;
    }
    // the row's band: 24 dB/oct high-pass and / or low-pass (BANDS on)
    {
        const int rng = rs.bandRange.load();
        const bool own = hitHp > 0.f;   // the slice's own band (SLICE EDIT) wins over the rank's, also with BANDS off
        const auto bd = own ? RowBand { hitHp, hitLp } : bandFor (row, rng);
        if ((bandOn || own) && (bd.hp > 0.f || bd.lp > 0.f))
        {
            if (bandRate != outRate || bandKeyHp != bd.hp || bandKeyLp != bd.lp)
            {
                const double nyq = outRate * 0.45;
                for (auto& f : bandHp) { f.set (4, outRate, juce::jmax (10.0, (double) bd.hp), 0.707, 0.0); f.reset(); }
                for (auto& f : bandLp) { f.set (3, outRate, juce::jmin (nyq, (double) (bd.lp > 0.f ? bd.lp : 20000.f)), 0.707, 0.0); f.reset(); }
                bandRate = outRate; bandKeyHp = bd.hp; bandKeyLp = bd.lp;
            }
            // MID BASS and BASSLINE keep their transients: for ~30 ms after each hit the sound skips the low-pass,
            // then it eases into the band (the low-pass alone made them sound muffled)
            const bool keepAttack = row == midb || row == bass;
            const float tDec = (float) std::exp (-1.0 / (0.03 * outRate));
            for (int i = 0; i < n; ++i)
            {
                float l = sL[i], r = sR[i];
                if (bd.hp > 0.f) for (auto& f : bandHp) { l = f.process (l, 0); r = f.process (r, 1); }
                const float dl = l, dr = r;
                if (bd.lp > 0.f) for (auto& f : bandLp) { l = f.process (l, 0); r = f.process (r, 1); }
                if (keepAttack && transEnv > 1.0e-4f)
                {
                    l += (dl - l) * transEnv; r += (dr - r) * transEnv;
                    transEnv *= tDec;
                }
                sL[i] = l; sR[i] = r;
            }
        }
    }
    // EQ (only when it isn't flat)
    const float gains[3] { rs.low.load(), rs.mid.load(), rs.high.load() };
    const bool flat = std::abs (gains[0]) < 0.05f && std::abs (gains[1]) < 0.05f && std::abs (gains[2]) < 0.05f;
    if (! flat)
    {
        for (int k = 0; k < 3; ++k)
            if (gains[k] != eqKey[k]) { eq[k].set (k == 0 ? 0 : (k == 1 ? 1 : 2), outRate, k == 0 ? 150.0 : (k == 1 ? 1000.0 : 6000.0), k == 1 ? 0.8 : 0.707, gains[k]); eqKey[k] = gains[k]; }
        for (int i = 0; i < n; ++i)
            for (int k = 0; k < 3; ++k) { sL[i] = eq[k].process (sL[i], 0); sR[i] = eq[k].process (sR[i], 1); }
    }
    // ---- row FX: drive -> crush -> filter, then reverb and delay sends ----
    if (fDrv > 0.001f)
    {
        const float d = 1.f + 24.f * fDrv * fDrv, comp = 1.f / std::tanh (d) * (1.f - 0.35f * fDrv);
        for (int i = 0; i < n; ++i) { sL[i] = std::tanh (sL[i] * d) * comp; sR[i] = std::tanh (sR[i] * d) * comp; }
    }
    if (fCru > 0.001f)
    {
        const float steps = std::pow (2.f, 15.f - 11.f * fCru);            // 16 bits .. 4 bits
        const float hold = 1.f + 15.f * fCru * fCru;                         // sample-rate down to 1/16
        for (int i = 0; i < n; ++i)
        {
            crushPhase += 1.f;
            if (crushPhase >= hold) { crushPhase -= hold; crushHold[0] = std::round (sL[i] * steps) / steps; crushHold[1] = std::round (sR[i] * steps) / steps; }
            sL[i] = crushHold[0]; sR[i] = crushHold[1];
        }
    }
    if (std::abs (fFlt) > 0.02f)
    {
        if (fFlt != fltKey)
        {
            const double hz = fFlt < 0.f ? 20000.0 * std::pow (200.0 / 20000.0, (double) -fFlt) : 20.0 * std::pow (5000.0 / 20.0, (double) fFlt);
            for (auto& f : flt) f.set (fFlt < 0.f ? 3 : 4, outRate, hz, 0.8, 0.0);
            if ((fFlt < 0.f) != (fltKey < 0.f)) for (auto& f : flt) f.reset();
            fltKey = fFlt;
        }
        for (int i = 0; i < n; ++i) for (auto& f : flt) { sL[i] = f.process (sL[i], 0); sR[i] = f.process (sR[i], 1); }
    }
    // GLITCH: on some 1/16 steps (more with the knob) a tiny piece just played repeats for the step, sometimes backwards
    const float fChop = dry ? 0.f : rs.chop.load(), fGlt = dry ? 0.f : rs.glitch.load();
    if (fGlt > 0.001f && ! gRingL.empty() && bps > 0.0)
    {
        const int rl = (int) gRingL.size();
        const double spSt = 0.25 / bps;   // samples per 1/16
        for (int i = 0; i < n; ++i)
        {
            gRingL[(size_t) gW] = sL[i]; gRingR[(size_t) gW] = sR[i];
            const long long s16 = (long long) std::floor ((beat0 + i * bps) * 4.0 + 1.0e-9);
            if (s16 != gLast16)
            {
                gLast16 = s16;
                gOn = gRnd.nextFloat() < 0.15f + 0.6f * fGlt;
                if (gOn)
                {
                    const double div[] { 2.0, 4.0, 8.0 };   // a 1/32, 1/64 or 1/128 note piece
                    gLen = juce::jlimit (64, rl / 2, (int) (spSt / div[gRnd.nextInt (fGlt > 0.6f ? 3 : 2)]));
                    gStart = (gW - gLen + rl) % rl;
                    gRev = gRnd.nextFloat() < 0.3f;
                    gPos = 0;
                }
            }
            if (gOn && gLen > 0)
            {
                const int off = gRev ? gLen - 1 - gPos : gPos;
                const int ri = (gStart + off) % rl;
                const int edge = juce::jmin (gPos, gLen - 1 - gPos);
                const float e = edge < 32 ? (float) edge / 32.f : 1.f;   // short fades at each repeat: no clicks
                sL[i] = gRingL[(size_t) ri] * e; sR[i] = gRingR[(size_t) ri] * e;
                gPos = (gPos + 1) % gLen;
            }
            gW = (gW + 1) % rl;
        }
    }
    else gLast16 = LLONG_MIN;
    // CHOP: a tempo gate, half of each 1/8, 1/16 or 1/32 is open (the knob picks the rate), 2 ms ramps
    if (fChop > 0.001f && bps > 0.0)
    {
        const double rate = fChop < 0.34f ? 2.0 : (fChop < 0.67f ? 4.0 : 8.0);   // gates per beat
        const float k = (float) (1.0 - std::exp (-1.0 / (0.002 * outRate)));
        for (int i = 0; i < n; ++i)
        {
            const double ph = (beat0 + i * bps) * rate;
            const float target = ph - std::floor (ph) < 0.5 ? 1.f : 0.f;
            chopG += (target - chopG) * k;
            sL[i] *= chopG; sR[i] *= chopG;
        }
    }
    else chopG = 1.f;
    if (sends && (int) wetL.size() >= n && ! dlL.empty())
    {
        for (int i = 0; i < n; ++i) { wetL[i] = 0.f; wetR[i] = 0.f; }
        if (fRev > 0.001f)
        {
            const float size = rs.revSize.load();
            if (size != verbKey)
            {
                juce::Reverb::Parameters p;
                p.roomSize = 0.3f + 0.69f * size; p.damping = 0.6f - 0.35f * size; p.wetLevel = 1.f; p.dryLevel = 0.f; p.width = 1.f;
                verb.setParameters (p);
                verbKey = size;
            }
            std::vector<float>& tl = wetL; std::vector<float>& tr = wetR;
            for (int i = 0; i < n; ++i) { tl[i] = sL[i] * fRev; tr[i] = sR[i] * fRev; }
            verb.processStereo (tl.data(), tr.data(), n);
        }
        if (fDly > 0.001f)
        {
            const int len = (int) dlL.size();
            const int dsamp = juce::jlimit (1, len - 1, (int) (dlySteps[juce::jlimit (0, numDlyTimes - 1, (int) std::round (rs.dlyTime.load()))] * spStep));
            const float fb = 0.25f + 0.45f * fDly;
            for (int i = 0; i < n; ++i)
            {
                const int rd = (dlW - dsamp + len) % len;
                const float yl = dlL[(size_t) rd], yr = dlR[(size_t) rd];
                dlL[(size_t) dlW] = sL[i] * fDly + yr * fb;   // cross-fed: the repeats bounce left / right
                dlR[(size_t) dlW] = sR[i] * fDly + yl * fb;
                dlW = (dlW + 1) % len;
                wetL[i] += yl; wetR[i] += yr;
            }
        }
        for (int i = 0; i < n; ++i) { sL[i] += wetL[i]; sR[i] += wetR[i]; }
    }
    // pause: full level for the first half of the 1/8 note, then a fade to silence; then the FX are cleared
    if (stopLeft >= 0)
    {
        const int half = juce::jmax (1, stopLen / 2);
        for (int i = 0; i < n; ++i)
        {
            const float g = stopLeft > half ? 1.f : (float) stopLeft / (float) half;
            sL[i] *= g; sR[i] *= g;
            if (stopLeft > 0) --stopLeft;
        }
        if (stopLeft == 0)
        {
            verb.reset();
            std::fill (dlL.begin(), dlL.end(), 0.f);
            std::fill (dlR.begin(), dlR.end(), 0.f);
            for (auto& vc : v) vc.active = false;
            tail = 0;
            stopLeft = -1;
        }
    }
    float pk = 0.f;
    for (int i = 0; i < n; ++i)
    {
        L[i] += sL[i] * gL; R[i] += sR[i] * gR;
        pk = juce::jmax (pk, std::abs (sL[i] * gL));
    }
    level = juce::jmax (pk, level * 0.85f);
}

void RowEngine::stop (double outRate, int fxSamples)
{
    const float f = (float) (1.0 / juce::jmax (1.0, 0.005 * outRate));
    bool ringing = tail > 0;
    for (auto& vc : v) if (vc.active) { vc.fadeStep = juce::jmax (vc.fadeStep, f); ringing = true; }
    if (! ringing) return;
    stopLen = stopLeft = juce::jmax (1, fxSamples);
    tail = juce::jmin (tail, stopLeft);
}

void RowEngine::prepareFx (double outRate, int maxBlock)
{
    verb.setSampleRate (outRate);
    verb.reset();
    verbKey = -1.f;
    dlL.assign ((size_t) juce::jmax (2, (int) outRate), 0.f);
    dlR.assign ((size_t) juce::jmax (2, (int) outRate), 0.f);
    dlW = 0;
    wetL.assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    wetR.assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    gRingL.assign ((size_t) juce::jmax (256, (int) outRate), 0.f);
    gRingR.assign ((size_t) juce::jmax (256, (int) outRate), 0.f);
    gW = 0; gOn = false; gLast16 = LLONG_MIN; chopG = 1.f;
    tail = 0;
}

//==============================================================================
KitPlayer::KitPlayer()
{
    clearPattern (-2);
    for (int p = 0; p < numPats; ++p) { lenIdx[p].store (2); reps[p].store (1); }
    defaultPads();
    for (auto& s : skipAbs) s = LLONG_MIN;
    for (auto& sp : swPend) sp = -1;
    for (auto& r : hitBus) for (auto& h : r) h.store (-1);
    for (auto& h : hitNow) h = -1;
    padEvts.reserve (64);
}

// pad banks: 5 DRUMS (one rank per pad), 6 PERC, 7 MELODY (the melody rank's hits 1-9), 8 BASS (the bassline's hits 1-9).
// Pad 1 is bottom left. MIDI: ch 10, notes 36 + slot (36-71).
void KitPlayer::defaultPads()
{
    const int drums[numPads] { kick, snare, clap, hat, perc, bass, notes, vox, sub };
    const int percs[numPads] { perc, clap, hat, cym, uniq, fill, brk, adlib, snare };
    for (int i = 0; i < numPads; ++i)
    {
        padRow[i].store (drums[i]); padHit[i].store (-1);
        padRow[numPads + i].store (percs[i]); padHit[numPads + i].store (-1);
        padRow[2 * numPads + i].store (notes); padHit[2 * numPads + i].store (i == 0 ? padNextHit : i - 1);   // pad 1 = NEXT (the phrase), 2-9 = slices 1-8
        padRow[3 * numPads + i].store (bass); padHit[3 * numPads + i].store (i);
    }
    for (int i = 0; i < numPadSlots; ++i) padMidi[i].store (9 * 128 + 36 + i);
}

void KitPlayer::resetAll()
{
    setKit (nullptr, false);
    sourceFile.clear();
    clearPattern (-2);
    for (int p = 0; p < numPats; ++p) { lenIdx[p].store (2); reps[p].store (1); }
    chain.store (false); editPat.store (0);
    for (int g = 0; g < numGroups; ++g) { playG[g].store (0); cuedG[g].store (-1); editG[g].store (0); }
    defaultPads();
    padBank.store (0); padLen.store (0); sliceSrc.store (-1);
    for (auto& bn : bankName) bn.clear();
    for (auto& q : rs)
    {
        q.vol = 1.f; q.pitch = 0.f; q.attack = 0.f; q.sustain = susNatural; q.low = q.mid = q.high = 0.f;
        q.rev = 0.f; q.revSize = 0.5f; q.dly = 0.f; q.dlyTime = 1.f; q.drive = 0.f; q.crush = 0.f; q.filt = 0.f; q.chop = 0.f; q.glitch = 0.f;
        q.mute = false; q.solo = false; q.backward = false; q.bandRange = 0; q.swing = false; q.sel = 0;
        q.duckSrc = -1; q.duckAmt = 0.7f; q.duckRel = 0.35f; q.duckAtk = 0.16f; q.duckHold = 0.f; q.duckKnee = 0.f;
        q.bus = 0;
    }
    for (auto& r : hitBus) for (auto& h : r) h.store (-1);
    bands.store (true);
    swing.store (0.62f); swingGrid.store (0);
}

void KitPlayer::prepare (double sampleRate, int maxBlock)
{
    outRate = sampleRate;
    scratchL.assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    scratchR.assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    for (auto* v : { &duckL, &duckR, &duckG, &keyL, &keyR }) v->assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    for (int b = 0; b < numKitBuses; ++b) { busL[b].assign ((size_t) juce::jmax (1, maxBlock), 0.f); busR[b].assign ((size_t) juce::jmax (1, maxBlock), 0.f); }
    for (int r = 0; r < numRows; ++r) { trigAt[r].reserve (64); trigHit[r].reserve (64); rows[r].prepareFx (sampleRate, maxBlock); }
}

void KitPlayer::copySettingsFrom (const KitPlayer& o)
{
    for (int p = 0; p < numPats; ++p)
    {
        for (int r = 0; r < numRows; ++r)
            for (int st = 0; st < maxSteps; ++st) { pat[p][r][st].store (o.pat[p][r][st].load()); vel[p][r][st].store (o.vel[p][r][st].load()); split[p][r][st].store (o.split[p][r][st].load()); semis[p][r][st].store (o.semis[p][r][st].load()); }
        lenIdx[p].store (o.lenIdx[p].load()); reps[p].store (o.reps[p].load());
    }
    chain.store (o.chain.load()); cueQ.store (o.cueQ.load()); editPat.store (o.editPat.load());
    for (int g = 0; g < numGroups; ++g) { playG[g].store (o.playG[g].load()); editG[g].store (o.editG[g].load()); } bands.store (o.bands.load()); swing.store (o.swing.load()); swingGrid.store (o.swingGrid.load());
    for (int r = 0; r < numRows; ++r)
    {
        auto& a = rs[r]; const auto& b = o.rs[r];
        for (auto [x, y] : { std::pair { &a.vol, &b.vol }, { &a.pitch, &b.pitch }, { &a.attack, &b.attack }, { &a.sustain, &b.sustain },
                             { &a.low, &b.low }, { &a.mid, &b.mid }, { &a.high, &b.high }, { &a.rev, &b.rev }, { &a.revSize, &b.revSize },
                             { &a.dly, &b.dly }, { &a.dlyTime, &b.dlyTime }, { &a.drive, &b.drive }, { &a.crush, &b.crush },
                             { &a.filt, &b.filt }, { &a.chop, &b.chop }, { &a.glitch, &b.glitch } })
            x->store (y->load());
        a.mute.store (b.mute.load()); a.solo.store (b.solo.load()); a.backward.store (b.backward.load()); a.bandRange.store (b.bandRange.load()); a.swing.store (b.swing.load()); a.sel.store (b.sel.load());
        a.duckSrc.store (b.duckSrc.load()); a.duckAmt.store (b.duckAmt.load()); a.duckRel.store (b.duckRel.load());
        a.duckAtk.store (b.duckAtk.load()); a.duckHold.store (b.duckHold.load()); a.duckKnee.store (b.duckKnee.load());
        a.bus.store (b.bus.load());
        for (int h = 0; h < maxHits; ++h) hitBus[r][h].store (o.hitBus[r][h].load());
    }
    for (int pd = 0; pd < numPadSlots; ++pd) { padRow[pd].store (o.padRow[pd].load()); padHit[pd].store (o.padHit[pd].load()); }
    padBank.store (o.padBank.load()); padLen.store (o.padLen.load()); sliceSrc.store (o.sliceSrc.load());
    for (int b = 0; b < numPadBanks; ++b) bankName[b] = o.bankName[b];
}

void KitPlayer::setKit (std::shared_ptr<KitData> k, bool keepPattern)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        kit = k.get();
    }
    guiKit = k;   // the old kit is released here, on the message thread
    if (k == nullptr) return;
    if (k->src != nullptr && k->src->detectedBpm > 20.0 && (! keepPattern || trackBpm.load() <= 20.f)) trackBpm.store ((float) k->src->detectedBpm);
    for (int r = 0; r < numRows; ++r) rs[r].sel.store (juce::jlimit (0, juce::jmax (0, (int) k->rows[r].size() - 1), rs[r].sel.load()));
    for (auto& pn : padNext) pn.store (0);
    if (! keepPattern) { clearPattern (-2); loadGroove (0); for (auto& r : hitBus) for (auto& h : r) h.store (-1); }
}

// p: -1 = the edited pattern, -2 = all patterns
void KitPlayer::clearPattern (int p)
{
    for (int q = 0; q < numPats; ++q)
        if (p == -2 || q == (p < 0 ? editPat.load() : p))
            for (int r = 0; r < numRows; ++r) for (int s = 0; s < maxSteps; ++s) { pat[q][r][s].store (0); vel[q][r][s].store ((uint8_t) defVel); split[q][r][s].store (0); semis[q][r][s].store (0); }
}

void KitPlayer::clearRow (int r, int p)
{
    const int q = p < 0 ? editPat.load() : p;
    for (int s = 0; s < maxSteps; ++s) { pat[q][r][s].store (0); split[q][r][s].store (0); semis[q][r][s].store (0); }
}

void KitPlayer::copyPattern (int from, int to)
{
    if (from == to) return;
    for (int r = 0; r < numRows; ++r)
        for (int s = 0; s < maxSteps; ++s) { vel[to][r][s].store (vel[from][r][s].load()); pat[to][r][s].store (pat[from][r][s].load()); split[to][r][s].store (split[from][r][s].load()); semis[to][r][s].store (semis[from][r][s].load()); }
    lenIdx[to].store (lenIdx[from].load());
}

bool KitPlayer::patternHasNotes (int p) const
{
    const int n = patSteps (p);
    for (int r = 0; r < numRows; ++r) for (int s = 0; s < n; ++s) if (pat[p][r][s].load (std::memory_order_relaxed) != 0) return true;
    return false;
}

void KitPlayer::loadGroove (int p)
{
    auto k = guiKit;
    const int q = p < 0 ? editPat.load() : p;
    clearPattern (q);
    if (k == nullptr) return;
    for (int r = 0; r < numRows; ++r)
        for (int st = 0; st < maxSteps; ++st) setStep (q, r, st, k->groove[r][st % grooveSteps]);
}

void KitPlayer::selectPattern (int p, bool playingNow)
{
    for (int g = 0; g < numGroups; ++g) selectPatternFor (g, p, playingNow);
}

void KitPlayer::selectPatternFor (int g, int p, bool playingNow)
{
    p = juce::jlimit (0, numPats - 1, p);
    g = juce::jlimit (0, numGroups - 1, g);
    editPat.store (p);
    editG[g].store (p);
    if (playingNow) cuedG[g].store (p);
    else { playG[g].store (p); cuedG[g].store (-1); }
}

void KitPlayer::randomizeRow (int r, int steps, juce::Random& rnd)
{
    auto k = guiKit;
    if (k == nullptr) return;
    const int q = editPat.load();
    const int nh = (int) k->rows[r].size();
    juce::ignoreUnused (steps);
    steps = maxSteps;   // fill the whole pattern, so a longer Length later still has a part
    clearRow (r, q);
    if (nh == 0) return;
    auto pick = [&] { return (int8_t) (1 + rnd.nextInt (nh)); };
    auto put = [&] (int st, int v) { setStep (q, r, st, v, v != 0 ? 80 + rnd.nextInt (40) : defVel); };
    if (r == fill)          // a fill closing some phrases
    {
        for (int bar = 0; bar * stepsPerBar < steps; ++bar)
            if ((bar % 4 == 3 && rnd.nextFloat() < 0.75f) || rnd.nextFloat() < 0.12f)
                put (juce::jmin (steps - 1, bar * stepsPerBar + (rnd.nextBool() ? 12 : 8)), pick());
        return;
    }
    if (r == brk || r == uniq)   // whole-bar breaks / a one-off sound on some bars
    {
        for (int bar = 0; bar * stepsPerBar < steps; ++bar)
            if (rnd.nextFloat() < (r == brk ? 0.4f : 0.25f)) put (bar * stepsPerBar + (r == brk ? 0 : 4 * rnd.nextInt (4)), pick());
        return;
    }
    int lit = 0;
    for (int st = 0; st < grooveSteps; ++st) lit += k->groove[r][st] != 0 ? 1 : 0;
    const float density = juce::jmax (isDrumRow (r) ? 0.08f : 0.05f, (float) lit / (float) grooveSteps);
    const bool tonal = ! isDrumRow (r);
    // a one-bar motif, varied per bar: keeps groove hits mostly, adds ghost hits, swaps which hit plays
    int8_t motif[stepsPerBar] {};
    uint8_t mv[stepsPerBar] {};
    const int gBar = rnd.nextInt (grooveSteps / stepsPerBar) * stepsPerBar;
    for (int st = 0; st < stepsPerBar; ++st)
    {
        const bool inGroove = k->groove[r][gBar + st] != 0;
        const bool on = inGroove ? rnd.nextFloat() < 0.85f : rnd.nextFloat() < density * (st % 2 == 0 ? 0.6f : 0.3f);
        if (on) motif[st] = (inGroove && ! tonal && rnd.nextFloat() < 0.5f) ? k->groove[r][gBar + st] : pick();
        mv[st] = (uint8_t) (inGroove ? 95 + rnd.nextInt (32) : 55 + rnd.nextInt (35));   // ghost hits are softer
    }
    for (int st = 0; st < steps; ++st)
    {
        int8_t v = motif[st % stepsPerBar];
        if (st / stepsPerBar % 2 == 1 && rnd.nextFloat() < 0.08f) v = v != 0 ? 0 : pick();   // small variation every other bar
        setStep (q, r, st, v, mv[st % stepsPerBar]);
    }
}

void KitPlayer::audition (int row, int hit, int st) { pendingAudition.store (row * 256 + hit + ((juce::jlimit (-maxStepSemis, maxStepSemis, st) & 0x3f) << 16)); }

void duckCurve (DuckEnv& st, const std::vector<int>& srcAt, const RowSettings& rs, double rate, float* g, int n)
{
    const int atkN = juce::jmax (1, (int) (duckAtkMs (juce::jlimit (0.f, 1.f, rs.duckAtk.load())) * 0.001 * rate));
    const int holdN = (int) (duckHoldMs (juce::jlimit (0.f, 1.f, rs.duckHold.load())) * 0.001 * rate);
    const float rel = (float) std::exp (-1.0 / (duckRelMs (juce::jlimit (0.f, 1.f, rs.duckRel.load())) * 0.001 * rate * 0.35));
    const float amt = juce::jlimit (0.f, 1.f, rs.duckAmt.load()), knee = juce::jlimit (0.f, 1.f, rs.duckKnee.load());
    size_t k = 0;
    for (int i = 0; i < n; ++i)
    {
        while (k < srcAt.size() && srcAt[k] <= i) { st.atk = atkN; st.hold = holdN; ++k; }
        if (st.atk > 0) { st.env += (1.f - st.env) / (float) st.atk; --st.atk; }
        else if (st.hold > 0) --st.hold;
        else st.env *= rel;
        // KNEE: soft = the dip eases in and out (an S curve) instead of following the envelope straight
        const float e = st.env, soft = e * e * (3.f - 2.f * e);
        g[i] = 1.f - amt * (e + (soft - e) * knee);
    }
}

float KitPlayer::rowGain (int r, bool anySolo) const
{
    const auto& s = rs[r];
    if (s.mute.load() || (anySolo && ! s.solo.load())) return 0.f;
    return s.vol.load();
}

int KitPlayer::padTarget (int pad, int& row) const
{
    row = juce::jlimit (0, numRows - 1, padRow[pad].load());
    const int h = padHit[pad].load();
    if (h == padNextHit)   // NEXT: the slice after the last one this pad played (wraps round)
    {
        const int nh = kit != nullptr ? (int) kit->rows[row].size() : 0;
        return nh > 0 ? ((padNext[pad].load() % nh) + nh) % nh : 0;
    }
    const int nh = kit != nullptr ? (int) kit->rows[row].size() : 0;
    return h >= 0 ? (nh > 0 ? h % nh : h) : rs[row].sel.load();
}

void KitPlayer::padDown (int pad, int velocity, int at)
{
    if (pad < 0 || pad >= numPadSlots) return;
    if (padEvts.size() < 64) padEvts.push_back ({ pad, juce::jlimit (1, 127, velocity), juce::jmax (0, at) });
}

void KitPlayer::padUp (int pad)
{
    if (pad >= 0 && pad < numPadSlots) held &= ~(1ull << pad);
}

int KitPlayer::padForNote (int ch, int note) const
{
    const int key = ch * 128 + note;
    for (int i = 0; i < numPadSlots; ++i) if (padMidi[i].load() == key) return i;
    return -1;
}

// the playing pattern ended at step a: play it again, the cued one, or the next one in the chain
void KitPlayer::nextPattern (int g, long long a)
{
    ++repCount[g];
    int next = curPat[g];
    if (const int c = cuedG[g].exchange (-1); c >= 0) { next = c; repCount[g] = 0; }
    else if (chain.load() && repCount[g] >= juce::jmax (1, reps[curPat[g]].load()))
    {
        for (int k = 1; k <= numPats; ++k)
        {
            const int q = (curPat[g] + k) % numPats;
            if (reps[q].load() > 0 && patternHasNotes (q)) { next = q; break; }
        }
        repCount[g] = 0;
    }
    if (next != curPat[g]) { curPat[g] = next; playG[g].store (next); }
    patStartAbs[g] = a;
}

void KitPlayer::render (juce::AudioBuffer<float>& out, int n, const BeatContext& ctx, bool on, bool playing, float gain, float pan)
{
    busN = juce::jmin (n, (int) busL[0].size());
    for (int b = 0; b < numKitBuses; ++b) { std::fill (busL[b].begin(), busL[b].begin() + busN, 0.f); std::fill (busR[b].begin(), busR[b].begin() + busN, 0.f); }
    const juce::SpinLock::ScopedTryLockType tl (lock);
    if (! tl.isLocked() || kit == nullptr) { uiStep.store (-1); padEvts.clear(); return; }
    if (n > (int) scratchL.size()) n = (int) scratchL.size();
    for (int r = 0; r < numRows; ++r) { trigAt[r].clear(); trigHit[r].clear(); }
    if (pendingCut.exchange (false))
        for (int r = 0; r < numRows; ++r) rows[r].stop (outRate, juce::jmax (1, (int) (0.004 * outRate)));   // (a 4 ms fade, no click)
    if (const int a = pendingAudition.exchange (-1); a >= 0)
    {
        const int r = juce::jlimit (0, numRows - 1, (a >> 8) & 0xff);
        trigAt[r].push_back (0); trigHit[r].push_back ((a & 0xff) | (defVel << 8) | (((a >> 16) & 0x3f) << 20));
    }
    const bool run = on && playing;
    { const double f = fitFor (ctx.bpm); for (auto& re : rows) re.fit = f; }
    double spStep = 0.25 / juce::jmax (1.0e-9, ctx.beatsPerSample);
    if (run) lastSpStep = spStep;
    else if (lastSpStep > 0.0) spStep = lastSpStep;
    if (wasRun && ! run)
        // pause (or kit off): the slices stop now, the row FX ring for a 1/8 note (two steps), max 1 s
        for (int r = 0; r < numRows; ++r) rows[r].stop (outRate, (int) juce::jmin (outRate, 2.0 * spStep));
    wasRun = run;
    // pads: play now; REC writes the hit into the playing pattern on the nearest 1/16
    for (auto& e : padEvts)
    {
        int r = 0;
        const int h = padTarget (e.pad, r);
        const int v = fullLevel.load() ? 127 : e.vel;
        held |= 1ull << e.pad;
        heldVel[e.pad] = v;
        uiPadFlash[e.pad].store (1.f);
        if (kit->rows[r].empty() || h < 0 || h >= (int) kit->rows[r].size()) continue;
        if (erase.load()) continue;   // ERASE + pad: removes the pad's row as the steps go by (below)
        const int at = juce::jlimit (0, juce::jmax (0, n - 1), e.at);   // when the key / click came in (steady timing)
        trigAt[r].push_back (at); trigHit[r].push_back (h | (v << 8) | (juce::jlimit (0, numPadLens - 1, padLen.load()) << 16));   // SLICE LEN
        if (padHit[e.pad].load() == padNextHit) padNext[e.pad].store ((h + 1) % (int) kit->rows[r].size());
        if (run && padRec.load() && lastStepAbs != LLONG_MIN)
        {
            const long long aR = (long long) std::llround ((ctx.beatPos + at * ctx.beatsPerSample) * 4.0);
            const int g = groupOf (r);
            const int len = patSteps (curPat[g]);
            const int st = (int) ((((aR - patStartAbs[g]) % len) + len) % len);
            setStep (curPat[g], r, st, h + 1, v); setSemis (curPat[g], r, st, 0);   // (as played)
            if (aR > lastStepAbs) skipAbs[r] = aR;   // that step hasn't played yet: don't play it twice
        }
    }
    padEvts.clear();
    // swung steps held over from the last block
    for (int r = 0; r < numRows; ++r)
        if (swPend[r] >= 0)
        {
            if (! run) swPend[r] = -1;
            else if (swPend[r] < n) { trigAt[r].push_back (swPend[r]); trigHit[r].push_back (swHit[r]); swPend[r] = -1; }
            else swPend[r] -= n;
        }
    // 1/16 swing moves the late 1/16 inside each 1/8; 1/8 swing moves the late 1/8 inside each beat (twice as far)
    const int swDelay = (int) std::llround ((2.0 * juce::jlimit (0.5f, 0.75f, swing.load()) - 1.0) * spStep * (swingGrid.load() == 1 ? 2.0 : 1.0));
    if (run)
    {
        const int nrStep = nrRate32[juce::jlimit (0, 3, nrRate.load())];
        for (int i = 0; i < n; ++i)
        {
            const double bp = ctx.beatPos + i * ctx.beatsPerSample;
            const long long a32 = (long long) std::floor (bp * 8.0 + 1.0e-9);
            if (a32 == last32) continue;
            last32 = a32;
            // note repeat: held pads retrigger on the rate grid (and record with REC)
            if (noteRepeat.load() && held != 0 && a32 % nrStep == 0)
                for (int pd = 0; pd < numPadSlots; ++pd)
                    if (((held >> pd) & 1ull) != 0 && ! erase.load())
                    {
                        int r = 0;
                        const int h = padTarget (pd, r);
                        if (h < 0 || h >= (int) kit->rows[r].size()) continue;
                        if (a32 % 2 == 0 && padRec.load() && lastStepAbs != LLONG_MIN) continue;   // on a 1/16: written + played below
                        trigAt[r].push_back (i); trigHit[r].push_back (h | (heldVel[pd] << 8));
                    }
            if (a32 % 2 != 0 && lastStepAbs != LLONG_MIN)   // (a start on the second half of a step plays that step now)
            {
                // the second half of a split step: a 1/32 later, same hit and velocity
                if (lastStepAbs != LLONG_MIN && lastStepAbs == (a32 - 1) / 2)
                    for (int r = 0; r < numRows; ++r)
                        if (const int g = groupOf (r), ls = lastSt[g]; ls >= 0 && split[curPat[g]][r][ls].load (std::memory_order_relaxed) != 0)
                            if (const int v = pat[curPat[g]][r][ls].load (std::memory_order_relaxed); v > 0)
                            {
                                const int at = (rs[r].swing.load() && swungStep (lastStepAbs)) ? i + swDelay : i;
                                const int code = (v - 1) | (vel[curPat[g]][r][ls].load (std::memory_order_relaxed) << 8) | semisCode (semisAt (curPat[g], r, ls));
                                if (at < n) { trigAt[r].push_back (at); trigHit[r].push_back (code); }
                                else if (swPend[r] < 0) { swPend[r] = at - n; swHit[r] = code; }
                            }
                continue;
            }
            const long long a = (a32 - (((a32 % 2) + 2) % 2)) / 2;   // floor (a32 / 2), also below zero
            if (a == lastStepAbs) continue;
            if (lastStepAbs == LLONG_MIN)
            {
                // starting: chain from its first pattern, else the chosen one; always from the top (bar 1, step 1)
                for (int g = 0; g < numGroups; ++g)
                {
                    curPat[g] = juce::jlimit (0, numPats - 1, playG[g].load());
                    if (chain.load())
                        for (int q = 0; q < numPats; ++q) if (reps[q].load() > 0 && patternHasNotes (q)) { curPat[g] = q; break; }
                    if (const int c = cuedG[g].exchange (-1); c >= 0) curPat[g] = c;
                    patStartAbs[g] = a;
                    repCount[g] = 0;
                }
            }
            lastStepAbs = a;
            int stG[numGroups];
            for (int g = 0; g < numGroups; ++g)
            {
                if (const int q = cueQ.load (std::memory_order_relaxed); q > 0 && a != patStartAbs[g] && cuedG[g].load (std::memory_order_relaxed) >= 0)
                {
                    // CUE length: the cued pattern takes over on the next 1 bar / 1/2 / 1/4 / 1/8 / 1/16 of the master clock
                    const long long qs = cueQSteps (q);
                    if (((a % qs) + qs) % qs == 0)
                        if (const int c = cuedG[g].exchange (-1); c >= 0)
                        {
                            curPat[g] = c; playG[g].store (c); repCount[g] = 0;
                            if (q == cueNow)
                            {
                                // NOW: keep the place (wrapped into the new pattern's length)
                                const long long ps = juce::jmax (1, patSteps (c)), in = a - patStartAbs[g];
                                patStartAbs[g] = a - (((in % ps) + ps) % ps);
                            }
                            else patStartAbs[g] = a;
                        }
                }
                if (a < patStartAbs[g])
                {
                    // the clock went back: a small step back past the start = the track plays reversed, so that is the
                    // pattern's end (a cued pattern takes over there, as at the end going forward); else a seek
                    if (patStartAbs[g] - a <= 2)
                        if (const int c = cuedG[g].exchange (-1); c >= 0) { curPat[g] = c; playG[g].store (c); repCount[g] = 0; }
                    const int ps = patSteps (curPat[g]);
                    patStartAbs[g] = a - (((a % ps) + ps) % ps);
                }
                if (a - patStartAbs[g] >= patSteps (curPat[g])) nextPattern (g, a);
                stG[g] = (int) (a - patStartAbs[g]);
                lastSt[g] = stG[g];
                uiStepG[g].store (stG[g]);
                uiPatG[g].store (curPat[g]);
                uiRepG[g].store (repCount[g]);
            }
            for (int r = 0; r < numRows; ++r)
            {
                const int g = groupOf (r), cp = curPat[g], st = stG[g];
                if (erase.load())
                    for (int pd = 0; pd < numPadSlots; ++pd)
                        if (((held >> pd) & 1ull) != 0 && padRow[pd].load() == r) { pat[cp][r][st].store (0); semis[cp][r][st].store (0); }
                if (skipAbs[r] == a) { skipAbs[r] = LLONG_MIN; continue; }
                if (const int v = pat[cp][r][st].load (std::memory_order_relaxed); v > 0)
                {
                    const int code = (v - 1) | (vel[cp][r][st].load (std::memory_order_relaxed) << 8) | semisCode (semisAt (cp, r, st));
                    // SWING: on a swung rank the second 1/16 of each 1/8 comes late
                    const int at = (rs[r].swing.load() && swungStep (a)) ? i + swDelay : i;
                    if (at < n) { trigAt[r].push_back (at); trigHit[r].push_back (code); }
                    else { swPend[r] = at - n; swHit[r] = code; }
                }
            }
            // note repeat + REC: held pads are written on each 1/16 they land on
            if (noteRepeat.load() && padRec.load() && held != 0 && a32 % nrStep == 0 && ! erase.load())
                for (int pd = 0; pd < numPadSlots; ++pd)
                    if (((held >> pd) & 1ull) != 0)
                    {
                        int r = 0;
                        const int h = padTarget (pd, r);
                        if (h < 0 || h >= (int) kit->rows[r].size()) continue;
                        setStep (curPat[groupOf (r)], r, stG[groupOf (r)], h + 1, heldVel[pd]); setSemis (curPat[groupOf (r)], r, stG[groupOf (r)], 0);
                        trigAt[r].push_back (i); trigHit[r].push_back (h | (heldVel[pd] << 8));
                    }
        }
    }
    else { lastStepAbs = LLONG_MIN; last32 = LLONG_MIN; for (int g = 0; g < numGroups; ++g) { lastSt[g] = -1; uiStepG[g].store (-1); } }
    for (auto& f : uiPadFlash) f.store (f.load() * 0.85f);
    for (int r = 0; r < numRows; ++r)
        if (trigAt[r].size() > 1)   // pads + steps in one block: keep them in time order
        {
            std::vector<std::pair<int, int>> tmp;
            for (size_t k = 0; k < trigAt[r].size(); ++k) tmp.push_back ({ trigAt[r][k], trigHit[r][k] });
            std::stable_sort (tmp.begin(), tmp.end(), [] (auto& x, auto& y) { return x.first < y.first; });
            for (size_t k = 0; k < tmp.size(); ++k) { trigAt[r][k] = tmp[k].first; trigHit[r][k] = tmp[k].second; }
        }

    bool anySolo = false;
    for (auto& s : rs) anySolo |= s.solo.load();
    const float gl = gain * std::sqrt (0.5f * (1.f - pan)) * 1.41421356f, gr = gain * std::sqrt (0.5f * (1.f + pan)) * 1.41421356f;
    float* outL = out.getWritePointer (0);
    float* outR = out.getWritePointer (1);
    const uint32_t km = keyMask.load();
    keyN = juce::jmin (n, (int) keyL.size());
    std::fill (keyL.begin(), keyL.begin() + keyN, 0.f);
    std::fill (keyR.begin(), keyR.begin() + keyN, 0.f);
    for (int r = 0; r < numRows; ++r)
    {
        const float rg = rowGain (r, anySolo);
        const bool keyRow = ((km >> r) & 1u) != 0 && n <= (int) duckL.size();
        // FX BUS: the bus of the slice triggered last in this block (else the one it was playing to), else the rank's
        if (! trigHit[r].empty()) hitNow[r] = trigHit[r].back() & 0xff;
        const int bn = juce::jlimit (0, numKitBuses, busOfHit (r, hitNow[r]));   // (a change of bus is heard at once)
        float* L = bn > 0 && n <= busN ? busL[bn - 1].data() : outL;
        float* R = bn > 0 && n <= busN ? busR[bn - 1].data() : outR;
        rows[r].bandOn = bands.load();
        rows[r].beat0 = ctx.beatPos; rows[r].bps = ctx.beatsPerSample;
        const int ds = rs[r].duckSrc.load();
        if (ds >= 0 && ds < numRows && ds != r && n <= (int) duckL.size())
        {
            // DUCK: render this rank on its own, dip it on each hit of the source rank (if that rank is heard), then mix it in
            static const std::vector<int> none;
            const bool srcOn = rowGain (ds, anySolo) > 0.f;
            duckCurve (duckSt[r], srcOn ? trigAt[ds] : none, rs[r], outRate, duckG.data(), n);
            std::fill (duckL.begin(), duckL.begin() + n, 0.f);
            std::fill (duckR.begin(), duckR.begin() + n, 0.f);
            rows[r].render (*kit, r, rs[r], duckL.data(), duckR.data(), n, outRate, spStep, gl * rg, gr * rg, trigAt[r], trigHit[r], scratchL.data(), scratchR.data());
            for (int i = 0; i < n; ++i)
            {
                const float l = duckL[(size_t) i] * duckG[(size_t) i], rr = duckR[(size_t) i] * duckG[(size_t) i];
                L[i] += l; R[i] += rr;
                if (keyRow) { keyL[(size_t) i] += l; keyR[(size_t) i] += rr; }
            }
            uiDuck[r].store (1.f - duckG[(size_t) (n - 1)]);
        }
        else if (keyRow)
        {
            // a DUCK KEY row: render it on its own, so it also goes to the key
            duckSt[r].reset(); uiDuck[r].store (0.f);
            std::fill (duckL.begin(), duckL.begin() + n, 0.f);
            std::fill (duckR.begin(), duckR.begin() + n, 0.f);
            rows[r].render (*kit, r, rs[r], duckL.data(), duckR.data(), n, outRate, spStep, gl * rg, gr * rg, trigAt[r], trigHit[r], scratchL.data(), scratchR.data());
            for (int i = 0; i < n; ++i)
            {
                L[i] += duckL[(size_t) i]; R[i] += duckR[(size_t) i];
                keyL[(size_t) i] += duckL[(size_t) i]; keyR[(size_t) i] += duckR[(size_t) i];
            }
        }
        else
        {
            duckSt[r].reset(); uiDuck[r].store (0.f);
            rows[r].render (*kit, r, rs[r], L, R, n, outRate, spStep, gl * rg, gr * rg, trigAt[r], trigHit[r], scratchL.data(), scratchR.data());
        }
        uiRowLevel[r].store (rows[r].level);
        {
            const auto& lv = rows[r].v[rows[r].next ^ 1];   // the newest voice
            uiRowPos[r].store (lv.active && rg > 0.f ? lv.pos : -1.0);
            uiRowHit[r].store (hitNow[r]);
        }
    }
}

void KitPlayer::renderOffline (int rowMask, int p, double bpm, double sampleRate, juce::AudioBuffer<float>& out)
{
    renderSequence (rowMask, { juce::jlimit (0, numPats - 1, p) }, bpm, sampleRate, true, false, true, out);
}

void KitPlayer::renderSequence (int rowMask, const std::vector<int>& patsIn, double bpm, double sampleRate, bool wet, bool keepTail, bool loop,
                                juce::AudioBuffer<float>& out, std::vector<int>* patStart)
{
    auto k = guiKit;
    // global step g -> (pattern, its step)
    std::vector<int> gp, gs;
    if (patStart != nullptr) patStart->clear();
    const double spStep = 0.25 * 60.0 / bpm * sampleRate;
    for (int q : patsIn)
    {
        q = juce::jlimit (0, numPats - 1, q);
        if (patStart != nullptr) patStart->push_back ((int) std::round ((double) gp.size() * spStep));
        for (int st = 0; st < patSteps (q); ++st) { gp.push_back (q); gs.push_back (st); }
    }
    const int steps = (int) gp.size();
    const int total = (int) std::round (steps * spStep);
    const int maxTail = keepTail ? (int) (12.0 * sampleRate) : 0;
    out.setSize (2, juce::jmax (1, total + maxTail));
    out.clear();
    if (k == nullptr || steps == 0) { out.setSize (2, juce::jmax (1, total), false, true); return; }
    auto eng = std::make_unique<RowEngine[]> (numRows);
    const int block = 512;
    for (int r = 0; r < numRows; ++r) { eng[(size_t) r].prepareFx (sampleRate, block); eng[(size_t) r].dry = ! wet; }
    std::vector<float> sl ((size_t) block), sr2 ((size_t) block), dg ((size_t) block);
    std::vector<int> at[numRows], hit[numRows];
    DuckEnv dSt[numRows];
    bool anySolo = false;
    for (auto& s : rs) anySolo |= s.solo.load();
    int end = total;                       // the written length (grows with the tail)
    const int passes = keepTail ? 1 : (loop ? 2 : 1);
    // every rank's hits as (sample, code), with SWING (as the kit plays them live) and split second halves
    const double swDelay = (2.0 * juce::jlimit (0.5f, 0.75f, swing.load()) - 1.0) * spStep * (swingGrid.load() == 1 ? 2.0 : 1.0);
    std::vector<std::pair<int, int>> ev[numRows];
    for (int st = 0; st < steps; ++st)
        for (int r = 0; r < numRows; ++r)
            if (const int v = pat[gp[(size_t) st]][r][gs[(size_t) st]].load(); v > 0)
            {
                const int code = (v - 1) | (vel[gp[(size_t) st]][r][gs[(size_t) st]].load() << 8) | semisCode (semisAt (gp[(size_t) st], r, gs[(size_t) st]));
                const double sw = rs[r].swing.load() && swungStep (st) ? swDelay : 0.0;
                ev[r].push_back ({ (int) std::round (st * spStep + sw), code });
                if (split[gp[(size_t) st]][r][gs[(size_t) st]].load() != 0) ev[r].push_back ({ (int) std::round ((st + 0.5) * spStep + sw), code });
            }
    for (auto& e : ev) std::sort (e.begin(), e.end());
    // loop: two passes over the loop, the first lets tails ring into the start, the second is written
    for (int pass = 0; pass < passes; ++pass)
    {
        const bool write = pass == passes - 1;
        int quiet = 0;
        size_t idx[numRows] {};
        const int limit = write ? total + maxTail : total;
        for (int pos = 0; pos < limit; pos += block)
        {
            const int n = juce::jmin (block, limit - pos);
            for (int r = 0; r < numRows; ++r)
            {
                at[r].clear(); hit[r].clear();
                if (((rowMask >> r) & 1) == 0) continue;
                while (idx[r] < ev[r].size() && ev[r][idx[r]].first < pos + n)
                {
                    at[r].push_back (juce::jmax (0, ev[r][idx[r]].first - pos)); hit[r].push_back (ev[r][idx[r]].second);
                    ++idx[r];
                }
            }
            juce::AudioBuffer<float> tmp (2, n);
            tmp.clear();
            for (int r = 0; r < numRows; ++r)
            {
                if (((rowMask >> r) & 1) == 0) continue;
                const float g = rowGain (r, anySolo);
                eng[(size_t) r].bandOn = bands.load();
                eng[(size_t) r].fit = fitFor (bpm);
                eng[(size_t) r].beat0 = pos / spStep * 0.25; eng[(size_t) r].bps = 0.25 / spStep;
                const int ds = rs[r].duckSrc.load();
                if (ds >= 0 && ds < numRows && ds != r)
                {
                    // DUCK follows the source rank's steps, even when that rank is not in this render
                    std::vector<int> srcAt;
                    if (rowGain (ds, anySolo) > 0.f)
                    {
                        for (auto& e2 : ev[ds])
                            if (const int o = e2.first - pos; o >= 0 && o < n) srcAt.push_back (o);
                        std::sort (srcAt.begin(), srcAt.end());
                    }
                    duckCurve (dSt[r], srcAt, rs[r], sampleRate, dg.data(), n);
                    juce::AudioBuffer<float> one (2, n);
                    one.clear();
                    eng[(size_t) r].render (*k, r, rs[r], one.getWritePointer (0), one.getWritePointer (1), n, sampleRate, spStep, g, g, at[r], hit[r], sl.data(), sr2.data());
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        auto* d = tmp.getWritePointer (ch);
                        const auto* s1 = one.getReadPointer (ch);
                        for (int i = 0; i < n; ++i) d[i] += s1[i] * dg[(size_t) i];
                    }
                }
                else
                    eng[(size_t) r].render (*k, r, rs[r], tmp.getWritePointer (0), tmp.getWritePointer (1), n, sampleRate, spStep, g, g, at[r], hit[r], sl.data(), sr2.data());
            }
            if (write) { out.copyFrom (0, pos, tmp, 0, 0, n); out.copyFrom (1, pos, tmp, 1, 0, n); }
            if (write && pos + n > total)
            {
                // the tail: stop once it has been below -84 dB for a quarter second
                const float pk = juce::jmax (tmp.getMagnitude (0, 0, n), tmp.getMagnitude (1, 0, n));
                if (pk > 6.0e-5f) { quiet = 0; end = pos + n; } else quiet += n;
                if (quiet > (int) (0.25 * sampleRate)) break;
            }
        }
    }
    out.setSize (2, juce::jmax (1, juce::jmax (total, end)), true, true);
}
} // namespace bd
