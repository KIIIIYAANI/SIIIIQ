#pragma once
#include "Effects.h"

// FX RACK chains: build your own effect chain for the master bus and for each deck.
// 5 buses (0 = MAIN, 1..4 = decks) x 8 slots. Each slot holds one device (any type, any number of the same type,
// each with its own settings). A slot's knobs are plain 0..1 parameters (rk<bus>_<slot>_k1..k4, _mix, _on), so
// MIDI learn and automation work; the device type is session state (it is not automatable).
// Devices are made on the message thread and swapped in under a lock the audio thread only tries
// (when it is busy for that block, the bus plays through dry for one block, no waiting).
namespace rk
{
constexpr int numBuses = 5, numSlots = 8, numKnobs = 4;
enum Type { filter = 0, eq, comp, distort, pitch, gate, melt, freeze, delay, reverb, chorus, phaser, utility, numTypes };

struct TypeInfo { const char* name; const char* knob[numKnobs]; float def[numKnobs]; float mix; unsigned colour; };
inline const TypeInfo types[numTypes] {
    { "FILTER",     { "CUTOFF", "RESO", "MODE", "DRIVE" },   { 0.75f, 0.2f, 0.f, 0.f },    1.f,   0xff4fc3f7 },
    { "EQ",         { "LOW", "MID", "FREQ", "HIGH" },        { 0.5f, 0.5f, 0.5f, 0.5f },   1.f,   0xff81c784 },
    { "COMPRESSOR", { "THRESH", "RATIO", "ATTACK", "RELEASE" }, { 0.6f, 0.3f, 0.3f, 0.4f }, 1.f,  0xffffd54f },
    { "DISTORT",    { "DRIVE", "CRUSH", "", "" },            { 0.5f, 0.f, 0.f, 0.f },      1.f,   0xffff7043 },
    { "PITCH",      { "SEMIS", "JITTER", "", "" },           { 0.396f, 0.3f, 0.f, 0.f },   1.f,   0xffba68c8 },
    { "GATE",       { "RATE", "PATTERN", "DEPTH", "" },      { 0.5f, 0.25f, 1.f, 0.f },    1.f,   0xff4db6ac },
    { "MELT",       { "AMOUNT", "WOBBLE", "", "" },          { 0.5f, 0.4f, 0.f, 0.f },     1.f,   0xfff06292 },
    { "FREEZE",     { "SIZE", "JITTER", "", "" },            { 0.4f, 0.3f, 0.f, 0.f },     1.f,   0xff90caf9 },
    { "DELAY",      { "TIME", "FEEDBACK", "", "" },          { 0.6f, 0.5f, 0.f, 0.f },     0.4f,  0xff7986cb },
    { "REVERB",     { "SIZE", "DAMP", "", "" },              { 0.7f, 0.4f, 0.f, 0.f },     0.35f, 0xff9575cd },
    { "CHORUS",     { "RATE", "DEPTH", "DELAY", "FEEDBACK" }, { 0.3f, 0.4f, 0.3f, 0.5f },  0.5f,  0xffaed581 },
    { "PHASER",     { "RATE", "DEPTH", "CENTRE", "FEEDBACK" }, { 0.3f, 0.6f, 0.4f, 0.6f }, 0.6f,  0xffffb74d },
    { "UTILITY",    { "GAIN", "WIDTH", "PAN", "BASS MONO" }, { 0.5f, 0.5f, 0.5f, 0.f },    1.f,   0xffb0bec5 },
};

inline juce::String id (int bus, int slot, const char* what) { return "rk" + juce::String (bus) + "_" + juce::String (slot) + "_" + what; }
inline juce::String busName (int b) { return b == 0 ? juce::String ("MAIN") : "DECK " + juce::String (b); }

// --- knob value -> real value (shared by the DSP and the text on screen) ---
inline float expMap (float k, float lo, float hi) { return lo * std::pow (hi / lo, juce::jlimit (0.f, 1.f, k)); }
inline const float gateRates[] { 1.f / 16, 1.f / 8, 1.f / 4, 1.f / 2, 1.f, 2.f, 4.f };
inline const float delayTimes[] { 1.f / 16, 1.f / 8, 3.f / 16, 1.f / 4, 3.f / 8, 1.f / 2, 3.f / 4, 1.f, 1.5f, 2.f, 3.f, 4.f };
template <size_t N> inline float pick (const float (&a)[N], float k) { return a[(size_t) juce::jlimit (0, (int) N - 1, (int) std::floor (k * (N - 0.001f)))]; }
inline juce::String beatsText (float b)
{
    if (b >= 1.f) return juce::String (b, b == std::floor (b) ? 0 : 1) + (b == 1.f ? " BEAT" : " BEATS");
    const int den = juce::roundToInt (4.f / b);
    if (std::abs (b * 16.f - std::round (b * 16.f)) < 0.01f && juce::roundToInt (b * 16.f) % 3 == 0) return juce::String (juce::roundToInt (b * 16.f) / 3 * 3) + "/16";
    return "1/" + juce::String (den);
}

inline juce::String knobText (int type, int k, float v)
{
    auto db = [] (float x) { return (x >= 0 ? "+" : "") + juce::String (x, 1) + " dB"; };
    auto hz = [] (float x) { return x >= 1000.f ? juce::String (x / 1000.f, 1) + " kHz" : juce::String (juce::roundToInt (x)) + " Hz"; };
    auto pc = [] (float x) { return juce::String (juce::roundToInt (x * 100.f)) + "%"; };
    switch (type)
    {
        case filter: return k == 0 ? hz (expMap (v, 30.f, 18000.f)) : k == 1 ? juce::String (0.5f + v * 11.5f, 1) : k == 2 ? juce::String (v < 0.34f ? "LOW PASS" : v < 0.67f ? "BAND PASS" : "HIGH PASS") : db (v * 24.f);
        case eq: return k == 2 ? hz (expMap (v, 200.f, 8000.f)) : db ((v - 0.5f) * 30.f);
        case comp: return k == 0 ? db (-40.f + v * 40.f) : k == 1 ? juce::String (1.f + v * 19.f, 1) + ":1" : k == 2 ? juce::String (expMap (v, 0.1f, 100.f), 1) + " ms" : juce::String (juce::roundToInt (expMap (v, 10.f, 1000.f))) + " ms";
        case pitch: return k == 0 ? juce::String (juce::roundToInt (-24.f + v * 48.f)) + " st" : pc (v);
        case gate: return k == 0 ? beatsText (pick (gateRates, v)) : k == 1 ? juce::String (juce::jlimit (0, 4, (int) (v * 4.999f)) + 1) : pc (v);
        case delay: return k == 0 ? beatsText (pick (delayTimes, v)) : pc (v * 0.95f);
        case chorus: return k == 0 ? juce::String (expMap (v, 0.05f, 5.f), 2) + " Hz" : k == 2 ? juce::String (5.f + v * 25.f, 1) + " ms" : k == 3 ? pc (v * 1.9f - 0.95f) : pc (v);
        case phaser: return k == 0 ? juce::String (expMap (v, 0.05f, 5.f), 2) + " Hz" : k == 2 ? hz (expMap (v, 200.f, 4000.f)) : k == 3 ? pc (v * 1.8f - 0.9f) : pc (v);
        case utility: return k == 0 ? db ((v - 0.5f) * 48.f) : k == 1 ? pc (v * 2.f) : k == 2 ? (std::abs (v - 0.5f) < 0.01f ? juce::String ("C") : (v < 0.5f ? "L " : "R ") + juce::String (juce::roundToInt (std::abs (v - 0.5f) * 200.f))) : (v < 0.01f ? juce::String ("OFF") : hz (expMap (v, 40.f, 400.f)));
        default: return pc (v);
    }
}

// A small RBJ biquad, stereo
struct Bq
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
    void set (int t, double sr, double f, double q, double dB)   // 0 low shelf, 1 peak, 2 high shelf, 3 LP, 4 BP, 5 HP
    {
        const double A = std::pow (10.0, dB / 40.0), w = juce::MathConstants<double>::twoPi * juce::jlimit (10.0, sr * 0.45, f) / sr;
        const double cw = std::cos (w), sw = std::sin (w), al = sw / (2.0 * q);
        double B0, B1, B2, A0, A1, A2;
        switch (t)
        {
            case 0: { const double s = 2.0 * std::sqrt (A) * al;
                B0 = A * ((A + 1) - (A - 1) * cw + s); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - s);
                A0 = (A + 1) + (A - 1) * cw + s; A1 = -2 * ((A - 1) + (A + 1) * cw); A2 = (A + 1) + (A - 1) * cw - s; break; }
            case 2: { const double s = 2.0 * std::sqrt (A) * al;
                B0 = A * ((A + 1) + (A - 1) * cw + s); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - s);
                A0 = (A + 1) - (A - 1) * cw + s; A1 = 2 * ((A - 1) - (A + 1) * cw); A2 = (A + 1) - (A - 1) * cw - s; break; }
            case 1: B0 = 1 + al * A; B1 = -2 * cw; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * cw; A2 = 1 - al / A; break;
            case 3: B0 = (1 - cw) / 2; B1 = 1 - cw; B2 = (1 - cw) / 2; A0 = 1 + al; A1 = -2 * cw; A2 = 1 - al; break;
            case 4: B0 = al; B1 = 0; B2 = -al; A0 = 1 + al; A1 = -2 * cw; A2 = 1 - al; break;
            default: B0 = (1 + cw) / 2; B1 = -(1 + cw); B2 = (1 + cw) / 2; A0 = 1 + al; A1 = -2 * cw; A2 = 1 - al; break;
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    float run (float x, int c)
    {
        const double y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return (float) y;
    }
};

