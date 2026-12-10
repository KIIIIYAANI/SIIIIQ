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
// buses: 0 = MAIN, 1..4 = DECK 1-4, then 4 KIT buses per deck (KIT A-D: kit ranks and slices are sent to them)
constexpr int numDeckBuses = 5, kitBusesPerDeck = 4, numBuses = numDeckBuses + 4 * kitBusesPerDeck, numSlots = 8, numKnobs = 4;
inline int kitBus (int deck, int k) { return numDeckBuses + deck * kitBusesPerDeck + k; }
inline int deckOfBus (int b) { return b <= 0 ? -1 : b < numDeckBuses ? b - 1 : (b - numDeckBuses) / kitBusesPerDeck; }
inline int kitOfBus (int b) { return b < numDeckBuses ? -1 : (b - numDeckBuses) % kitBusesPerDeck; }
enum Type { filter = 0, eq, comp, distort, pitch, gate, melt, freeze, delay, reverb, chorus, phaser, utility, ott, saturate, numTypes };
// DISTORT types (knob 3). TUBE is the old DISTORT
inline const char* distTypes[] { "TUBE", "TAPE", "FOLD", "CLIP", "FUZZ", "RECTIFY", "CRUSH" };
constexpr int numDistTypes = 7;
inline const char* satTypes[] { "TAPE", "TUBE", "TRANSISTOR" };
constexpr int numSatTypes = 3;

struct TypeInfo { const char* name; const char* knob[numKnobs]; float def[numKnobs]; float mix; unsigned colour; };
inline const TypeInfo types[numTypes] {
    { "FILTER",     { "CUTOFF", "RESO", "MODE", "DRIVE" },   { 0.75f, 0.2f, 0.f, 0.f },    1.f,   0xff4fc3f7 },
    { "EQ",         { "LOW", "MID", "FREQ", "HIGH" },        { 0.5f, 0.5f, 0.5f, 0.5f },   1.f,   0xff81c784 },
    { "COMPRESSOR", { "THRESH", "RATIO", "ATTACK", "RELEASE" }, { 0.6f, 0.3f, 0.3f, 0.4f }, 1.f,  0xffffd54f },
    { "DISTORT",    { "DRIVE", "CRUSH", "TYPE", "TONE" },    { 0.5f, 0.f, 0.f, 0.f },      1.f,   0xffff7043 },
    { "PITCH",      { "SEMIS", "JITTER", "", "" },           { 0.396f, 0.3f, 0.f, 0.f },   1.f,   0xffba68c8 },
    { "GATE",       { "RATE", "PATTERN", "DEPTH", "" },      { 0.5f, 0.25f, 1.f, 0.f },    1.f,   0xff4db6ac },
    { "MELT",       { "AMOUNT", "WOBBLE", "", "" },          { 0.5f, 0.4f, 0.f, 0.f },     1.f,   0xfff06292 },
    { "FREEZE",     { "SIZE", "JITTER", "", "" },            { 0.4f, 0.3f, 0.f, 0.f },     1.f,   0xff90caf9 },
    { "DELAY",      { "TIME", "FEEDBACK", "", "" },          { 0.6f, 0.5f, 0.f, 0.f },     0.4f,  0xff7986cb },
    { "REVERB",     { "SIZE", "DAMP", "", "" },              { 0.7f, 0.4f, 0.f, 0.f },     0.35f, 0xff9575cd },
    { "CHORUS",     { "RATE", "DEPTH", "DELAY", "FEEDBACK" }, { 0.3f, 0.4f, 0.3f, 0.5f },  0.5f,  0xffaed581 },
    { "PHASER",     { "RATE", "DEPTH", "CENTRE", "FEEDBACK" }, { 0.3f, 0.6f, 0.4f, 0.6f }, 0.6f,  0xffffb74d },
    { "UTILITY",    { "GAIN", "WIDTH", "PAN", "BASS MONO" }, { 0.5f, 0.5f, 0.5f, 0.f },    1.f,   0xffb0bec5 },
    { "OTT",        { "DEPTH", "TIME", "UPWARD", "DOWNWARD" }, { 0.6f, 0.4f, 0.6f, 0.6f }, 1.f,   0xffc6ff00 },
    { "SATURATE",   { "DRIVE", "TYPE", "TONE", "FILTER" },   { 0.4f, 0.f, 0.5f, 0.5f },    1.f,   0xffffab40 },
};

