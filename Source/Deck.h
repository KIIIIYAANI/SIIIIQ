#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include "Params.h"
#include "Metadata.h"
#include <signalsmith-stretch.h>

// Tiny lock-free (tear-tolerant) ring buffer the GUI reads for oscilloscopes
struct ScopeBuffer
{
    static constexpr int size = 2048;
    std::array<float, size> data {};
    std::atomic<int> write { 0 };
    void push (const float* l, const float* r, int n)
    {
        int w = write.load();
        for (int i = 0; i < n; ++i) { data[(size_t) w] = 0.5f * (l[i] + r[i]); w = (w + 1) & (size - 1); }
        write.store (w);
    }
};

// Live scope for KIT ON: the deck's output in 64-sample chunks (min, max and low / mid / high energy), about 11 s.
// The audio thread writes; the GUI reads (tear-tolerant, like ScopeBuffer).
struct LiveScope
{
    static constexpr int size = 8192, chunk = 64;
    std::array<float, size> mn {}, mx {}, lo {}, md {}, hi {};
    std::atomic<int> write { 0 };
    std::atomic<float> rate { 44100.f };
    // audio thread only
    float lo1 = 0.f, lo2 = 0.f, hi1 = 0.f, cMn = 0.f, cMx = 0.f, sl = 0.f, sm = 0.f, sh = 0.f;
    int fill = 0;
    // subL / subR (optional): take this sound away first (the loop part = deck sound - kit sound)
    void push (const float* l, const float* r, int n, double sr, const float* subL = nullptr, const float* subR = nullptr)
    {
        rate.store ((float) sr);
        const float aLo = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 200.0 / sr));
        const float aHi = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 2500.0 / sr));
        int w = write.load();
        for (int i = 0; i < n; ++i)
        {
            const float x = subL != nullptr ? 0.5f * ((l[i] - subL[i]) + (r[i] - subR[i])) : 0.5f * (l[i] + r[i]);
            cMn = juce::jmin (cMn, x); cMx = juce::jmax (cMx, x);
            lo1 += (x - lo1) * aLo; lo2 += (lo1 - lo2) * aLo; hi1 += (x - hi1) * aHi;
            const float low = lo2, high = x - hi1, mid = x - low - high;
            sl += low * low; sm += mid * mid; sh += high * high;
            if (++fill >= chunk)
            {
                mn[(size_t) w] = cMn; mx[(size_t) w] = cMx;
                lo[(size_t) w] = std::sqrt (sl / chunk); md[(size_t) w] = std::sqrt (sm / chunk) * 1.5f; hi[(size_t) w] = std::sqrt (sh / chunk) * 3.f;
                w = (w + 1) & (size - 1);
                fill = 0; cMn = cMx = 0.f; sl = sm = sh = 0.f;
            }
        }
        write.store (w);
    }
};

