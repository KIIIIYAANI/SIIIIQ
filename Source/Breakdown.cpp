#include "Breakdown.h"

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

struct Cand { double start; float level; int row; float hz; };

// keep the loudest maxHits (one per pitch first for tonal rows), back in time order
std::vector<int> pickHits (const std::vector<Cand>& c, bool byPitch)
{
    std::vector<int> idx ((size_t) c.size());
    for (size_t i = 0; i < c.size(); ++i) idx[i] = (int) i;
    std::stable_sort (idx.begin(), idx.end(), [&] (int a, int b) { return c[(size_t) a].level > c[(size_t) b].level; });
    std::vector<int> out;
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
        if (std::find (out.begin(), out.end(), i) == out.end()) out.push_back (i);
    }
    std::sort (out.begin(), out.end(), [&] (int a, int b) { return c[(size_t) a].start < c[(size_t) b].start; });
    return out;
}
} // namespace

std::shared_ptr<KitData> analyse (std::shared_ptr<SampleData> s, Deck::Grid grid)
{
    auto kit = std::make_shared<KitData>();
    kit->src = s;
    if (s == nullptr || s->length() < 4096) return kit;
    const double sr = s->sampleRate;
    kit->fromStems = s->hasStems && s->stemProgress.load() >= 0.999f;
    const int drumStem = kit->fromStems ? 1 : -1;
    const int stemFor[numRows] { drumStem, drumStem, drumStem, drumStem, drumStem, drumStem, drumStem,
                                 kit->fromStems ? 2 : -1, kit->fromStems ? 3 : -1, kit->fromStems ? 0 : -1 };
    for (int r = 0; r < numRows; ++r) kit->stemOf[r] = stemFor[r];
    auto buf = [&] (int stem) -> const juce::AudioBuffer<float>& { return stem >= 0 ? s->stems[(size_t) stem] : s->buffer; };
    const double framesPerSec = sr / hop;
    auto toPos = [&] (int frame) { return juce::jmax (0.0, frame * (double) hop - 0.001 * sr); };

    // ---- drums: onsets, sorted into kick / snare / hat / cymbal / perc by where the energy sits and how it rings ----
    const auto drums = bandFrames (buf (drumStem), sr);
    const auto dOn = onsetFrames (drums.tot, (int) (0.045 * framesPerSec), 0.05f);
    std::vector<Cand> cand[numRows];
    const double maxLen[] { 0.45, 0.4, 0.18, 1.2, 0.35 };
    std::vector<double> drumOnsetPos;
    for (size_t k = 0; k < dOn.size(); ++k)
    {
        const int t = dOn[k];
        const int a = (int) (0.035 * framesPerSec), b2 = (int) (0.15 * framesPerSec);
        const float L = sumRange (drums.lo, t, t + a), M = sumRange (drums.mid, t, t + a), H = sumRange (drums.hi, t, t + a);
        const float tail = sumRange (drums.tot, t + a, t + b2), head = sumRange (drums.tot, t, t + a) + 1.0e-9f;
        const float sum = L + M + H + 1.0e-9f, fl = L / sum, fh = H / sum;
        const float decay = tail / head;
        int row = perc;
        if (fl > 0.5f) row = kick;
        else if (fh > 0.55f) row = decay > 0.9f ? cym : hat;
        else if (fh > 0.12f && M > L) row = snare;
        const float lvl = std::sqrt (sumRange (drums.tot, t, t + 2) / (2 * hop));
        cand[row].push_back ({ toPos (t), lvl, row, 0.f });
        drumOnsetPos.push_back (toPos (t));
    }
    auto nextDrumAfter = [&] (double p)
    {
        auto it = std::upper_bound (drumOnsetPos.begin(), drumOnsetPos.end(), p + 1.0);
        return it == drumOnsetPos.end() ? (double) s->length() : *it;
    };
    for (int r = kick; r <= perc; ++r)
    {
        for (int i : pickHits (cand[r], false))
        {
            const auto& c = cand[r][(size_t) i];
            Hit h;
            h.start = c.start;
            h.len = juce::jmax (0.03 * sr, juce::jmin (maxLen[r] * sr, nextDrumAfter (c.start) - c.start));
            h.level = c.level;
            h.name = juce::String (r == cym ? "CYM" : rowNames[r]) + " " + juce::String ((int) kit->rows[r].size() + 1);
            kit->rows[r].push_back (h);
        }
    }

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

    // ---- tonal rows: bass notes, music notes, vocal phrases ----
    struct Tonal { int row, stem; float lo, hi, gap, maxSec; bool pitched; };
    const Tonal tonal[] { { bass, stemFor[bass], 30.f, 300.f, 0.09f, 1.5f, true },
                          { notes, stemFor[notes], 80.f, 1500.f, 0.1f, 2.f, true },
                          { vox, stemFor[vox], 80.f, 1000.f, 0.25f, 2.5f, false } };
    for (auto& tn : tonal)
    {
        if (! kit->fromStems && tn.row == vox) continue;   // no vocal phrases without stems
        const auto fr = bandFrames (buf (tn.stem), sr);
        const auto& curve = (tn.row == bass && ! kit->fromStems) ? fr.lo : fr.tot;
        const auto on = onsetFrames (curve, (int) (tn.gap * framesPerSec), tn.row == vox ? 0.08f : 0.06f);
        std::vector<Cand> c;
        for (int t : on)
        {
            const double p = toPos (t);
            const float hz = tn.pitched ? detectPitch (buf (tn.stem), p, sr, tn.lo, tn.hi) : 0.f;
            if (tn.pitched && hz <= 0.f) continue;
            c.push_back ({ p, std::sqrt (sumRange (curve, t, t + 4) / (4 * hop)), tn.row, hz });
        }
        std::vector<double> starts;
        for (auto& x : c) starts.push_back (x.start);
        for (int i : pickHits (c, tn.pitched))
        {
            const auto& x = c[(size_t) i];
            auto it = std::upper_bound (starts.begin(), starts.end(), x.start + 1.0);
            const double nxt = it == starts.end() ? (double) s->length() : *it;
            Hit h; h.start = x.start; h.len = juce::jmax (0.05 * sr, juce::jmin (tn.maxSec * sr, nxt - x.start)); h.level = x.level; h.hz = x.hz;
            h.name = tn.pitched ? noteName (x.hz) : "VOX " + juce::String ((int) kit->rows[tn.row].size() + 1);
            kit->rows[tn.row].push_back (h);
        }
        // the groove for this row: every onset mapped to the selected hit nearest in pitch / level
        for (auto& x : c) { juce::ignoreUnused (x); }
    }

    // ---- the track's own groove: its busiest 4 bars, every onset placed on the nearest 1/16 ----
    double bestBar = std::ceil (firstBeat / 4.0) * 4.0;
    {
        int best = -1;
        for (double bar = bestBar; bar + 16.0 <= lastBeat; bar += 16.0)
            if (const int n = onsetsIn (bar, bar + 16.0); n > best) { best = n; bestBar = bar; }
    }
    auto place = [&] (int row, double pos, float level, float hz)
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
            const float d = hz > 0.f && h.hz > 0.f ? std::abs (std::log2 (hz / h.hz)) * 10.f : std::abs (h.level - level) / juce::jmax (0.001f, level);
            if (d < bd) { bd = d; bi = k; }
        }
        kit->groove[row][st] = (int8_t) (bi + 1);
    };
    for (int r = kick; r <= perc; ++r)
        for (auto& c : cand[r]) place (r, c.start, c.level, 0.f);
    for (int r : { bass, notes, vox })
        for (auto& h : kit->rows[r]) place (r, h.start, h.level, h.hz);
    for (int k = 0; k < (int) kit->rows[fill].size(); ++k)   // a fill at the end of the 4-bar groove if one is there
    {
        const double b = grid.beat (kit->rows[fill][(size_t) k].start) - bestBar;
        if (b >= 0.0 && b < 16.0) kit->groove[fill][(int) std::round (b * 4.0)] = (int8_t) (k + 1);
    }
    return kit;
}