// which of the plate visuals a device drives (the old FX row's order: 0 pitch, 1 distort, 2 gate, 3 melt, 4 freeze, 5 delay, 6 reverb)
inline int visOf (int type)
{
    switch (type)
    {
        case pitch: return 0;
        case distort: case saturate: case ott: return 1;
        case gate: return 2;
        case melt: case chorus: case phaser: return 3;
        case freeze: return 4;
        case delay: return 5;
        case reverb: return 6;
        default: return -1;
    }
}

inline juce::String id (int bus, int slot, const char* what) { return "rk" + juce::String (bus) + "_" + juce::String (slot) + "_" + what; }
inline juce::String kitLetter (int k) { return juce::String::charToString ((juce::juce_wchar) ('A' + k)); }
inline juce::String busName (int b)
{
    if (b == 0) return "MAIN";
    if (b < numDeckBuses) return "DECK " + juce::String (b);
    return "D" + juce::String (deckOfBus (b) + 1) + " KIT " + kitLetter (kitOfBus (b));
}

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
        case distort: return k == 0 ? pc (v) : k == 1 ? (v < 0.001f ? juce::String ("OFF") : pc (v)) : k == 2 ? juce::String (distTypes[juce::jlimit (0, numDistTypes - 1, (int) (v * (numDistTypes - 0.001f)))])
                                                       : (v < 0.01f ? juce::String ("OPEN") : hz (expMap (1.f - v, 600.f, 18000.f)));
        case ott: return k == 1 ? juce::String (expMap (v, 0.5f, 30.f), 1) + " ms" : pc (v);
        case saturate: return k == 1 ? juce::String (satTypes[juce::jlimit (0, numSatTypes - 1, (int) (v * (numSatTypes - 0.001f)))])
                            : k == 2 ? (std::abs (v - 0.5f) < 0.01f ? juce::String ("FLAT") : (v < 0.5f ? "DARK " : "BRIGHT ") + juce::String (juce::roundToInt (std::abs (v - 0.5f) * 200.f)))
                            : k == 3 ? (std::abs (v - 0.5f) < 0.02f ? juce::String ("OFF") : v < 0.5f ? "LP " + hz (expMap (v / 0.48f, 150.f, 20000.f)) : "HP " + hz (expMap ((v - 0.52f) / 0.48f, 20.f, 8000.f)))
                            : pc (v);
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


