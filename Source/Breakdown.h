#pragma once
#include "Deck.h"

// Breakdown: a track is taken apart into labelled hits (kick, snare, hat, cymbal, perc, fills, breaks, bass
// notes, music notes, vocal phrases), using the stems when they're there (the mix otherwise). Each row gets its
// own step lane on the master grid, a short chain (attack / sustain, pitch, low / mid / high EQ, volume),
// mute / solo, and can be rendered to a WAV (drag-out). The default pattern is the groove the track itself plays.
namespace bd
{
// Rows run low to high by the frequency band each one lives in; the broadband rows (whole phrases / one-offs) last
enum Row { sub = 0, kick, midb, bass, snare, clap, perc, hat, cym, notes, uniq, vox, adlib, fill, brk, numRows };
// Two rank groups that can play different patterns: 0 = DRUMS (SUB BASS .. CYMBAL), 1 = MUSIC (MELODY .. BREAK)
constexpr int numGroups = 2;
inline int groupOf (int row) { return row >= 9 ? 1 : 0; }
inline const char* rowNames[] { "SUB BASS", "KICK", "MID BASS", "BASSLINE", "SNARE", "CLAP", "PERC", "HAT", "CYMBAL",
                                "MELODY", "UNIQUE", "VOX", "ADLIB", "FILL", "BREAK" };
// each row's band (Hz; 0 = open). It picks which sounds belong in the row and, with BANDS on, filters how the row
// plays (24 dB/oct), so every row is its own layer of the track
struct RowBand { float hp, lp; };
inline const RowBand rowBand[numRows] { { 0.f, 80.f },      // SUB BASS: the prominent stuff under 80 Hz
                                         { 30.f, 8000.f },   // KICK: low end + punch + beater click
                                         { 60.f, 4000.f },   // MID BASS: body over the sub, its growl (200 Hz - 1 kHz+) and the pluck on top
                                         { 30.f, 6000.f },   // BASSLINE: the whole bass part, pluck and growl too
                                         { 150.f, 0.f },     // SNARE: body + crack
                                         { 400.f, 0.f },     // CLAP: no body, all crack
                                         { 200.f, 8000.f },  // PERC
                                         { 5000.f, 0.f },    // HAT
                                         { 3000.f, 0.f },    // CYMBAL
                                         { 250.f, 0.f },     // MELODY: above the bass
                                         { 0.f, 0.f },       // UNIQUE: open
                                         { 120.f, 0.f },     // VOX
                                         { 150.f, 0.f },     // ADLIB
                                         { 0.f, 0.f }, { 0.f, 0.f } };   // FILL, BREAK: open
// BAND RANGE (per rank): how wide the band plays. -1 = tighter (1/2 octave in from each side), 0 = as set above,
// 1..4 = wider by 1/2, 1, 2, 3 octaves each side, 5 = open (no band filter). Only the sound changes: which hits go in the
// rank is still picked with the band above
inline constexpr int bandRangeMin = -1, bandRangeMax = 5;
inline RowBand bandFor (int row, int range)
{
    const auto b = rowBand[row];
    if (range >= bandRangeMax) return { 0.f, 0.f };
    static constexpr float oct[] { -0.5f, 0.f, 0.5f, 1.f, 2.f, 3.f };
    const float k = std::pow (2.f, oct[juce::jlimit (0, 5, range + 1)]);
    RowBand o { b.hp > 0.f ? b.hp / k : 0.f, b.lp > 0.f ? b.lp * k : 0.f };
    if (o.hp > 0.f && o.hp < 12.f) o.hp = 0.f;        // under 12 Hz: open at the bottom
    if (o.lp > 18000.f) o.lp = 0.f;                    // past 18 kHz: open at the top
    if (o.hp > 0.f && o.lp > 0.f && o.lp < o.hp * 1.5f) o.lp = o.hp * 1.5f;   // never cross over
    return o;
}
inline const char* bandRangeName (int range)
{
    static const char* n[] { "Tight (1/2 oct in)", "Normal", "Wide +1/2 oct", "Wider +1 oct", "Very wide +2 oct", "Huge +3 oct", "Open (no band)" };
    return n[juce::jlimit (0, 6, range + 1)];
}
inline bool isDrumRow (int r) { return r == kick || r == snare || r == clap || r == hat || r == cym || r == perc; }
inline bool isTonalRow (int r) { return r == sub || r == midb || r == bass || r == notes; }
// older sessions: saved row -> row now (v1: 10 rows, v2: 13 rows, v3: 14 rows, v4: 15 rows in the old order)
inline const int rowMapV1[] { kick, snare, hat, cym, perc, fill, brk, bass, notes, vox };
inline const int rowMapV2[] { kick, snare, hat, cym, perc, fill, brk, sub, midb, notes, vox, adlib, uniq };
inline const int rowMapV3[] { kick, snare, hat, cym, perc, fill, brk, bass, sub, midb, notes, vox, adlib, uniq };
inline const int rowMapV4[] { sub, kick, midb, bass, snare, clap, perc, notes, vox, adlib, hat, cym, uniq, fill, brk };
constexpr int numPats = 4;                            // patterns A-D per kit
constexpr int numPads = 9;                            // 3 x 3 pad mode (one bank)
constexpr int numPadBanks = 4, numPadSlots = numPads * numPadBanks;   // banks 5 6 7 8: drums, perc, melody, bass
inline const char* padBankNames[numPadBanks] { "DRUMS", "PERC", "MELODY", "BASS" };
// pad SLICE LEN: how long a pad hit plays (Full = the slice as cut and the rank's SUS)
constexpr int numPadLens = 7;
inline const char* padLenNames[numPadLens] { "Full", "1 Bar", "1/2", "1/4", "1/8", "1/16", "1/32" };
inline const double padLenBeats[numPadLens] { 0.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
constexpr int defVel = 100;
inline const int lenBars[] { 1, 2, 4, 8, 16, 32 };
// SUS (0..1): the tail. 0 = a sharp stab, up to 0.5 the tail is shortened (it fades), 0.5 = the slice as cut,
// above 0.5 the note is held from 1/16 up to 4 bars (it plays on through the stem past the slice end)
constexpr float susNatural = 0.5f;
juce::String susText (float v);
// ATK (-1..1): left fades the hit in (up to ~300 ms), right punches the transient (up to +12 dB)
// row delay times, in 1/16 steps
constexpr int numDlyTimes = 6;
inline const int dlySteps[] { 1, 2, 3, 4, 6, 8 };
inline const char* dlyNames[] { "1/16", "1/8", "3/16", "1/4", "3/8", "1/2" };
// note repeat rates, in 1/32 steps
inline const int nrRate32[] { 8, 4, 2, 1 };
inline const char* nrNames[] { "1/4", "1/8", "1/16", "1/32" };
constexpr int maxHits = 16;
constexpr int stepsPerBar = 16;                       // 1/16 steps
constexpr int maxSteps = 32 * stepsPerBar;            // 32 bars
constexpr int grooveSteps = 4 * stepsPerBar;          // the track's own groove: its busiest 4 bars

// TAKE LANES: a slice built from takes. Every take is the same length (len) at its own place in the track (starts).
// Each stem lane (VOCALS, DRUMS, BASS, MUSIC) is cut into cells; each cell plays one take (pick: take index, -1 = mute).
// The comp is what the slice plays (its mixBuf), at the STEMS levels
struct Takes
{
    static constexpr int maxTakes = 6, numLanes = 4;
    double len = 0.0;                    // source samples
    int cells = 16;
    std::vector<double> starts;
    std::vector<int8_t> pick[numLanes];  // cells entries each
    bool on() const { return ! starts.empty() && len > 0.0; }
    void setCells (int n)                // keeps the picks (each new cell takes the old cell under its middle)
    {
        n = juce::jlimit (1, 64, n);
        for (auto& p : pick)
        {
            std::vector<int8_t> o (p);
            p.assign ((size_t) n, 0);
            for (int c = 0; c < n; ++c) p[(size_t) c] = o.empty() ? 0 : o[(size_t) juce::jlimit (0, (int) o.size() - 1, (int) ((c + 0.5) * (double) o.size() / n))];
        }
        cells = n;
    }
    void removeTake (int t)
    {
        if (t < 0 || t >= (int) starts.size()) return;
        starts.erase (starts.begin() + t);
        for (auto& p : pick) for (auto& x : p) x = (int8_t) (x == t ? (starts.empty() ? -1 : 0) : (x > t ? x - 1 : x));
    }
};
juce::String takesToString (const Takes&);           // "T<len>/<cells>/<start,start..>/<lane>/<lane>/<lane>/<lane>"; lanes: a..f = take, - = mute
bool takesFromString (const juce::String&, Takes&);

struct Hit
{
    double start = 0.0, len = 0.0;   // source samples
    float level = 0.f, hz = 0.f;
    juce::String name;
    double cutStart = -1.0;          // SLICE EDIT: where the analysis cut it (-1 = not moved)
    double cutLen = -1.0;            // SLICE EDIT: the length the analysis gave it (-1 = not changed)
    // SLICE EDIT band: the frequencies this slice plays, centre Hz +/- radius octaves (bandC 0 = the rank's band)
    float bandC = 0.f, bandW = 1.f;
    // SLICE EDIT stems: how much of each stem plays in this slice (VOCALS, DRUMS, BASS, MUSIC; 0..2). -1 = not set: the
    // slice plays from its rank's own source. When set, mixBuf holds that mix around the slice (from mixOff, source samples)
    float stemMix[4] { -1.f, -1.f, -1.f, -1.f };
    std::shared_ptr<const juce::AudioBuffer<float>> mixBuf;
    double mixOff = 0.0;
    bool mixed() const { return stemMix[0] >= 0.f; }
    Takes takes;                     // TAKE LANES (off = no takes)
    bool edited() const { return cutStart >= 0.0 || cutLen >= 0.0 || bandC > 0.f || mixed() || takes.on(); }
    RowBand ownBand() const { if (bandC <= 0.f) return { -1.f, -1.f }; const float k = std::pow (2.f, juce::jmax (0.05f, bandW)); return { juce::jmax (10.f, bandC / k), juce::jmin (20000.f, bandC * k) }; }
};

constexpr int kitBassSrc = 100, kitOtherSrc = 101, kitOwnBassSrc = 102;   // stemOf: the splitter's full-range bass / the rest without the bass
struct KitData
{
    std::shared_ptr<SampleData> src;            // keeps the audio (and stems) alive
    bool fromStems = false;
    bool usedKitStems = false;   // the full-range bass / other stems shaped this cut (the session keeps it)
    int cutVersion = 3;          // which way it was cut (see analyse)
    std::vector<Hit> rows[numRows];
    int stemOf[numRows] {};                     // -1 = the full mix
    int8_t groove[numRows][grooveSteps] {};     // hit index + 1 per step, 0 = rest
    const juce::AudioBuffer<float>& bufferFor (int row) const
    {
        return bufferOf (stemOf[row]);
    }
    const juce::AudioBuffer<float>& bufferOf (int s) const
    {
        if (! fromStems || s < 0) return src->buffer;
        return s == kitBassSrc ? src->kitBass : s == kitOtherSrc ? src->kitOther : s == kitOwnBassSrc ? ownBass : src->stems[(size_t) s];
    }
    juce::AudioBuffer<float> ownBass;           // bass + other, only when the splitter put the bass in "other"
    // SLICE EDIT stems: the 4 parts a slice can mix (VOCALS, DRUMS, BASS = the full-range bass, MUSIC = the rest without it)
    static constexpr int numMixStems = 4;
    bool canMix() const { return fromStems && src != nullptr && src->hasStems && src->stems[0].getNumSamples() == src->length(); }
    const juce::AudioBuffer<float>& mixStem (int k) const
    {
        if (k == 2 && src->hasKitStems()) return src->kitBass;
        if (k == 3 && src->hasKitStems()) return src->kitOther;
        return src->stems[(size_t) juce::jlimit (0, 3, k)];
    }
    // the stem levels that sound like the rank's own source (where the knobs start)
    void defaultMix (int row, float g[numMixStems]) const
    {
        const int s = stemOf[juce::jlimit (0, numRows - 1, row)];
        for (int k = 0; k < numMixStems; ++k) g[k] = 0.f;
        if (! fromStems || s < 0) { for (int k = 0; k < numMixStems; ++k) g[k] = 1.f; return; }
        if (s == kitBassSrc) g[2] = 1.f;
        else if (s == kitOtherSrc) g[3] = 1.f;
        else if (s == kitOwnBassSrc) g[2] = g[3] = 1.f;
        else g[juce::jlimit (0, 3, s)] = 1.f;
    }
    // (re)build h.mixBuf from h.stemMix: the slice plus 0.05 s before it and up to 20 s after it (held notes play on).
    // With takes: the comp (start = take 1, len = the takes' length, + 2 s of the last cells' takes after it)
    void buildMix (Hit& h) const;
};

// Slow: run on a background thread. grid = the deck's beat grid for s.
// source: -1 = auto (each rank from its own stem), 0-3 = every rank from that stem (vocals, drums, bass, music), 4 = the full mix
constexpr int numSliceSources = 6;
inline const char* sliceSourceNames[numSliceSources] { "Auto (each rank its own stem)", "Vocals stem", "Drums stem", "Bass stem", "Music stem", "Full mix" };
// kitStems / mixOnly: as a saved session's kit was cut (-1 = use what is there now), so its slices come back the same
// version: 1 = as before 2026-12-14 (an old session cut again keeps its slices), 2 = VOX / ADLIB keep only real voice,
// 3 = MELODY is the fullest 8-bar phrase cut into 16 equal chops
constexpr int cutVersion = 3;
std::shared_ptr<KitData> analyse (std::shared_ptr<SampleData> s, Deck::Grid grid, int source = -1, int kitStems = -1, bool mixOnly = false, int version = cutVersion);
// SLICE BANK: one slice as it sounds raw from its stem (bands = through the row's band, like BANDS on),
// 0.5 ms fade in, 5 ms fade out, at the source rate (stereo). False if the row has no such hit.
bool renderSlice (const KitData& kit, int row, int hit, bool bands, juce::AudioBuffer<float>& out, int range = 0);
// the category folder name for a row: "Sub Bass", "Kick" ...
juce::String rowTitle (int row);
juce::String noteName (float hz);

// Per-row settings, shared by the GUI and the audio thread (saved with the session)
struct RowSettings
{
    std::atomic<float> vol { 1.f }, pitch { 0.f }, attack { 0.f }, sustain { susNatural }, low { 0.f }, mid { 0.f }, high { 0.f };
    // row FX: reverb (amount, size), tempo delay (amount, time index), drive, crush, filter (-1 low-pass .. +1 high-pass)
    std::atomic<float> rev { 0.f }, revSize { 0.5f }, dly { 0.f }, dlyTime { 1.f }, drive { 0.f }, crush { 0.f }, filt { 0.f };
    // row CHOP (a tempo gate: 1/8 .. 1/32) and GLITCH (on random 1/16 steps, a tiny piece repeats, sometimes backwards)
    std::atomic<float> chop { 0.f }, glitch { 0.f };
    std::atomic<bool> mute { false }, solo { false }, backward { false };   // backward: the row's slices play reversed
    std::atomic<int> bandRange { 0 };    // BAND RANGE: see bandFor (-1 .. 5)
    std::atomic<bool> swing { false };   // SW: this rank's off-beat 1/16 steps are pushed late by the kit's SWING amount
    std::atomic<int> sel { 0 };   // hit the GUI paints with
    // DUCK (pickwhip): this rank dips each time rank duckSrc plays (-1 = off). duckAmt = depth 0..1, duckRel = release 0..1 (40 .. 600 ms)
    std::atomic<int> duckSrc { -1 };
    std::atomic<float> duckAmt { 0.7f }, duckRel { 0.35f };
    // duckAtk 0..1 = 1 .. 80 ms down; duckHold 0..1 = 0 .. 250 ms held low before the release; duckKnee 0..1 = hard .. soft
    std::atomic<float> duckAtk { 0.16f }, duckHold { 0.f }, duckKnee { 0.f };
    // FX BUS: 0 = the kit's main output, 1..4 = KIT A-D (the deck's kit buses in the FX RACK)
    std::atomic<int> bus { 0 };
};
inline double duckAtkMs (float v)  { return 1.0 + 79.0 * (double) v * v; }
inline double duckHoldMs (float v) { return 250.0 * (double) v; }
inline double duckRelMs (float v)  { return 40.0 + 560.0 * (double) v; }
struct DuckEnv { float env = 0.f; int atk = 0, hold = 0; void reset() { env = 0.f; atk = hold = 0; } };

// DUCK: the gain curve for one block. env/atk carry over between blocks. srcAt = the source rank's trigger offsets.
void duckCurve (DuckEnv& st, const std::vector<int>& srcAt, const RowSettings& rs, double rate, float* g, int n);

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
    void set (int type, double fs, double f0, double q, double dB);   // 0 low shelf, 1 peak, 2 high shelf, 3 LP, 4 HP
    float process (float x, int c)
    {
        const float y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.f; }
};

// One row's playback: two voices (a new hit crossfades the old one out), shaper, EQ
struct RowEngine
{
    struct Voice { int hit = -1; bool active = false; double pos = 0.0, end = 0.0, speed = 1.0, adv = 1.0, gPhase = 0.0, gStart[2] { 0.0, 0.0 }; bool gran = false; float fade = 1.f, fadeStep = 0.f, vg = 1.f, relStep = 0.f; double t = 0.0, gate = -1.0; int dir = 1; };
    Voice v[2];
    int next = 0;
    // TEMPO FIT: how much faster than the track the slices play in time (master BPM / track BPM under SYNC; 1 = as cut).
    // The pitch (PIT) stays apart: a slice is time-stretched with two crossfading grains when the two differ
    double fit = 1.0;
    Biquad eq[3], bandHp[2], bandLp[2];        // the row's band (rowBand), before the EQ, when bandOn
    double bandRate = 0.0;
    float bandKeyHp = -2.f, bandKeyLp = -2.f;   // the band the band filters are set for
    float hitHp = -1.f, hitLp = -1.f;           // the band of the slice played last (-1 = the rank's band)
    bool bandOn = true;
    float transEnv = 0.f;                      // MID BASS / BASSLINE: the attack of each hit skips the low-pass (keeps the pluck)
    // row FX
    juce::Reverb verb;
    float verbKey = -1.f;
    Biquad flt[2];
    float fltKey = 1e9f;
    std::vector<float> dlL, dlR;               // delay line (1 s)
    int dlW = 0;
    float crushHold[2] {}, crushPhase = 0.f;
    std::vector<float> wetL, wetR;
    int tail = 0;                              // samples the FX still ring after the last voice
    // CHOP / GLITCH run on the beat clock: the beat at sample 0 of this block, and beats per sample
    double beat0 = 0.0, bps = 0.0;
    std::vector<float> gRingL, gRingR;
    int gW = 0, gLen = 0, gStart = 0, gPos = 0;
    long long gLast16 = LLONG_MIN;
    bool gOn = false, gRev = false;
    float chopG = 1.f;
    juce::Random gRnd { 7 };
    bool dry = false;                          // offline DRY export: no row FX (reverb, delay, drive, crush, filter, chop, glitch)
    int stopLeft = -1, stopLen = 0;            // pause: the FX ring this many more samples, then fade out and clear
    void prepareFx (double outRate, int maxBlock);
    // pause: the slices fade in ~5 ms, the FX ring on for fxSamples (1/8 note) and fade out
    void stop (double outRate, int fxSamples);
    float eqKey[3] { 1e9f, 1e9f, 1e9f };
    float level = 0.f;
    void trigger (const Hit& h, int hitIx, double speed, double adv, float velGain, float sus, double samplesPerStep, double srcLen, double outRate, bool reversed = false, double forceLen = 0.0);
    // adds this row into L/R (n samples); gain includes row volume, mute/solo and the deck gain.
    // trigHit: hit index | velocity << 8
    void render (const KitData& kit, int row, const RowSettings& rs, float* L, float* R, int n, double outRate, double samplesPerStep,
                 float gainL, float gainR, const std::vector<int>& trigAt, const std::vector<int>& trigHit, float* scratchL, float* scratchR);
};

class KitPlayer
{
public:
    KitPlayer();
    void prepare (double sampleRate, int maxBlock);
    // message thread
    void setKit (std::shared_ptr<KitData> k, bool keepPattern);
    std::shared_ptr<KitData> getKitForGui() const { return guiKit; }
    // pattern edits work on the pattern being edited (editPat) unless p is given
    void clearPattern (int p = -1);
    void clearRow (int row, int p = -1);
    void copyPattern (int from, int to);
    void loadGroove (int p = -1);   // the track's own groove, repeated over the whole pattern
    // dice: a new take on this row's part, drawn from the track's groove and its hits
    void randomizeRow (int row, int steps, juce::Random& rnd);
    bool rowHasHits (int row) const { auto k = guiKit; return k != nullptr && ! k->rows[row].empty(); }
    bool patternHasNotes (int p) const;
    int patSteps (int p) const { return juce::jmin (maxSteps, lenBars[juce::jlimit (0, 5, lenIdx[juce::jlimit (0, numPats - 1, p)].load())] * barSteps.load()); }
    std::atomic<int> barSteps { stepsPerBar };   // 1/16 steps per bar: 16 in 4/4, 12 in 3/4 or 6/8 ... (time signature, set by the processor)
    int hitAt (int p, int r, int s) const { return pat[p][r][s].load (std::memory_order_relaxed); }
    // a step's velocity (1-127); bit 7 of the stored byte (revBit) = this step plays reversed
    static constexpr int revBit = 0x80;
    int velAt (int p, int r, int s) const { return vel[p][r][s].load (std::memory_order_relaxed) & 0x7f; }
    bool revAt (int p, int r, int s) const { return (vel[p][r][s].load (std::memory_order_relaxed) & revBit) != 0; }
    int rawAt (int p, int r, int s) const { return vel[p][r][s].load (std::memory_order_relaxed); }   // velocity + reverse flag
    void setReversed (int p, int r, int s, bool on) { const int v = rawAt (p, r, s); vel[p][r][s].store ((uint8_t) (on ? (v | revBit) : (v & 0x7f))); }
    // SPLIT: the step plays twice, as two 1/32 notes (right-click a step or a rank)
    bool splitAt (int p, int r, int s) const { return split[p][r][s].load (std::memory_order_relaxed) != 0; }
    void setSplit (int p, int r, int s, bool on) { split[p][r][s].store ((uint8_t) (on ? 1 : 0)); }
    // STEP PITCH: semitones this step plays up / down, on top of the rank's PIT (the length stays)
    static constexpr int maxStepSemis = 24;
    int semisAt (int p, int r, int s) const { return semis[p][r][s].load (std::memory_order_relaxed); }
    void setSemis (int p, int r, int s, int st) { semis[p][r][s].store ((int8_t) juce::jlimit (-maxStepSemis, maxStepSemis, st)); }
    // a trigger code: hit | velocity + reverse << 8 | pad length << 16 | semitones (6 bits, signed) << 20
    static int semisCode (int st) { return (juce::jlimit (-maxStepSemis, maxStepSemis, st) & 0x3f) << 20; }
    static int semisOf (int code) { return (((code >> 20) & 0x3f) ^ 0x20) - 0x20; }
    void setStep (int p, int r, int s, int hit, int v = defVel)
    {
        if (hit <= 0) { split[p][r][s].store (0); semis[p][r][s].store (0); }
        vel[p][r][s].store ((uint8_t) (juce::jlimit (1, 127, v & 0x7f) | (v & revBit)));
        pat[p][r][s].store ((int8_t) juce::jlimit (0, maxHits, hit));
    }
    // the GUI picks a pattern: edit it, and play it next (cued to the end of the playing pattern while playing).
    // selectPattern = both groups; selectPatternFor = DRUMS (0) or MUSIC (1) only (they then play different patterns)
    void selectPattern (int p, bool playingNow);
    void selectPatternFor (int group, int p, bool playingNow);
    // a fresh kit: no hits, empty patterns, default lengths / pads / row settings (message thread)
    void resetAll();
    // the patterns, lengths, chain, row settings and pads of another kit (message thread: duplicating a deck)
    void copySettingsFrom (const KitPlayer& o);
    // audio thread
    void render (juce::AudioBuffer<float>& out, int n, const BeatContext& ctx, bool on, bool playing, float gain, float pan);
    void audition (int row, int hit, int st = 0);   // st = semitones
    void cutNow() { pendingCut.store (true); }   // AUDITION NOTE off: every sounding hit stops now (a 4 ms fade)
    void padDown (int pad, int velocity, int at = 0);   // audio thread (commands / MIDI); at = sample offset in this block
    void padUp (int pad);
    // MIDI note (channel 0-15, note) -> pad, or -1. Learn: the next note-on goes to padLearn.
    int padForNote (int ch, int note) const;
    // message thread: render rows (bit mask) of pattern p at bpm, exactly the pattern length
    void renderOffline (int rowMask, int p, double bpm, double sampleRate, juce::AudioBuffer<float>& out);
    // message thread: the patterns in `pats` played one after another (A -> D as if queued).
    // wet = with the row FX; keepTail = one pass, then the FX ring on past the end until silent (up to 12 s);
    // else loop = two passes so the end rings into the start (a clean loop), or one pass cut at the end.
    // patStart (optional) gets each pattern's first sample in `out`.
    void renderSequence (int rowMask, const std::vector<int>& pats, double bpm, double sampleRate, bool wet, bool keepTail, bool loop,
                         juce::AudioBuffer<float>& out, std::vector<int>* patStart = nullptr);