//==============================================================================
void RowEngine::trigger (const Hit& h, double speed)
{
    for (auto& vc : v) if (vc.active && vc.fadeStep == 0.f) vc.fadeStep = 1.f / 96.f;   // the previous hit fades out (no click)
    auto& nv = v[next];
    next ^= 1;
    nv.active = true; nv.pos = h.start; nv.end = h.start + h.len; nv.speed = speed; nv.fade = 1.f; nv.fadeStep = 0.f; nv.t = 0.0;
}

void RowEngine::render (const KitData& kit, int row, const RowSettings& rs, float* L, float* R, int n, double outRate, float gL, float gR,
                        const std::vector<int>& trigAt, const std::vector<int>& trigHit, float* sL, float* sR)
{
    const auto& hits = kit.rows[row];
    const auto& b = kit.bufferFor (row);
    const int len = b.getNumSamples();
    const float* dl = b.getReadPointer (0);
    const float* dr = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
    const double speed = std::pow (2.0, rs.pitch.load() / 12.0) * kit.src->sampleRate / outRate;
    const float atk = rs.attack.load(), sus = rs.sustain.load();
    size_t ti = 0;
    bool any = v[0].active || v[1].active || ! trigAt.empty();
    if (! any) { level *= 0.5f; return; }
    for (int i = 0; i < n; ++i)
    {
        while (ti < trigAt.size() && trigAt[ti] <= i)
        {
            const int h = trigHit[ti++];
            if (h >= 0 && h < (int) hits.size()) trigger (hits[(size_t) h], speed);
        }
        float l = 0.f, r = 0.f;
        for (auto& vc : v)
        {
            if (! vc.active) continue;
            const int ip = (int) vc.pos;
            if (ip < 0 || ip + 1 >= len || vc.pos >= vc.end || vc.fade <= 0.f) { vc.active = false; continue; }
            const float fr = (float) (vc.pos - ip);
            float xl = dl[ip] + (dl[ip + 1] - dl[ip]) * fr, xr = dr[ip] + (dr[ip + 1] - dr[ip]) * fr;
            // transient shaper on the hit's own clock: attack lifts / softens the first 20 ms, sustain stretches / cuts the tail
            const double t = vc.t;
            float g = 1.f;
            if (t < 0.02) g *= 1.f + atk * (float) (1.0 - t / 0.02);
            if (t > 0.03)
            {
                if (sus < 0.f) g *= (float) std::exp (-(t - 0.03) / (0.02 + 0.6 * (1.0 + sus)));
                else g *= 1.f + sus * (float) juce::jmin (1.0, (t - 0.03) / 0.05);
            }
            const double left = (vc.end - vc.pos) / juce::jmax (1.0e-6, vc.speed);
            if (left < 96.0) g *= (float) (left / 96.0);             // fade at the end of the slice
            if (vc.t < 0.0015) g *= (float) (vc.t / 0.0015);          // and in at the start
            if (vc.fadeStep > 0.f) { vc.fade -= vc.fadeStep; g *= juce::jmax (0.f, vc.fade); }
            l += xl * g; r += xr * g;
            vc.pos += vc.speed;
            vc.t += 1.0 / outRate;
        }
        sL[i] = l; sR[i] = r;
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
    float pk = 0.f;
    for (int i = 0; i < n; ++i)
    {
        L[i] += sL[i] * gL; R[i] += sR[i] * gR;
        pk = juce::jmax (pk, std::abs (sL[i] * gL));
    }
    level = juce::jmax (pk, level * 0.85f);
}

//==============================================================================
KitPlayer::KitPlayer()
{
    for (auto& r : pat) for (auto& s : r) s.store (0);
}

void KitPlayer::prepare (double sampleRate, int maxBlock)
{
    outRate = sampleRate;
    scratchL.assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    scratchR.assign ((size_t) juce::jmax (1, maxBlock), 0.f);
    for (int r = 0; r < numRows; ++r) { trigAt[r].reserve (64); trigHit[r].reserve (64); }
}

void KitPlayer::setKit (std::shared_ptr<KitData> k, bool keepPattern)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        kit = k.get();
    }
    guiKit = k;   // the old kit is released here, on the message thread
    if (k == nullptr) return;
    for (int r = 0; r < numRows; ++r) rs[r].sel.store (juce::jlimit (0, juce::jmax (0, (int) k->rows[r].size() - 1), rs[r].sel.load()));
    if (! keepPattern) loadGroove();
}

