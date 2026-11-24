#pragma once
#include "Deck.h"

// Breakdown: a track is taken apart into labelled hits (kick, snare, hat, cymbal, perc, fills, breaks, bass
// notes, music notes, vocal phrases), using the stems when they're there (the mix otherwise). Each row gets its
// own step lane on the master grid, a short chain (attack / sustain, pitch, low / mid / high EQ, volume),
// mute / solo, and can be rendered to a WAV (drag-out). The default pattern is the groove the track itself plays.
namespace bd
{
enum Row { kick = 0, snare, hat, cym, perc, fill, brk, bass, notes, vox, numRows };
inline const char* rowNames[] { "KICK", "SNARE", "HAT", "CYMBAL", "PERC", "FILL", "BREAK", "BASS", "NOTES", "VOX" };
constexpr int maxHits = 16;
constexpr int stepsPerBar = 16;                       // 1/16 steps
constexpr int maxSteps = 32 * stepsPerBar;            // 32 bars
constexpr int grooveSteps = 4 * stepsPerBar;          // the track's own groove: its busiest 4 bars

struct Hit
{
    double start = 0.0, len = 0.0;   // source samples
    float level = 0.f, hz = 0.f;
    juce::String name;
};

struct KitData
{
    std::shared_ptr<SampleData> src;            // keeps the audio (and stems) alive
    bool fromStems = false;
    std::vector<Hit> rows[numRows];
    int stemOf[numRows] {};                     // -1 = the full mix
    int8_t groove[numRows][grooveSteps] {};     // hit index + 1 per step, 0 = rest
    const juce::AudioBuffer<float>& bufferFor (int row) const
    {
        const int s = stemOf[row];
        return (s >= 0 && fromStems) ? src->stems[(size_t) s] : src->buffer;
    }
};

// Slow: run on a background thread. grid = the deck's beat grid for s.
std::shared_ptr<KitData> analyse (std::shared_ptr<SampleData> s, Deck::Grid grid);
juce::String noteName (float hz);

// Per-row settings, shared by the GUI and the audio thread (saved with the session)
struct RowSettings
{
    std::atomic<float> vol { 1.f }, pitch { 0.f }, attack { 0.f }, sustain { 0.f }, low { 0.f }, mid { 0.f }, high { 0.f };
    std::atomic<bool> mute { false }, solo { false };
    std::atomic<int> sel { 0 };   // hit the GUI paints with
};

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
    struct Voice { bool active = false; double pos = 0.0, end = 0.0, speed = 1.0; float fade = 1.f, fadeStep = 0.f; double t = 0.0; };
    Voice v[2];
    int next = 0;
    Biquad eq[3];
    float eqKey[3] { 1e9f, 1e9f, 1e9f };
    float level = 0.f;
    void trigger (const Hit& h, double speed);
    // adds this row into L/R (n samples); gain includes row volume, mute/solo and the deck gain
    void render (const KitData& kit, int row, const RowSettings& rs, float* L, float* R, int n, double outRate, float gainL, float gainR,
                 const std::vector<int>& trigAt, const std::vector<int>& trigHit, float* scratchL, float* scratchR);
};

class KitPlayer
{
public:
    KitPlayer();
    void prepare (double sampleRate, int maxBlock);
    // message thread
    void setKit (std::shared_ptr<KitData> k, bool keepPattern);
    std::shared_ptr<KitData> getKitForGui() const { return guiKit; }
    void clearPattern();
    void loadGroove();   // the track's own groove, repeated over the whole pattern
    // dice: a new take on this row's part (over `steps` steps), drawn from the track's groove and its hits
    void randomizeRow (int row, int steps, juce::Random& rnd);
    bool rowHasHits (int row) const { auto k = guiKit; return k != nullptr && ! k->rows[row].empty(); }
    // audio thread
    void render (juce::AudioBuffer<float>& out, int n, const BeatContext& ctx, bool on, bool playing, int steps, float gain, float pan);
    void audition (int row, int hit);
    // message thread: render rows (bit mask) for `steps` steps at bpm, exactly loop length
    void renderOffline (int rowMask, int steps, double bpm, double sampleRate, juce::AudioBuffer<float>& out);

    RowSettings rs[numRows];
    std::atomic<int8_t> pat[numRows][maxSteps];
    std::atomic<int> uiStep { -1 };
    std::atomic<float> uiRowLevel[numRows] {};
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
    long long lastStepAbs = LLONG_MIN;
    std::vector<int> trigAt[numRows], trigHit[numRows];
    std::vector<float> scratchL, scratchR;
    std::atomic<int> pendingAudition { -1 };
};
} // namespace bd