// Immutable audio data for one loaded sample (always stereo).
struct SampleData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::String name;
    juce::File file;
    TrackInfo info;
    std::vector<float> peaks;              // min/max interleaved, used by the GUI waveform
    std::vector<juce::Colour> binColours;  // frequency colour per peak bin (low=red, mid=green, high=blue)
    std::array<juce::AudioBuffer<float>, Params::numStems> stems;
    bool hasStems = false;
    // For the KIT only: the splitter's own bass (full range: its growl and pluck are not cut at 230 Hz) and everything
    // that is not vocals, drums or bass. Empty = not there (an old split): the kit then uses the Bass / Music stems.
    juce::AudioBuffer<float> kitBass, kitOther;
    bool hasKitStems() const { return hasStems && kitBass.getNumSamples() == length() && kitOther.getNumSamples() == length(); }
    std::vector<float> stemPeaks;          // bins * numStems, max |x|
    std::vector<double> onsets;            // detected hits (source samples), for "Slice By: Transients"
    void computeOnsets();
    // Beat tracking (on load): tempo to 0.01 BPM, the first downbeat (source samples) and how sure it is (0..1)
    double detectedBpm = 0.0, detectedAnchor = 0.0;
    float beatConfidence = 0.f;
    void detectBeats();
    // Beat map: source position of every beat (empty = steady tempo, use detectedBpm / detectedAnchor).
    std::vector<double> beatMap;
    double nearestOnset (double pos) const;  // attack start (incl. 1 ms pre-roll) nearest pos, -1e18 if none
    double posToBeat (double pos) const;     // beats from the first downbeat (fractional)
    double beatToPos (double beat) const;

    // Progressive stems: while native separation runs, only blocks flagged here hold finished stems.
    // Elsewhere the deck plays the full mix. No flags = everything ready.
    static constexpr int stemBlock = 4096;
    std::unique_ptr<std::atomic<uint8_t>[]> stemReady;
    int stemReadyBlocks = 0;
    std::atomic<float> stemProgress { 1.f };
    bool stemReadyAt (double pos) const
    {
        if (stemReady == nullptr) return true;
        const int b = (int) (pos / stemBlock);
        return b < 0 || b >= stemReadyBlocks || stemReady[(size_t) b].load (std::memory_order_acquire) != 0;
    }
    void prepareProgressiveStems();                  // allocate cleared stems + flags, hasStems = true
    void updateStemPeaks (int start, int end);       // refresh the stem waveform for a finished range

    int length() const { return buffer.getNumSamples(); }
    void computePeaks (int numBins = 0);   // 0 = ~200 bins per second (enough for 1-bar zoom)
};

// Per-block timing info shared by the decks and master effects
struct BeatContext
{
    double bpm = 120.0;
    double beatPos = 0.0;         // beat position at start of block
    double beatsPerSample = 0.0;  // bpm / 60 / sampleRate
    double sampleRate = 44100.0;
};

class Deck
{
public:
    Deck (int index, juce::AudioProcessorValueTreeState& apvts);

    void prepare (double sampleRate, int maxBlock);

    // Message thread: swap in new sample data (nullptr unloads)
    void setSample (std::shared_ptr<SampleData> newSample);
    // Swap in an upgraded version of the same sample (e.g. with stems) without stopping playback
    void replaceSampleKeepState (std::shared_ptr<SampleData> newSample);
    std::shared_ptr<SampleData> getSampleForGui() const { return guiSample; }

    // Audio thread
    void render (juce::AudioBuffer<float>& out, int numSamples, const BeatContext& ctx);
    // the track's own clock, for its kit (audio thread): beats per output sample and the beat the playhead is on.
    // The kit runs on this, so loop and kit stay together whatever the deck's SYNC, pitch or stretch does.
    bool kitClockOk = false;
    double kitTrackBpm = 0.0;   // the track's own tempo at the playhead (the kit's TEMPO FIT)
    double kitClockBps = 0.0, kitClockBeat = 0.0;
    void cueDown (int cue, const BeatContext& ctx);
    void cueUp (int cue);
    void clearCue (int cue);
    void triggerSlice (int slice, const BeatContext& ctx);

    // Finger drumming: play slice k as a hit. Hits are their own voices, mixed after keylock (zero added latency),
    // with velocity, a length (To Next slice / note value / Hold), One-Shot or Gate, optional timing quantize,
    // and Mono (each hit chokes the last) or Poly. A deck that is playing keeps running underneath (slip).
    void hitDown (int slice, float velocity, const BeatContext& ctx);
    void hitUp (int slice);
    bool slicePadsOn() const { return pPads->load() > 0.5f; }
    // The deck's beat grid. With a detected beat map (and SMP BPM left as detected) it follows every real beat of
    // the track; otherwise it's a straight grid from SMP BPM + the GRID anchor. Beat 0 = the downbeat at the anchor.
    struct Grid
    {
        const SampleData* s = nullptr;
        bool map = false;
        double off = 0.0, anchor = 0.0, spb = 1.0;
        double beat (double pos) const { return map ? s->posToBeat (pos) - off : (pos - anchor) / spb; }
        double pos (double b) const    { return map ? s->beatToPos (b + off) : anchor + b * spb; }
        double spbAt (double p) const
        {
            if (! map) return spb;
            const double b = std::floor (beat (p));
            return pos (b + 1.0) - pos (b);
        }
    };
    Grid gridFor (const SampleData& s) const;
    bool beatMapActive() const { auto g = guiSample; return g != nullptr && gridFor (*g).map; }
    // GUI (message thread) versions on the loaded sample
    double gridBeatAt (double pos) const { auto g = guiSample; return g ? gridFor (*g).beat (pos) : 0.0; }
    double gridPosAt (double beat) const { auto g = guiSample; return g ? gridFor (*g).pos (beat) : 0.0; }