struct Device
{
    virtual ~Device() = default;
    virtual void prepare (double sr, int maxBlock) = 0;
    // k: the 4 knobs (0..1). on: the slot's on key (devices fade in / out; delay and reverb let their tails ring)
    virtual void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext& ctx) = 0;
};

// The effects the old rack has, as chain devices (their mix / send is the slot's MIX)
struct FxDistort : Device { fx::Distort d; void prepare (double sr, int) override { d.prepare (sr); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext&) override { d.process (L, R, n, on, k[0], k[1], mix); } };
struct FxPitch : Device { fx::PitchDistort d; void prepare (double sr, int) override { d.prepare (sr); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext&) override { d.process (L, R, n, on, (float) juce::roundToInt (-24.f + k[0] * 48.f), k[1], mix); } };
struct FxGate : Device { fx::Gate d; void prepare (double sr, int) override { d.prepare (sr); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext& ctx) override
    { d.process (L, R, n, on, pick (gateRates, k[0]), juce::jlimit (0, 4, (int) (k[1] * 4.999f)), k[2] * mix, ctx); } };
struct FxMelt : Device { fx::Melt d; void prepare (double sr, int) override { d.prepare (sr); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext&) override { d.process (L, R, n, on, k[0], k[1], mix); } };
struct FxFreeze : Device { fx::Freeze d; void prepare (double sr, int) override { d.prepare (sr); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext&) override { d.process (L, R, n, on, k[0], k[1], mix); } };
struct FxDelay : Device { fx::PingPong d; void prepare (double sr, int) override { d.prepare (sr); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext& ctx) override { d.process (L, R, n, on, pick (delayTimes, k[0]), k[1] * 0.95f, mix, ctx); } };
struct FxReverb : Device { fx::Reverb d; void prepare (double sr, int mb) override { d.prepare (sr, mb); }
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext&) override { d.process (L, R, n, on, k[0], k[1], mix); } };