void KitPlayer::clearPattern() { for (auto& r : pat) for (auto& s : r) s.store (0); }

void KitPlayer::loadGroove()
{
    auto k = guiKit;
    clearPattern();
    if (k == nullptr) return;
    for (int r = 0; r < numRows; ++r)
        for (int st = 0; st < maxSteps; ++st) pat[r][st].store (k->groove[r][st % grooveSteps]);
}

void KitPlayer::randomizeRow (int r, int steps, juce::Random& rnd)
{
    auto k = guiKit;
    if (k == nullptr) return;
    const int nh = (int) k->rows[r].size();
    juce::ignoreUnused (steps);
    steps = maxSteps;   // fill the whole pattern, so a longer Length later still has a part
    for (int st = 0; st < maxSteps; ++st) pat[r][st].store (0);
    if (nh == 0) return;
    auto pick = [&] { return (int8_t) (1 + rnd.nextInt (nh)); };
    if (r == fill)          // a fill closing some phrases
    {
        for (int bar = 0; bar * stepsPerBar < steps; ++bar)
            if ((bar % 4 == 3 && rnd.nextFloat() < 0.75f) || rnd.nextFloat() < 0.12f)
                pat[r][juce::jmin (steps - 1, bar * stepsPerBar + (rnd.nextBool() ? 12 : 8))].store (pick());
        return;
    }
    if (r == brk)           // whole-bar breaks on some bars
    {
        for (int bar = 0; bar * stepsPerBar < steps; ++bar)
            if (rnd.nextFloat() < 0.4f) pat[r][bar * stepsPerBar].store (pick());
        return;
    }
    int lit = 0;
    for (int st = 0; st < grooveSteps; ++st) lit += k->groove[r][st] != 0 ? 1 : 0;
    const float density = juce::jmax (r <= perc ? 0.08f : 0.05f, (float) lit / (float) grooveSteps);
    const bool tonal = r >= bass;
    // a one-bar motif, varied per bar: keeps groove hits mostly, adds ghost hits, swaps which hit plays
    int8_t motif[stepsPerBar] {};
    const int gBar = rnd.nextInt (grooveSteps / stepsPerBar) * stepsPerBar;
    for (int st = 0; st < stepsPerBar; ++st)
    {
        const bool inGroove = k->groove[r][gBar + st] != 0;
        const bool on = inGroove ? rnd.nextFloat() < 0.85f : rnd.nextFloat() < density * (st % 2 == 0 ? 0.6f : 0.3f);
        if (on) motif[st] = (inGroove && ! tonal && rnd.nextFloat() < 0.5f) ? k->groove[r][gBar + st] : pick();
    }
    for (int st = 0; st < steps; ++st)
    {
        int8_t v = motif[st % stepsPerBar];
        if (st / stepsPerBar % 2 == 1 && rnd.nextFloat() < 0.08f) v = v != 0 ? 0 : pick();   // small variation every other bar
        pat[r][st].store (v);
    }
}