    // Slice start positions (source samples, -1 = none) for the GUI: message thread
    void getSlicesForGui (std::vector<double>& out) const;
    int sliceCount() const { auto g = guiSample; return g ? sliceCountFor (*g) : 1; }   // message thread
    std::atomic<int> uiHitSlice { -1 };        // last slice hit
    std::atomic<double> uiHitPos { -1.0 };     // where the sounding hit is reading (-1 = none)
    std::atomic<int> uiHitCount { 0 };         // bumps on every hit
    void togglePlay (const BeatContext& ctx);
    void seek (double fraction, const BeatContext& ctx, bool exact = false);
    void setGridAnchorHere();

    // Beat grid: downbeat anchor (in source samples) + sample BPM. Saved with the session.
    std::atomic<double> gridAnchor { 0.0 };
    std::atomic<double> uiChopStart { -1.0 }, uiChopEnd { -1.0 };
    void stop();

    // Lock-free state for the GUI
    // LOOP takes: while LOOP runs exactly here (start, len), the deck reads these stems instead of the track's own
    struct LoopComp { double start = 0.0, len = 0.0; std::array<juce::AudioBuffer<float>, Params::numStems> stems; };
    using LoopComps = std::vector<std::shared_ptr<const LoopComp>>;
    void setLoopComps (LoopComps c);             // message thread
    std::atomic<int> uiComp { -1 };              // the comp that plays now (-1 = none)
    std::atomic<double> uiPos { 0.0 }, uiLoopStart { -1.0 }, uiLoopLen { 0.0 };
    std::atomic<bool> uiPlaying { false };
    // START marker (where PLAY starts from; -1 = the grid's first downbeat), saved with the session
    std::atomic<double> startPoint { -1.0 };
    double startPos() const;                    // the START marker as a sample position
    // set by the processor each block: the launch grid in master beats (0 = at once) and pause-to-start
    double launchBeats = 0.0;
    bool pauseToStart = false;
    std::atomic<bool> uiPending { false };      // PLAY pressed, waiting for the launch boundary
    // master transport: start at the given master beat from START (playNow = at once), or pause (to START)
    void launchAt (double masterBeat, const BeatContext& ctx);
    void pauseDeck();
    std::atomic<float> uiPeak { 0.f };   // post-insert-FX level, for the Meltdown skin