// New devices: they work on a copy, then blend it in by MIX and the on ramp
struct Blended : Device
{
    fx::Ramp ramp; std::vector<float> wl, wr; double sr = 44100.0;
    void prepare (double s, int mb) override { sr = s; ramp.prepare (s); wl.assign ((size_t) juce::jmax (1, mb), 0.f); wr.assign ((size_t) juce::jmax (1, mb), 0.f); reset(); }
    virtual void reset() {}
    virtual void wet (float* l, float* r, int n, const float* k) = 0;
    void process (float* L, float* R, int n, bool on, const float* k, float mix, const BeatContext&) override
    {
        if (ramp.idle (on)) return;
        if ((size_t) n > wl.size()) { wl.resize ((size_t) n); wr.resize ((size_t) n); }
        std::copy (L, L + n, wl.data()); std::copy (R, R + n, wr.data());
        wet (wl.data(), wr.data(), n, k);
        for (int i = 0; i < n; ++i)
        {
            const float m = ramp.next (on) * mix;
            L[i] += (wl[(size_t) i] - L[i]) * m;
            R[i] += (wr[(size_t) i] - R[i]) * m;
        }
    }
};

struct Filter : Blended
{
    Bq f[2]; float key[4] { -1, -1, -1, -1 };
    void reset() override { for (auto& b : f) b = {}; key[0] = -1; }
    void wet (float* l, float* r, int n, const float* k) override
    {
        if (std::memcmp (key, k, sizeof (key)) != 0)
        {
            std::memcpy (key, k, sizeof (key));
            const int mode = k[2] < 0.34f ? 3 : k[2] < 0.67f ? 4 : 5;
            const double q = 0.5 + k[1] * 11.5;
            for (auto& b : f) b.set (mode, sr, expMap (k[0], 30.f, 18000.f), q * (mode == 4 ? 1.0 : 0.6), 0.0);   // 2 stages: 24 dB / oct
        }
        const float drive = juce::Decibels::decibelsToGain (k[3] * 24.f), comp = 1.f / std::sqrt (drive);
        for (int i = 0; i < n; ++i)
        {
            float a = l[i], b = r[i];
            if (k[3] > 0.01f) { a = std::tanh (a * drive) * comp; b = std::tanh (b * drive) * comp; }
            l[i] = f[1].run (f[0].run (a, 0), 0);
            r[i] = f[1].run (f[0].run (b, 1), 1);
        }
    }
};