    RowSettings rs[numRows];
    std::atomic<int8_t> pat[numPats][numRows][maxSteps];
    std::atomic<uint8_t> vel[numPats][numRows][maxSteps];
    std::atomic<uint8_t> split[numPats][numRows][maxSteps];   // 1 = split into two 1/32 notes
    std::atomic<int8_t> semis[numPats][numRows][maxSteps] {};  // step pitch, semitones
    std::atomic<int> lenIdx[numPats];            // index into lenBars
    std::atomic<int> reps[numPats];              // chain: times each pattern plays (0 = skipped)
    std::atomic<bool> chain { false };
    // CUE: when a cued pattern takes over. 0 = at the end of the playing pattern, 1 = the next bar, 2 = 1/2 bar,
    // 3 = 1/4 (a beat), 4 = 1/8, 5 = 1/16 (on the master clock). The new pattern starts from its top
    // 6 = NOW: on the next 1/16, and the new pattern keeps the playing one's place (step 9 goes on at step 9)
    std::atomic<int> cueQ { 0 };
    static constexpr int numCueQ = 7, cueNow = 6;
    int cueQSteps (int q) const { const int b = juce::jmax (1, barSteps.load()); return q == 1 ? b : q == 2 ? juce::jmax (1, b / 2) : q == 3 ? 4 : q == 4 ? 2 : 1; }
    // per group (0 = DRUMS, 1 = MUSIC). The plain names below are group 0 (most of the app shows the kit as one)
    std::atomic<int> playG[numGroups] { { 0 }, { 0 } }, cuedG[numGroups] { { -1 }, { -1 } }, editG[numGroups] { { 0 }, { 0 } };
    std::atomic<int> uiPatG[numGroups] { { 0 }, { 0 } }, uiRepG[numGroups] { { 0 }, { 0 } }, uiStepG[numGroups] { { -1 }, { -1 } };
    std::atomic<int> editPat { 0 };
    std::atomic<int>& playPat = playG[0];
    std::atomic<int>& cuedPat = cuedG[0];
    std::atomic<int>& uiPat = uiPatG[0];
    std::atomic<int>& uiRep = uiRepG[0];
    bool groupsSplit() const { return playG[0].load() != playG[1].load() || cuedG[0].load() != cuedG[1].load(); }
    // pads
    std::atomic<int> padRow[numPadSlots], padHit[numPadSlots];   // padHit -1 = the row's selected hit (slot = bank * 9 + pad)
    std::atomic<int> padMidi[numPadSlots];                       // channel * 128 + note
    std::atomic<int> padBank { 0 }, padLen { 0 };                // the bank on screen; pad SLICE LEN (padLenNames)
    juce::String bankName[numPadBanks];                          // the user's tab names (empty = 1 2 3 4; message thread)
    static constexpr int padNextHit = -2;                        // padHit: NEXT = each hit plays the rank's next slice (a phrase in order)
    std::atomic<int> padNext[numPadSlots] {};                    // NEXT pads: the slice the next hit plays
    std::atomic<int> sliceSrc { -1 };                            // RESCAN source (see analyse)
    void defaultPads();
    std::atomic<int> padLearn { -1 };
    std::atomic<bool> padRec { false }, noteRepeat { false }, fullLevel { false }, erase { false };
    std::atomic<int> swingGrid { 0 };     // 0 = 1/16 swing (the second 1/16 of each 1/8 is late), 1 = 1/8 swing (the "and" of each beat is late)
    bool swungStep (long long a) const { return swingGrid.load() == 1 ? (((a % 4) + 4) % 4) == 2 : (a & 1) != 0; }
    // TEMPO FIT (set by the processor each block): the track's own BPM and whether the deck is on SYNC.
    // Under SYNC each slice plays at the master tempo (shorter / longer) and keeps its pitch
    std::atomic<float> trackBpm { 0.f };
    std::atomic<bool> fitOn { false };
    double fitFor (double bpm) const { const double t = trackBpm.load(); return fitOn.load() && t > 20.0 && bpm > 20.0 ? juce::jlimit (0.25, 4.0, bpm / t) : 1.0; }
    std::atomic<float> swing { 0.62f };   // kit SWING: 0.50 = straight .. 0.75 = hard shuffle (share of each 1/8 the first 1/16 takes)
    std::atomic<bool> bands { true };   // BANDS: each row plays through its own frequency band (rowBand)
    std::atomic<int> nrRate { 2 };
    std::atomic<float> uiPadFlash[numPadSlots] {};
    std::atomic<int>& uiStep = uiStepG[0];
    std::atomic<float> uiRowLevel[numRows] {};
    std::atomic<double> uiRowPos[numRows] {};   // where each rank's newest voice reads now (source samples; < 0 = silent), for SLICE EDIT
    std::atomic<int> uiRowHit[numRows] {};      // ... and which slice it plays
    std::atomic<int> uiState { 0 };          // 0 nothing, 1 analysing, 2 ready
    juce::String sourceFile;                 // the file the current kit came from (message thread)
    std::shared_ptr<SampleData> analysedFrom; // the sample object last analysed (message thread)

private:
    float rowGain (int r, bool anySolo) const;
    juce::SpinLock lock;
    KitData* kit = nullptr;                  // audio thread view
    std::shared_ptr<KitData> guiKit;
    RowEngine rows[numRows];
    double outRate = 44100.0;
    bool wasRun = false;
    double lastSpStep = 0.0;
    long long lastStepAbs = LLONG_MIN, last32 = LLONG_MIN, patStartAbs[numGroups] {}, skipAbs[numRows];
    int swPend[numRows] {}, swHit[numRows] {};   // (set to -1 in the constructor)   // a swung step that lands in a later block (samples left)
    int curPat[numGroups] {}, repCount[numGroups] {};
    uint64_t held = 0;
    int heldVel[numPadSlots] {};
    int lastSt[numGroups] { -1, -1 };   // the step playing now in each group (its split half comes 1/32 later)
    struct PadEvt { int pad, vel, at = 0; };
    std::vector<PadEvt> padEvts;   // audio thread only
    int padTarget (int pad, int& row) const;
    void nextPattern (int g, long long a);
    std::vector<int> trigAt[numRows], trigHit[numRows];
    std::vector<float> scratchL, scratchR, duckL, duckR, duckG;
public:
    // DUCK KEY: the rows in keyMask are also summed into keyL / keyR each block (audio thread), so a deck routed into
    // this one can duck under just those rows (0 = none)
    std::atomic<uint32_t> keyMask { 0 };
    std::vector<float> keyL, keyR;
    int keyN = 0;
private:
    DuckEnv duckSt[numRows];
public:
    std::atomic<float> uiDuck[numRows] {};   // how far each rank is ducked now (0..1, for the GUI)
    // FX BUSES: KIT A-D. A rank goes to its bus (RowSettings::bus); one slice can go to another one (hitBus: -1 = as its rank,
    // 0 = main, 1..4 = KIT A-D). Each block the rows on a bus are added into busL / busR [bus - 1] instead of the kit output;
    // the processor runs that bus's FX RACK chain on them and adds them back (audio thread)
    static constexpr int numKitBuses = 4;
    std::atomic<int8_t> hitBus[numRows][maxHits];
    std::vector<float> busL[numKitBuses], busR[numKitBuses];
    int busN = 0;
    int busOfHit (int r, int h) const { const int hb = h >= 0 && h < maxHits ? hitBus[r][h].load() : -1; return hb >= 0 ? hb : rs[r].bus.load(); }
private:
    int hitNow[numRows] {};   // the slice each row played last (its bus is the row's bus now; -1 = none yet)
    std::atomic<int> pendingAudition { -1 };
    std::atomic<bool> pendingCut { false };   // cut every sounding hit now (AUDITION NOTE off)
};
} // namespace bd