void KitPlayer::audition (int row, int hit) { pendingAudition.store (row * 256 + hit); }

float KitPlayer::rowGain (int r, bool anySolo) const
{
    if (rs[r].mute.load() || (anySolo && ! rs[r].solo.load())) return 0.f;
    return rs[r].vol.load();
}

void KitPlayer::render (juce::AudioBuffer<float>& out, int n, const BeatContext& ctx, bool on, bool playing, int steps, float gain, float pan)
{
    const juce::SpinLock::ScopedTryLockType tl (lock);
    if (! tl.isLocked() || kit == nullptr) { uiStep.store (-1); return; }
    if (n > (int) scratchL.size()) n = (int) scratchL.size();
    for (int r = 0; r < numRows; ++r) { trigAt[r].clear(); trigHit[r].clear(); }
    if (const int a = pendingAudition.exchange (-1); a >= 0)
    {
        const int r = juce::jlimit (0, numRows - 1, a / 256);
        trigAt[r].push_back (0); trigHit[r].push_back (a % 256);
    }
    steps = juce::jlimit (1, maxSteps, steps);
    if (on && playing)
    {
        for (int i = 0; i < n; ++i)
        {
            const long long a = (long long) std::floor ((ctx.beatPos + i * ctx.beatsPerSample) * 4.0 + 1.0e-9);
            if (a == lastStepAbs) continue;
            lastStepAbs = a;
            const int st = (int) (((a % steps) + steps) % steps);
            uiStep.store (st);
            for (int r = 0; r < numRows; ++r)
                if (const int v = pat[r][st].load (std::memory_order_relaxed); v > 0) { trigAt[r].push_back (i); trigHit[r].push_back (v - 1); }
        }
    }
    else { lastStepAbs = LLONG_MIN; uiStep.store (-1); }

    bool anySolo = false;
    for (auto& s : rs) anySolo |= s.solo.load();
    const float gl = gain * std::sqrt (0.5f * (1.f - pan)) * 1.41421356f, gr = gain * std::sqrt (0.5f * (1.f + pan)) * 1.41421356f;
    float* L = out.getWritePointer (0);
    float* R = out.getWritePointer (1);
    for (int r = 0; r < numRows; ++r)
    {
        const float rg = rowGain (r, anySolo);
        rows[r].render (*kit, r, rs[r], L, R, n, outRate, gl * rg, gr * rg, trigAt[r], trigHit[r], scratchL.data(), scratchR.data());
        uiRowLevel[r].store (rows[r].level);
    }
}