struct Eq : Blended
{
    Bq b[3]; float key[4] { -1, -1, -1, -1 };
    void reset() override { for (auto& q : b) q = {}; key[0] = -1; }
    void wet (float* l, float* r, int n, const float* k) override
    {
        if (std::memcmp (key, k, sizeof (key)) != 0)
        {
            std::memcpy (key, k, sizeof (key));
            b[0].set (0, sr, 120.0, 0.707, (k[0] - 0.5f) * 30.f);
            b[1].set (1, sr, expMap (k[2], 200.f, 8000.f), 0.9, (k[1] - 0.5f) * 30.f);
            b[2].set (2, sr, 6000.0, 0.707, (k[3] - 0.5f) * 30.f);
        }
        for (int i = 0; i < n; ++i)
            for (auto& q : b) { l[i] = q.run (l[i], 0); r[i] = q.run (r[i], 1); }
    }
};

struct Comp : Blended
{
    float env = 0.f;
    std::atomic<float> uiGr { 0.f };
    void reset() override { env = 0.f; }
    void wet (float* l, float* r, int n, const float* k) override
    {
        const float th = -40.f + k[0] * 40.f, ratio = 1.f + k[1] * 19.f;
        const float at = (float) std::exp (-1.0 / (expMap (k[2], 0.1f, 100.f) * 0.001 * sr));
        const float rl = (float) std::exp (-1.0 / (expMap (k[3], 10.f, 1000.f) * 0.001 * sr));
        const float makeup = juce::Decibels::decibelsToGain (-th * (1.f - 1.f / ratio) * 0.5f);
        float grMax = 0.f;
        for (int i = 0; i < n; ++i)
        {
            const float pk = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            env = pk > env ? pk + (env - pk) * at : pk + (env - pk) * rl;
            const float lvl = juce::Decibels::gainToDecibels (env, -100.f);
            const float over = lvl - th;
            const float gr = over > 0.f ? over * (1.f - 1.f / ratio) : 0.f;
            grMax = juce::jmax (grMax, gr);
            const float g = juce::Decibels::decibelsToGain (-gr) * makeup;
            l[i] *= g; r[i] *= g;
        }
        uiGr.store (grMax);
    }
};