// DISTORT: 7 kinds of distortion (TYPE), then CRUSH (bit and rate reduction, on any type) and TONE (a low-pass after it).
// TUBE is the old DISTORT (warm, a little uneven = even harmonics)
struct Distort : Blended
{
    Bq tone[2]; float toneKey = -1.f; float holdL = 0, holdR = 0; double holdCount = 0;
    void reset() override { tone[0] = tone[1] = {}; toneKey = -1.f; holdL = holdR = 0.f; holdCount = 0; }
    static float shape (int type, float x, float drive)
    {
        switch (type)
        {
            case 0: { const float g = 1.f + drive * drive * 40.f; return (std::tanh (x * g + 0.1f * drive) - std::tanh (0.1f * drive)) / std::tanh (juce::jmin (g, 3.f)); }   // TUBE
            case 1: { const float g = 1.f + drive * 12.f, y = x * g; return y / (1.f + std::abs (y)) * (1.f + 0.6f * drive); }                                 // TAPE: soft, round
            case 2: { const float g = 1.f + drive * 9.f; return std::sin (x * g * 1.5707963f) * 0.9f; }                                                         // FOLD: the wave folds back
            case 3: { const float g = 1.f + drive * drive * 60.f; return juce::jlimit (-0.8f, 0.8f, x * g); }                                                 // CLIP: hard edge
            case 4: { const float g = 1.f + drive * 80.f; const float y = std::tanh (x * g); return (y > 0.f ? y : y * 0.35f) * 0.9f; }                       // FUZZ: square-ish, one side
            case 5: { const float g = 1.f + drive * 6.f; const float y = std::tanh (x * g); return (std::abs (y) * 2.f - 0.6f) * (0.4f + 0.6f * drive) + y * (1.f - drive) * 0.6f; }   // RECTIFY: octave up
            default: return x * (1.f + drive);                                                                                                               // CRUSH: only the bits
        }
    }
    void wet (float* l, float* r, int n, const float* k) override
    {
        const int type = juce::jlimit (0, numDistTypes - 1, (int) (k[2] * (numDistTypes - 0.001f)));
        const float drive = k[0], crush = type == numDistTypes - 1 ? juce::jmax (k[1], 0.25f + 0.75f * drive) : k[1];
        const float bits = 16.f - crush * 13.f, q = std::pow (2.f, bits - 1.f);
        const double holdLen = 1.0 + crush * crush * 30.0;
        const bool toneOn = k[3] > 0.01f;
        if (toneOn && k[3] != toneKey) { toneKey = k[3]; const double f = expMap (1.f - k[3], 600.f, 18000.f); tone[0].set (3, sr, f, 0.707, 0); tone[1].set (3, sr, f, 0.707, 0); }
        for (int i = 0; i < n; ++i)
        {
            if (crush > 0.001f && ++holdCount >= holdLen) { holdCount -= holdLen; holdL = l[i]; holdR = r[i]; }
            float a = crush > 0.001f ? holdL : l[i], b = crush > 0.001f ? holdR : r[i];
            a = shape (type, a, drive); b = shape (type, b, drive);
            if (crush > 0.001f) { a = std::round (a * q) / q; b = std::round (b * q) / q; }
            if (toneOn) { a = tone[0].run (a, 0); b = tone[0].run (b, 1); a = tone[1].run (a, 0); b = tone[1].run (b, 1); }
            l[i] = a; r[i] = b;
        }
    }
};