    // What the playhead is actually doing right now (drives the Meltdown skin)
    enum OverKind { okNone = 0, okRepeat, okChop, okStutter, okReverse, okOctUp, okOctDown, okDropout, okJump, okMash };
    std::atomic<int> uiOverKind { okNone };    // which effect owns the sound this instant
    std::atomic<int> uiEventCount { 0 };       // bumps on every glitch / chop jump
    std::atomic<float> uiEventPos { 0.f };     // where the last jump landed (0..1 of the track)
    std::atomic<float> uiSpeed { 1.f };        // signed playback speed vs. normal (time distort, reverse, octave glitches)
    std::atomic<float> uiSemis { 0.f };        // pitch shift currently heard, in semitones
    std::atomic<float> uiRepeatPhase { 0.f };  // 0..1 through the current repeat slice
    std::atomic<float> uiMash { 0.f };         // how corrupted the sound is right now (0..1)
    std::atomic<double> uiGlitchStart { -1.0 }, uiGlitchEnd { -1.0 };   // glitch window (source samples), like the chop window
    std::atomic<double> cues[Params::numCues];
    // Moved slices: once you drag a slice line (or press SLICE HERE) the set is fixed in samples and stays editable.
    // sliceManual = how many (0 = the slices come from Slice By). GUI writes, audio reads.
    std::atomic<double> sliceAt[Params::maxSlices];
    std::atomic<int> sliceManual { 0 };
    void freezeSlices();                     // copy the computed slices into the manual set (GUI)
    void moveSlice (int k, double pos);      // one line (GUI); keeps it between its neighbours
    void shiftSlices (double delta);         // the whole set (GUI)
    void sliceHere (double pos);             // the whole set moves so slice 1 starts at pos
    void resetSlices() { sliceManual.store (0); }
    ScopeBuffer scope;
    ScopeBuffer loopScope;   // the LOOP audio after its EQ (the EQ screen's spectrum)
    LiveScope live;   // the deck's whole sound, scrolling
    LiveScope liveKit, liveLoop;   // KIT ON: the split scope (kit on the top half, loop on the bottom half)

    // Step sequencer (up to 32 bars). Slice lane: which slice each step plays (0 = rest, 1..32 = slice).
    // FX lanes: Stutter / Repeat / Glitch / Chop / Rev / Mash on lit steps. Runs on the master clock while the
    // deck plays; jumps, loops and effects don't move it. Saved with the session.
    std::atomic<int8_t> seqSlice[Params::maxSeqSteps];
    std::atomic<uint8_t> seqLit[Params::numLanes][Params::maxSeqSteps];
    int seqSteps() const { return Params::seqStepCount ((int) pSeqLen->load(), (int) pSeqRate->load()); }
    void clearSeq (bool slices, bool fx);
    std::atomic<int> uiSeqStep { -1 };          // step playing now (-1 = sequencer off / stopped)
    // Loop scrub: slide the running loop along the track by whole beat steps (audio thread, via a command)
    void moveLoop (double deltaBeats);
    std::atomic<bool> uiStutter { false };      // the Stutter effect is sounding
    std::atomic<bool> kitReplaces { false };
    // Repeat / Stutter / Chop / Glitch on the kit: per output sample, how far back (output samples) the kit's own
    // output should be read, and its gain. kitTapUsed = any sample this block is not live. Written in render().
    std::vector<float> kitTap, kitTapGain, kitLoop;   // kitLoop: the over head's loop length in output samples (0 = no loop)
    bool kitTapUsed = false;    // the breakdown kit is playing instead of the track (set by the processor)

    // Offline bounce (message thread, on a fresh Deck): `outLen` output samples of the live deck's track from
    // `startPos`, at the track's own tempo (no SYNC / RATE / pitch / keylock / reverse / stretch, unity gain).
    // fxMode: -1 = the effects as set on the live deck (with its SEQ lanes), 0 = dry,
    // 1 = Repeat, 2 = Stutter, 3 = Chop, 4 = Glitch, 5 = Time Distort (that one on all the way, the others off)
    void bounceFrom (const Deck& live, double startPos, int outLen, double outRate, int fxMode, juce::AudioBuffer<float>& out);

    // Restore cue points (message thread, on state load)
    void setCuePosition (int cue, double pos) { cues[cue].store (pos); }

private:
    struct Head
    {
        double pos = 0.0;
        double speedMul = 1.0;
        double loopStart = 0.0, loopLen = 0.0; // loopLen 0 = no inner loop
        float gain = 1.f;
        bool active = false;
        int kind = 0;
    };