struct Chorus : Blended
{
    juce::dsp::Chorus<float> c;
    void prepare (double s, int mb) override { Blended::prepare (s, mb); c.prepare ({ s, (juce::uint32) juce::jmax (1, mb), 2 }); c.setMix (1.f); }
    void reset() override { c.reset(); }
    void wet (float* l, float* r, int n, const float* k) override
    {
        c.setRate (expMap (k[0], 0.05f, 5.f)); c.setDepth (k[1]); c.setCentreDelay (5.f + k[2] * 25.f); c.setFeedback (k[3] * 1.9f - 0.95f);
        float* ch[] { l, r };
        juce::dsp::AudioBlock<float> b (ch, 2, (size_t) n);
        c.process (juce::dsp::ProcessContextReplacing<float> (b));
    }
};

struct Phaser : Blended
{
    juce::dsp::Phaser<float> p;
    void prepare (double s, int mb) override { Blended::prepare (s, mb); p.prepare ({ s, (juce::uint32) juce::jmax (1, mb), 2 }); p.setMix (1.f); }
    void reset() override { p.reset(); }
    void wet (float* l, float* r, int n, const float* k) override
    {
        p.setRate (expMap (k[0], 0.05f, 5.f)); p.setDepth (k[1]); p.setCentreFrequency (expMap (k[2], 200.f, 4000.f)); p.setFeedback (k[3] * 1.8f - 0.9f);
        float* ch[] { l, r };
        juce::dsp::AudioBlock<float> b (ch, 2, (size_t) n);
        p.process (juce::dsp::ProcessContextReplacing<float> (b));
    }
};

struct Utility : Blended
{
    Bq lpM, hpS[2]; float bassKey = -1.f;
    void reset() override { lpM = {}; hpS[0] = hpS[1] = {}; bassKey = -1.f; }
    void wet (float* l, float* r, int n, const float* k) override
    {
        const float g = juce::Decibels::decibelsToGain ((k[0] - 0.5f) * 48.f), width = k[1] * 2.f;
        const float pan = (k[2] - 0.5f) * 2.f, gl = pan > 0.f ? 1.f - pan : 1.f, gr = pan < 0.f ? 1.f + pan : 1.f;
        const bool bassMono = k[3] > 0.01f;
        if (bassMono && k[3] != bassKey) { bassKey = k[3]; const double f = expMap (k[3], 40.f, 400.f); hpS[0].set (5, sr, f, 0.707, 0); hpS[1].set (5, sr, f, 0.707, 0); }
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]);
            float s = 0.5f * (l[i] - r[i]) * width;
            if (bassMono) s = hpS[1].run (hpS[0].run (s, 0), 0);   // the side keeps only what is over the cut: the bass is mono
            l[i] = (m + s) * g * gl;
            r[i] = (m - s) * g * gr;
        }
    }
};

inline std::unique_ptr<Device> make (int type)
{
    switch (type)
    {
        case filter: return std::make_unique<Filter>();
        case eq: return std::make_unique<Eq>();
        case comp: return std::make_unique<Comp>();
        case distort: return std::make_unique<FxDistort>();
        case pitch: return std::make_unique<FxPitch>();
        case gate: return std::make_unique<FxGate>();
        case melt: return std::make_unique<FxMelt>();
        case freeze: return std::make_unique<FxFreeze>();
        case delay: return std::make_unique<FxDelay>();
        case reverb: return std::make_unique<FxReverb>();
        case chorus: return std::make_unique<Chorus>();
        case phaser: return std::make_unique<Phaser>();
        case utility: return std::make_unique<Utility>();
        default: return nullptr;
    }
}

struct Slot { int type = -1; std::unique_ptr<Device> dev; };