// OTT: 3 bands (under 120 Hz, 120 Hz - 2.5 kHz, over 2.5 kHz), each squashed down when loud (DOWNWARD) and lifted
// when quiet (UPWARD), so quiet detail comes up and peaks go down. DEPTH = how much of both; TIME = attack (release x 12)
struct Ott : Blended
{
    struct LR { juce::dsp::LinkwitzRileyFilter<float> lp, hp; };
    LR x1, x2, apLow;
    float env[3] {};
    std::atomic<float> uiGr[3] {};   // dB now per band (+ = lifted, - = squashed)
    void prepare (double s, int mb) override
    {
        Blended::prepare (s, mb);
        juce::dsp::ProcessSpec spec { s, (juce::uint32) juce::jmax (1, mb), 2 };
        for (auto* f : { &x1, &x2, &apLow })
        {
            f->lp.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);  f->lp.prepare (spec);
            f->hp.setType (juce::dsp::LinkwitzRileyFilterType::highpass); f->hp.prepare (spec);
        }
        x1.lp.setCutoffFrequency (120.f); x1.hp.setCutoffFrequency (120.f);
        for (auto* f : { &x2, &apLow }) { f->lp.setCutoffFrequency (2500.f); f->hp.setCutoffFrequency (2500.f); }
    }
    void reset() override { for (auto* f : { &x1, &x2, &apLow }) { f->lp.reset(); f->hp.reset(); } for (auto& e : env) e = 0.f; }
    void wet (float* l, float* r, int n, const float* k) override
    {
        const float depth = k[0], up = k[2], down = k[3];
        const float atkMs = expMap (k[1], 0.5f, 30.f);
        const float atk = (float) std::exp (-1.0 / (atkMs * 0.001 * sr)), rel = (float) std::exp (-1.0 / (atkMs * 12.f * 0.001 * sr));
        const float thr[3] { -22.f, -20.f, -26.f };
        const float ratioD = 1.f + 30.f * down, ratioU = 1.f + 3.f * up, maxUp = 24.f * up;
        float grNow[3] {};
        for (int i = 0; i < n; ++i)
        {
            float x[2] { l[i], r[i] }, b[3][2];
            for (int c = 0; c < 2; ++c)
            {
                float lo = x1.lp.processSample (c, x[c]), rest = x1.hp.processSample (c, x[c]);
                lo = apLow.lp.processSample (c, lo) + apLow.hp.processSample (c, lo);
                b[0][c] = lo; b[1][c] = x2.lp.processSample (c, rest); b[2][c] = x2.hp.processSample (c, rest);
            }
            float yl = 0.f, yr = 0.f;
            for (int q = 0; q < 3; ++q)
            {
                const float pk = juce::jmax (std::abs (b[q][0]), std::abs (b[q][1]));
                env[q] = pk > env[q] ? pk + (env[q] - pk) * atk : pk + (env[q] - pk) * rel;
                const float db = juce::Decibels::gainToDecibels (env[q] + 1.0e-9f);
                float g = 0.f;
                if (db > thr[q]) g = -(db - thr[q]) * (1.f - 1.f / ratioD);
                else if (db > -70.f)
                {
                    const float floorK = juce::jlimit (0.f, 1.f, (db + 70.f) / 20.f);   // no lift for near-silence (no hiss pumping up)
                    g = juce::jmin (maxUp, (thr[q] - db) * (1.f - 1.f / ratioU)) * floorK;
                }
                g = g * depth + depth * (3.f * up + 7.f * down);   // make-up: the squashed level comes back up
                grNow[q] = g;
                const float gl = juce::Decibels::decibelsToGain (g);
                yl += b[q][0] * gl; yr += b[q][1] * gl;
            }
            l[i] = yl; r[i] = yr;
        }
        for (int q = 0; q < 3; ++q) uiGr[q].store (grNow[q]);
    }
};