    static float readInterp (const float* d, int len, double pos);
    double wrapPos (double p) const;
    void readFrame (double pos, float& l, float& r);
    void fireCue (int cue, const BeatContext& ctx);
    double srcPerBeat() const;
    double quantizeJump (double target, const BeatContext& ctx) const;
    void jumpTo (double pos);
    void markJump();
    LoopComps loopComps;
    const LoopComp* compNow = nullptr;   // (audio thread, under the lock)
    int compForced = -1;                 // bounceFrom: the live deck's comp, with its LOOP switched off
    void holdHead() { uiHoldPos = main.pos; uiHoldLeft = klLatency; }   // a start / jump: the drawn playhead waits there until you hear it
    double uiHoldPos = 0.0; int uiHoldLeft = 0;

    int index;
    juce::AudioProcessorValueTreeState& apvts;

    // parameters
    std::atomic<float> *pGain, *pTrim, *pPan, *pPitch, *pRate, *pSync, *pSbpm, *pKeylock, *pRev, *pWrap,
        *pCueMode, *pSlices, *pLoop, *pLoopLen, *pRepeat, *pRepLen, *pChop, *pChopRate, *pChopLen, *pChopPos, *pHp, *pLp, *pQuant, *pJumpQ,
        *pGlitch, *pGlitchAmt, *pGlitchMode, *pGlitchGrid, *pGlitchSize, *pGlitchLen, *pGlitchPos, *pMash, *pTd, *pTdMode, *pTdDepth,
        *pRepKit = nullptr, *pStutKit = nullptr, *pChopKit = nullptr, *pGlitchKit = nullptr, *pRepLoop = nullptr, *pStutLoop = nullptr, *pChopLoop = nullptr, *pGlitchLoop = nullptr, *pKitOn = nullptr,
        *pFilter, *pStutter, *pStutRate, *pStutRoll, *pStutDecay, *pSeq, *pSeqRate,
        *pPads, *pSliceMode, *pSliceGrid, *pHitLen, *pHitMode, *pHitQ, *pHitVoices, *pHitVel,
        *pSeqLen, *pSeqRec, *pSeqTrack, *pSliceSnap, *pSliceRange, *pStretch;
    BeatContext stretched (const BeatContext& c) const;
    std::atomic<float> ovr[24];   // bounceFrom: fixed values the offline deck reads instead of some parameters
    int sliceCountFor (const SampleData& s) const;
    double lastStretch = 1.0;

    // ---- Finger-drum hit voices ----
    struct Voice
    {
        bool active = false, releasing = false, gate = false, started = false, fromSeq = false;
        double gPhase = 0.0, gStart[2] { 0.0, 0.0 };   // two overlapping grains, for time-stretched hits
        int slice = -1;
        double pos = 0.0, left = 0.0, delay = 0.0;   // left: source samples still to play; delay: output samples until start
        float env = 0.f, gain = 1.f;
        unsigned age = 0;
    };
    static constexpr int maxVoices = 8;
    Voice voices[maxVoices];
    unsigned voiceAge = 0;
    float hitDuck = 1.f;
    void startHit (int slice, float velocity, double delay, bool fromSeq);   // lock held
    int transientSlices (const SampleData& s, double* out, int maxN) const;
    double nextHitAfter (const SampleData& s, double pos) const;
    // sequencer clock: master beat + seqOff while grid-locked, else counted along with the track
    bool seqAnchor = true;
    double seqOff = 0.0, seqFree = 0.0;
    long long lastSeqStepAbs = LLONG_MIN;
    int seqSkipStep = -1;
    float trackGainNow = 1.f;
    double seqBeatNow = 0.0;   // engine-time sequencer beat at the end of the last block
    double slicePos (const SampleData& s, int k) const;     // start of slice k (-1 = none)
    double sliceEnd (const SampleData& s, int k) const;     // where slice k ends ("To Next")
    // pitchSpeed: how fast the audio is read (its pitch); adv: how fast the hit moves through the slice (its tempo).
    // When they differ (keylock on and the tempo changed) the hit is time-stretched with two crossfading grains.
    void renderHits (float* L, float* R, int n, double pitchSpeed, double adv, float gl, float gr);