struct Rack
{
    Slot slots[numBuses][numSlots];
    juce::SpinLock lock[numBuses];
    std::atomic<int> used[numBuses] {};             // how many slots hold a device (0 = the bus skips the rack)
    std::atomic<float>* pOn[numBuses][numSlots] {}, *pMix[numBuses][numSlots] {}, *pK[numBuses][numSlots][numKnobs] {};
    std::atomic<float> uiLevel[numBuses][numSlots] {};   // how much each device changes the sound (0..1), for the lamps
    double sr = 44100.0; int maxBlock = 512;
    std::vector<float> dryL, dryR;

    void bind (juce::AudioProcessorValueTreeState& s)
    {
        for (int b = 0; b < numBuses; ++b)
            for (int q = 0; q < numSlots; ++q)
            {
                pOn[b][q] = s.getRawParameterValue (id (b, q, "on"));
                pMix[b][q] = s.getRawParameterValue (id (b, q, "mix"));
                for (int k = 0; k < numKnobs; ++k) pK[b][q][k] = s.getRawParameterValue (id (b, q, ("k" + juce::String (k + 1)).toRawUTF8()));
            }
    }
    // (audio stopped) every device to the new rate
    void prepare (double s, int mb)
    {
        sr = s; maxBlock = mb;
        dryL.assign ((size_t) juce::jmax (1, mb), 0.f); dryR.assign ((size_t) juce::jmax (1, mb), 0.f);
        for (int b = 0; b < numBuses; ++b)
        {
            const juce::SpinLock::ScopedLockType sl (lock[b]);
            for (auto& q : slots[b]) if (q.dev) q.dev->prepare (s, mb);
        }
    }
    // message thread: put a new device (type -1 = empty) in a slot. The old one is freed here, after the swap.
    void set (int b, int q, int type)
    {
        std::unique_ptr<Device> d = make (type);
        if (d) d->prepare (sr, maxBlock);
        {
            const juce::SpinLock::ScopedLockType sl (lock[b]);
            std::swap (slots[b][q].dev, d);
            slots[b][q].type = slots[b][q].dev ? type : -1;
            int u = 0; for (auto& s : slots[b]) u += s.dev ? 1 : 0;
            used[b].store (u);
        }
    }
    // message thread: move a slot to another place in the chain (the devices keep their state)
    void move (int b, int from, int to)
    {
        const juce::SpinLock::ScopedLockType sl (lock[b]);
        if (from < to) std::rotate (&slots[b][from], &slots[b][from + 1], &slots[b][to + 1]);
        else if (to < from) std::rotate (&slots[b][to], &slots[b][from], &slots[b][from + 1]);
    }
    int typeAt (int b, int q) const { return slots[b][q].type; }

    // audio thread: run the bus's chain on a stereo buffer
    void process (int b, float* L, float* R, int n, const BeatContext& ctx)
    {
        if (used[b].load() == 0) return;
        const juce::SpinLock::ScopedTryLockType sl (lock[b]);
        if (! sl.isLocked()) return;
        if ((size_t) n > dryL.size()) return;
        for (int q = 0; q < numSlots; ++q)
        {
            auto& s = slots[b][q];
            if (! s.dev) continue;
            float k[numKnobs];
            for (int i = 0; i < numKnobs; ++i) k[i] = pK[b][q][i]->load();
            std::copy (L, L + n, dryL.data()); std::copy (R, R + n, dryR.data());
            s.dev->process (L, R, n, pOn[b][q]->load() > 0.5f, k, pMix[b][q]->load(), ctx);
            double dIn = 0.0, dDiff = 0.0;
            for (int i = 0; i < n; i += 4)
            {
                dIn += dryL[(size_t) i] * dryL[(size_t) i] + dryR[(size_t) i] * dryR[(size_t) i];
                const float a = L[i] - dryL[(size_t) i], c = R[i] - dryR[(size_t) i];
                dDiff += a * a + c * c;
            }
            const float x = (float) juce::jlimit (0.0, 1.0, std::sqrt (std::sqrt (dDiff / (n / 4 + 1)) / juce::jmax (0.03, std::sqrt (dIn / (n / 4 + 1)))));
            const float o = uiLevel[b][q].load();
            uiLevel[b][q].store (o + (x - o) * (x > o ? 0.5f : 0.1f));
        }
    }
};
} // namespace rk