// SATURATE: warm drive with three characters (TAPE / TUBE / TRANSISTOR), the level kept about the same (auto gain),
// then TONE (a tilt: darker or brighter) and FILTER (a DJ filter: left = low-pass, right = high-pass, centre = off)
struct Saturate : Blended
{
    Bq tilt[2], flt[2]; float tiltKey = -1.f, fltKey = -1.f, autoG = 1.f;
    void reset() override { tilt[0] = tilt[1] = flt[0] = flt[1] = {}; tiltKey = fltKey = -1.f; autoG = 1.f; }
    void wet (float* l, float* r, int n, const float* k) override
    {
        const int type = juce::jlimit (0, numSatTypes - 1, (int) (k[1] * (numSatTypes - 0.001f)));
        const float g = 1.f + k[0] * k[0] * 24.f;
        if (k[2] != tiltKey)
        {
            tiltKey = k[2];
            const double t = (k[2] - 0.5f) * 14.0;
            tilt[0].set (0, sr, 400.0, 0.707, -t);   // low shelf down when brighter
            tilt[1].set (2, sr, 2500.0, 0.707, t);   // high shelf up
        }
        const bool fOn = std::abs (k[3] - 0.5f) >= 0.02f;
        if (fOn && k[3] != fltKey)
        {
            fltKey = k[3];
            const bool lp = k[3] < 0.5f;
            const double f = lp ? expMap (k[3] / 0.48f, 150.f, 20000.f) : expMap ((k[3] - 0.52f) / 0.48f, 20.f, 8000.f);
            for (auto& b : flt) b.set (lp ? 3 : 5, sr, f, 0.9, 0.0);
        }
        double pin = 0.0, pout = 0.0;
        for (int i = 0; i < n; ++i)
        {
            float a = l[i], b = r[i];
            pin += a * a + b * b;
            auto sat = [type, g] (float x)
            {
                const float y = x * g;
                switch (type)
                {
                    case 0: return std::tanh (y) * 0.9f + 0.1f * y / (1.f + y * y);                                  // TAPE: soft, gentle top
                    case 1: return std::tanh (y + 0.25f) - std::tanh (0.25f);                                        // TUBE: even harmonics
                    default: return y / std::sqrt (1.f + y * y);                                                     // TRANSISTOR: firmer edge
                }
            };
            a = sat (a); b = sat (b);
            if (std::abs (k[2] - 0.5f) > 0.005f) { a = tilt[1].run (tilt[0].run (a, 0), 0); b = tilt[1].run (tilt[0].run (b, 1), 1); }
            a *= autoG; b *= autoG;
            pout += a * a + b * b;
            if (fOn) { a = flt[0].run (a, 0); b = flt[0].run (b, 1); a = flt[1].run (a, 0); b = flt[1].run (b, 1); }
            l[i] = a; r[i] = b;
        }
        if (pin > 1.0e-7 && pout > 1.0e-9)
        {
            const float want = juce::jlimit (0.1f, 2.f, (float) std::sqrt (pin / (pout / (autoG * autoG))));
            autoG += (want - autoG) * 0.15f;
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
        case distort: return std::make_unique<Distort>();
        case pitch: return std::make_unique<FxPitch>();
        case gate: return std::make_unique<FxGate>();
        case melt: return std::make_unique<FxMelt>();
        case freeze: return std::make_unique<FxFreeze>();
        case delay: return std::make_unique<FxDelay>();
        case reverb: return std::make_unique<FxReverb>();
        case chorus: return std::make_unique<Chorus>();
        case phaser: return std::make_unique<Phaser>();
        case utility: return std::make_unique<Utility>();
        case ott: return std::make_unique<Ott>();
        case saturate: return std::make_unique<Saturate>();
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

    // LIVE VIEW: the bus the FX RACK shows (set by the UI; -1 = none) keeps, for each of its slots, the sound before
    // (in) and after (out) the device: a wide view (min / max per block, ~1 s) and a close view (the raw samples)
    struct Scope
    {
        static constexpr int envN = 256, envDec = 192, rawN = 2048;
        std::atomic<float> inLo[envN] {}, inHi[envN] {}, outLo[envN] {}, outHi[envN] {}, rawIn[rawN] {}, rawOut[rawN] {};
        std::atomic<int> envW { 0 }, rawW { 0 };
        float aInLo = 0.f, aInHi = 0.f, aOutLo = 0.f, aOutHi = 0.f; int cnt = 0;   // (audio thread only)
        void push (const float* dl, const float* dr, const float* wl, const float* wr, int n)
        {
            int ew = envW.load (std::memory_order_relaxed), rw = rawW.load (std::memory_order_relaxed);
            for (int i = 0; i < n; ++i)
            {
                const float a = 0.5f * (dl[i] + dr[i]), b = 0.5f * (wl[i] + wr[i]);
                rawIn[rw].store (a, std::memory_order_relaxed); rawOut[rw].store (b, std::memory_order_relaxed);
                rw = (rw + 1) % rawN;
                if (cnt == 0) { aInLo = aInHi = a; aOutLo = aOutHi = b; }
                else { aInLo = std::min (aInLo, a); aInHi = std::max (aInHi, a); aOutLo = std::min (aOutLo, b); aOutHi = std::max (aOutHi, b); }
                if (++cnt >= envDec)
                {
                    inLo[ew].store (aInLo, std::memory_order_relaxed); inHi[ew].store (aInHi, std::memory_order_relaxed);
                    outLo[ew].store (aOutLo, std::memory_order_relaxed); outHi[ew].store (aOutHi, std::memory_order_relaxed);
                    ew = (ew + 1) % envN; cnt = 0;
                }
            }
            envW.store (ew, std::memory_order_release); rawW.store (rw, std::memory_order_release);
        }
    };
    Scope scopes[numSlots];
    std::atomic<int> scopeBus { -1 };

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
            if (b == scopeBus.load (std::memory_order_relaxed)) scopes[q].push (dryL.data(), dryR.data(), L, R, n);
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