void KitPlayer::renderOffline (int rowMask, int steps, double bpm, double sampleRate, juce::AudioBuffer<float>& out)
{
    auto k = guiKit;
    steps = juce::jlimit (1, maxSteps, steps);
    const double spStep = 0.25 * 60.0 / bpm * sampleRate;
    const int total = (int) std::round (steps * spStep);
    out.setSize (2, juce::jmax (1, total));
    out.clear();
    if (k == nullptr) return;
    auto eng = std::make_unique<RowEngine[]> (numRows);
    const int block = 512;
    std::vector<float> sl ((size_t) block), sr2 ((size_t) block);
    std::vector<int> at[numRows], hit[numRows];
    bool anySolo = false;
    for (auto& s : rs) anySolo |= s.solo.load();
    // two passes over the loop: the first lets tails ring into the start, the second is written
    for (int pass = 0; pass < 2; ++pass)
    {
        int nextStep = 0;
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = juce::jmin (block, total - pos);
            for (int r = 0; r < numRows; ++r) { at[r].clear(); hit[r].clear(); }
            while (nextStep < steps && (int) std::round (nextStep * spStep) < pos + n)
            {
                const int off = juce::jmax (0, (int) std::round (nextStep * spStep) - pos);
                for (int r = 0; r < numRows; ++r)
                    if (((rowMask >> r) & 1) != 0)
                        if (const int v = pat[r][nextStep].load(); v > 0) { at[r].push_back (off); hit[r].push_back (v - 1); }
                ++nextStep;
            }
            juce::AudioBuffer<float> tmp (2, n);
            tmp.clear();
            for (int r = 0; r < numRows; ++r)
            {
                if (((rowMask >> r) & 1) == 0) continue;
                const float g = rowGain (r, anySolo);
                eng[(size_t) r].render (*k, r, rs[r], tmp.getWritePointer (0), tmp.getWritePointer (1), n, sampleRate, g, g, at[r], hit[r], sl.data(), sr2.data());
            }
            if (pass == 1) { out.copyFrom (0, pos, tmp, 0, 0, n); out.copyFrom (1, pos, tmp, 1, 0, n); }
        }
    }
}
} // namespace bd