    // Stutter: retriggers a slice captured on the grid, optionally rolling faster and fading each repeat
    bool stutWas = false, stutActive = false, lastOverLoop = false;
    double stutBaseLen = 0.0;
    int stutCount = 0;
    float stutRollNow = 0.f, stutDecayNow = 0.f;
    void stutterWrapped();

    juce::SpinLock lock;
    SampleData* sample = nullptr;               // audio-thread view (guarded by lock)
    std::shared_ptr<SampleData> guiSample;      // owner (message thread)

    double outRate = 44100.0;
    bool playing = false;
    bool pendingPlay = false;
    double pendingPlayBeat = 0.0;   // in the deck's (stretched) beats
    Head main;          // the "shadow" head that always runs (slip mode)
    Head over;          // override head used by repeat / chop / glitch
    bool loopWasOn = false, repeatWasOn = false;
    double kitOff = 0.0, kitTapNow = 0.0;   // main-head jumps since the over head was placed (source samples)
    double loopStart = 0.0, loopLen = 0.0;
    // How far the loop has jumped back in total: grid lock measures phase on the unwrapped position, so loops of
    // any length (1/16, dotted, 3 beats...) stay in time instead of being "corrected" on every pass
    double loopUnwrap = 0.0;
    double repeatStart = 0.0;
    long long lastChopStep = -1, lastGlitchStep = -1;
    bool glitchHolding = false;

    // Data mash (datamosh) state: works on blocks of samples like a corrupted video codec works on frames
    float mashNow = 0.f;                 // amount for the glitch currently sounding
    int mashBlockLeft = 0, mashBlockLen = 256, mashKind = 0, mashHoldLeft = 0;
    float mashHoldL = 0.f, mashHoldR = 0.f;
    static constexpr int mashHist = 4096;
    float mashBufL[mashHist] {}, mashBufR[mashHist] {};
    int mashW = 0, mashReadBack = 0;
    void mashSample (float& l, float& r);
    int activeGateCue = -1;

    // Time distort state
    double tdSpeed = 1.0;
    double warpTarget = 1.0;
    long long lastWarpBeat = -1;

    // pending quantised cue
    int pendingCue = -1;
    double pendingBeat = 0.0;

    // Keylock ("master tempo"): the deck plays varispeed, then Signalsmith Stretch puts the pitch back.
    // The deck engine runs exactly klLatency samples ahead so everything still lands on the grid.
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    float klTonal = 0.f;   // keylock tonality limit (fraction of the sample rate)
    int klLatency = 0;
    bool klWasOn = false;
    bool pitchKl = false;   // PITCH moved with KEY off: the stretcher holds the tempo (it stays on until PITCH is 0 and the deck stops)
    juce::AudioBuffer<float> klIn, klOut, klGain;
    // Grid lock: synced decks are nudged (or snapped, after an effect lets go) onto the master beat phase
    double phaseNudge = 1.0;
    std::atomic<float> uiPhaseErr { 0.f };
public:
    float getPhaseError() const { return uiPhaseErr.load(); }   // beats, deck minus master
private:
    double grainPhase = 0.0;    // 0..1 over grain length
    double grainStart[2] { 0.0, 0.0 };
    double grainLenSamples = 2048.0;

    bool grainNeedsReset = true;
    int declickCount = 0;
    static constexpr int declickLen = 96;
    float lastL = 0.f, lastR = 0.f;

    juce::dsp::StateVariableTPTFilter<float> hpf, lpf;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> hpSm { 20.f }, lpSm { 20000.f };
    bool hpWasActive = false, lpWasActive = false;

    juce::Random rng;
    juce::SmoothedValue<float> gainL, gainR;
    std::atomic<float>* pStemVol[Params::numStems];
    std::atomic<float>* pStemMute[Params::numStems];
    float stemGain[Params::numStems] { 1.f, 1.f, 1.f, 1.f };
    float stemTarget[Params::numStems] { 1.f, 1.f, 1.f, 1.f };
    bool useStems = false;
};
