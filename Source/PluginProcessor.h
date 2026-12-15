#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"
#include "Deck.h"
#include "Effects.h"
#include "ExternalIO.h"
#include "StemSeparator.h"
#include "Breakdown.h"
#include "SystemAudio.h"
#include "Rack.h"

class MeltdeckProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    MeltdeckProcessor();
    ~MeltdeckProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SIIIIQ"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- API for the editor (message thread) ----
    juce::AudioProcessorValueTreeState apvts;
    Deck& getDeck (int i) { return *decks[(size_t) i]; }
    bool loadFile (int deck, const juce::File& f);
    void unloadDeck (int deck);
    // drag a deck's art onto another deck: the same track, with its settings, cues, START, grid and kit patterns
    bool duplicateDeck (int from, int to);

    // ---- Undo (message thread): snapshots of every knob / switch and every kit (patterns, rows, lengths, chain).
    // The editor calls undoTick() a few times a second: a change that has settled for a moment becomes one step.
    // Track loads are not in it (use backups for those).
    void undoTick();
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty() || undoPendingChange; }
    bool canRedo() const { return ! redoStack.empty(); }
    struct UndoSnap { std::vector<float> params; std::vector<int8_t> pat, semis; std::vector<uint8_t> vel, sub; std::vector<float> kitVals; };
    UndoSnap captureUndo() const;
    void applyUndo (const UndoSnap&);
    std::vector<UndoSnap> undoStack, redoStack;
    UndoSnap undoCurrent, undoLast;
    bool undoReady = false, undoPendingChange = false;
    double undoChangedAt = 0.0;

    enum class CmdType { CueDown, CueUp, CueClear, PlayToggle, Stop, Slice, Seek, SetGrid, Key, MoveLoop, KitHit, KitPad, KitPadUp, MasterToggle, DeckOnly };
    // Laptop keyboard pads: key index 0-31 (Params::keyLeft then keyRight) arrives as a note on channel 16
    void sendKey (int keyIndex, bool down) { sendCommand (CmdType::Key, 0, keyIndex, down ? 1.0 : 0.0); }
    void sendCommand (CmdType t, int deck, int idx = 0, double value = 0.0);

    // Stems
    void requestStems (int deck);
    StemSeparator& getStemSeparator() { return *stemSeparator; }
    // Deletes expired stem folders on a background thread (startup, then every 10 minutes). all = delete everything now.
    void cleanStems (bool all = false);
    struct StemCleanState { std::atomic<bool> running { false }; std::atomic<int> lastDeleted { -1 }; };
    std::shared_ptr<StemCleanState> stemClean = std::make_shared<StemCleanState>();

    // Sub-bass hit detector for the UI tremor
    std::atomic<int> subHitCount { 0 };
    std::atomic<float> subHitStrength { 0.f };

    ExternalIO& getExternalIO() { return externalIO; }
    void setExternalIOEnabled (bool shouldEnable);

    // MIDI learn
    int targetForParam (const juce::String& paramID) const;
    int targetForCue (int deck, int cue) const { return (int) paramList.size() + deck * Params::numCues + cue; }
    int targetForPlay (int deck) const { return (int) paramList.size() + Params::numDecks * Params::numCues + deck; }
    juce::String describeTarget (int target) const;
    juce::String describeMappingFor (int target) const;
    juce::String paramForTarget (int target) const;   // the parameter's id (empty = a cue or play)
    void setLearnTarget (int t) { learnTarget.store (t); }
    int getLearnTarget() const { return learnTarget.load(); }
    void clearMappingsFor (int target);
    void clearAllMappings();
    std::atomic<bool> learnMode { false };
    std::atomic<bool> magnet { true };   // knob detent snapping (UI preference, saved with state)
    std::atomic<int> lastLearnedTarget { -1 };
    std::atomic<int> uiCcTarget { -1 };   // the target a controller knob moved last (the editor shows its name and value, then sets -1)

    // Metering / status
    std::atomic<double> uiBpm { 120.0 }, uiBeat { 0.0 };
    std::atomic<float> uiKitBpm[Params::numDecks] {};   // the tempo each kit runs at now (its track's)
    std::atomic<float> uiLimitDb { 0.f };   // master limiter gain reduction now (dB, <= 0)
    float limG = 1.f;
    // master limiter look-ahead (1.5 ms): the gain comes down smoothly before a peak instead of slamming on it
    std::vector<float> limDL, limDR, limNeed;
    int limW = 0, limLA = 1;
    // DUCK UNDER ROWS: a deck routed into another deck ducks under these kit rows of that deck (bit = row; 0 = the
    // whole deck, as before). Saved as state property "duckRows<deck>"
    std::atomic<uint32_t> duckRowMask[Params::numDecks] {};
    void setDuckRows (int deck, uint32_t mask);
    std::atomic<float> uiLkDuck[Params::numDecks] {};   // how far the ducked part is down now (0..1)
    std::atomic<float> uiLevel { 0.f };
    std::atomic<int> uiRecState { 0 };     // 0 idle, 1 waiting, 2 recording, 3 stopping, 4 done
    std::atomic<double> uiRecSeconds { 0.0 };
    std::atomic<float> uiInLevel { 0.f };   // peak of the selected record source (for the input meter)
    bool isStandaloneInputMuted() const;
    void unmuteStandaloneInput();
    juce::String lastRecordedFile;
    // SAMPLER: COMPUTER AUDIO (a macOS tap, only on while that source is picked) and the live scope of the record source
    SystemAudio systemAudio;
    ScopeBuffer recScope;
    void updateComputerCapture();
    // RANK PREVIEW: click a rank name (deck paused) and that rank's pattern plays once, alone, through the deck
    void startRankPreview (int deck, int row);   // message thread
    void stopRankPreview (int deck);
    std::atomic<int> uiRankPreview[Params::numDecks] { -1, -1, -1, -1 };   // the rank playing, or -1
    std::shared_ptr<juce::AudioBuffer<float>> rankPrev[Params::numDecks], rankPrevAudio[Params::numDecks];
    int rankPrevPos[Params::numDecks] {};
    std::atomic<bool> rankPrevNew[Params::numDecks] {};
    juce::SpinLock rankPrevLock;
    // BANK PREVIEW: a slice file from the bank browser, played once in your speakers (not recorded, not virtual out)
    void previewBankFile (const juce::File& f);   // message thread; an empty File stops it
    std::atomic<float> uiBankPreview { -1.f };     // 0..1 through the preview, -1 = none
    std::shared_ptr<juce::AudioBuffer<float>> bankPrev, bankPrevAudio;
    double bankPrevPos = 0.0, bankPrevStep = 1.0, bankPrevRateNew = 1.0;
    std::atomic<bool> bankPrevNew { false };
    juce::SpinLock bankPrevLock;   // message thread: start / stop the tap to match the record source
    std::atomic<int> encodeState { 0 }; // 0 none, 1 encoding, 2 done, 3 failed
    ScopeBuffer masterScope;
    juce::File getRecordingsFolder() const;
    // Takes (multitrack): master + armed decks, each to its own WAV in one folder, sample-aligned
    std::atomic<int> uiTakeState { 0 };     // 0 idle, 1 waiting for bar, 2 recording, 3 finishing bar, 4 done
    std::atomic<double> uiTakeSeconds { 0.0 };
    juce::File lastTakeFolder;
    juce::StringArray lastTakeFiles;

    // Breakdown kits (one per deck) + the master Squash
    bd::KitPlayer& getKit (int i) { return kits[(size_t) i]; }
    std::atomic<int> kitFocusDeck { 0 };            // MIDI kit pads play this deck's kit (the open deck)
    void breakDown (int deck, bool asSaved = false);   // (re)analyse the deck's track now (background thread); asSaved = cut as the session's kit was
    int kitSteps (int deck) const;                   // pattern length in 1/16 steps
    // Drag-out: renders kit rows (bit mask) for the kit length at the master tempo into Recordings/Breakdown
    juce::File renderKitToFile (int deck, int rowMask, const juce::String& label);
    // KIT DRAG OUT options (per deck, kept with the session):
    //   pats 0 = the pattern on screen, 1 = A -> D in one file (as if queued, patterns with notes), 2 = A - D as separate files
    //   wet = with the row FX (else dry); tail = the FX ring on past the end (not cut at the loop end);
    //   trim = cut the silence at the start / end. Every file carries a Broadcast-WAV time stamp (its place on the
    //   A -> D timeline, after the trim), so a DAW can put each one back where it belongs ("spot to original position").
    //   whole: 0 = the loop only; 1 = WHOLE TRACK: the track as it is in the file (not looped) with the kit looped over all
    //   of it, in one file; 2 = the same as two files (track, kit), sample-aligned. The kit's bar 1 sits on the track's
    //   first downbeat, at the track's own tempo (DRUMS and MUSIC each loop their own pattern)
    struct KitOut { int pats = 0; bool wet = true, tail = false, trim = false; int whole = 0; };
    juce::StringArray renderWholeTrack (int deck, int rowMask, const juce::String& label, bool separate);
    // MASTER > "All decks in turn": deck 1's kit patterns A -> D (those with notes), then deck 2's, and on, in one file
    // at the master tempo. Each deck's FX tail rings on into the next deck. A cue marker on every deck / pattern start
    juce::String renderDecksInTurn();
    KitOut kitOutOptions (int deck) const;
    void setKitOutOptions (int deck, const KitOut&);
    juce::StringArray renderKitFiles (int deck, int rowMask, const juce::String& label);
    // SLICE BANK (Music/SIIIIQ/Slice Bank): <Category>/<Song>/<Song> - <Category> nn [hit].wav;
    // favourites also go to Favourites/<Category>/<Song>/ (message thread)
    juce::File getSliceBankFolder() const;
    juce::String bankSongName (int deck) const;
    juce::File sliceBankFile (int deck, int row, int hit, bool favourite) const;   // where it goes (not written)
    juce::File saveSliceToBank (int deck, int row, int hit, bool favourite);       // writes it; empty File = failed
    int saveRankToBank (int deck, int row);                                        // every slice of the rank; returns how many
    // SLICE START: move where a slice starts (its end stays). Message thread: the kit is copied, changed and swapped in.
    // Kept with the session (re-applied after the track is broken down again). pos -1 = back to the cut.
    bool setSliceStart (int deck, int row, int hit, double pos);
    // SLICE EDIT: start and length (source samples; < 0 = as cut) and the slice's own band (centre Hz, 0 = the rank's band;
    // radius in octaves each side). Kept with the session
    bool setSliceEdit (int deck, int row, int hit, double start, double len, float bandC, float bandW);
    // SLICE EDIT stems: the slice plays this mix of VOCALS, DRUMS, BASS, MUSIC (4 gains, 0..2); nullptr = its rank's own
    // source again. False without stems
    bool setSliceStems (int deck, int row, int hit, const float* gains);
    // TAKE LANES: the slice plays the comp of these takes (nullptr = takes off). False without stems
    bool setSliceTakes (int deck, int row, int hit, const bd::Takes* t);
    // TAKE LANES on the deck's LOOP: every loop place (start, len in source samples) has its own takes. They play while LOOP runs
    // there. nullptr = takes off. Kept with the session. False without stems
    struct LoopTakes { double start = 0.0; bd::Takes takes; };
    bool setLoopTakes (int deck, double start, double len, const bd::Takes* t);
    const LoopTakes* loopTakesAt (int deck, double start, double len);
    bool loopStemsReady (int deck) const;
    void syncLoopTakes (int deck);               // the session's takes for the loaded track; builds the sound when the stems are there
    // SLICE QUANTIZE: the edges of a slice snap to the track's beat grid in SLICE EDIT (steps per beat; 0 = off). Kept with the session
    int sliceQuant() const { return (bool) apvts.state.getProperty ("sliceQOn", true) ? sliceQuantStep() : 0; }
    int sliceQuantStep() const { return juce::jlimit (1, 8, (int) apvts.state.getProperty ("sliceQ", 4)); }
    bool sliceToGrid (int deck, int row, int hit);
    void saveSliceEdits (int deck, const bd::KitData&);
    std::vector<LoopTakes> loopTakes[Params::numDecks];
    std::weak_ptr<SampleData> loopTakesFor[Params::numDecks];
    juce::String loopTakesProp[Params::numDecks];
    bool loopTakesBuilt[Params::numDecks] {};
    juce::String sliceEditsKey (int deck) const { return "sliceEdits" + juce::String (deck); }
    void applySliceEdits (int deck, bd::KitData& k) const;   // from the session, onto a fresh breakdown
    static juce::String hitsToString (const bd::KitData&);           // a kit's slices, for the session
    static bool hitsFromString (const juce::String&, bd::KitData&);  // and back (false: they don't fit this audio)
    mutable juce::StringArray unmatchedEdits[Params::numDecks];   // saved edits no slice matched: kept in the session, never dropped
    juce::String kitCutKey (int deck) const { return "kitCut" + juce::String (deck); }   // file|fromStems|usedKitStems

    // ---- Sessions (message thread): every run autosaves to its own file in the Sessions folder ----
    static juce::File sessionsFolder();
    bool saveSession (const juce::File& f);
    bool loadSession (const juce::File& f);
    // Autosave is a safety net, always on: it writes autosaveFile whenever the session changed (the editor checks every
    // 5 s), through a temporary file, so a crash or a full disk mid-write never damages the last good save
    bool autosave (bool force = false);    // false: nothing to save (no track) or the write failed
    // a copy of the session as it is now, in Sessions/Backups/<session>/ (the newest 40 are kept per session).
    // rateLimited: skipped when the last backup is under 20 s old (for quick repeated edits like DICE)
    bool backup (const juce::String& why, bool rateLimited = false);
    // RESCAN ONE RANK: cut the track again (as new tracks are cut now) and take only this rank's slices; every other rank,
    // the patterns and the other slice edits stay. The rank's old slice edits are kept in the session (unmatched)
    void rescanRank (int deck, int row);
    std::atomic<int> rankScanBusy { -1 };   // the rank being cut again (-1 = none)
    static juce::File backupsFolder();
    static juce::File runningMarker();   // exists while the standalone app runs
    static inline juce::File backupsRootOverride;   // tests: keep backups out of the real Sessions folder
    bool crashedLastRun = false;           // standalone: the last run did not close normally
    juce::Time lastSaveTime;
    bool saveNow();                        // SAVE / Cmd+S: writes the session now, also with no track loaded
    void freshDeck (int deck);             // unload the track, clear the kit and patterns, deck settings to default
    void newSession();                     // autosave, then every deck fresh and every setting to default
    juce::File autosaveFile;

    // ---- Export (message thread): files for drag-out or the deck menu. Loops are the kit pattern's length. ----
    enum class ExportKind { kitWav = 0, kitMp3, kitMidi, kitRows, trackWav, trackMp3, trackStems, stemsWhole, numKinds };
    static const char* exportNames[];
    juce::StringArray exportDeck (int deck, ExportKind kind);
    // LOOP DRAG OUT: `bars` bars of the track from the bar the playhead is in, bounced with the effects
    // (fxMode as Deck::bounceFrom: -1 = as set, 0 = dry, 1..5 = Repeat / Stutter / Chop / Glitch / Time). One WAV
    juce::StringArray exportLoop (int deck, int bars, int fxMode);
    void restoreLastRecordings();
    juce::File lastTakeFile (int stream) const;      // 0 = master, 1..4 = deck (from the last TAKE), or {}
    fx::Multiband squash;
    // FX RACK chains (bus 0 = MAIN, 1..4 = decks). Message thread only for these calls.
    rk::Rack rack;
    // MASTER drag-out: the last bars of the master output as it sounds now (whole bars, ending on the last downbeat).
    // false = not enough audio yet, or it is silent. Message thread.
    bool grabMasterBars (int bars, juce::AudioBuffer<float>& out, double& rate, int* gotBars = nullptr);
    double masterHistorySecs() const { return mHistSr > 0 ? mHistFill.load() / mHistSr : 0.0; }
    void rackSet (int bus, int slot, int type, bool resetKnobs = true);   // type -1 = take the device out
    void rackMove (int bus, int from, int to);                            // the knobs move with the device
    void rackCopyBus (int from, int to);                                  // the whole chain, with its settings
    void rackClear (int bus);
    void rackSyncFromState();                                             // build the devices the state lists
    void migrateOldFx();                                                  // old FX row units / SQUASH that are on -> FX RACK devices

    // ---- MACROS: 16 per deck (params d<n>_mc<m>). Each one links to one or more parameters, each over its own range
    // (lo..hi, in the target's 0..1; hi < lo = inverted). A knob macro sweeps the range; a toggle macro jumps lo / hi.
    // The links are session state (the "MACROS" child of the state). A timer (60 Hz, message thread) moves the targets
    // when a macro moves, and moves a macro to follow its first target when that is changed some other way.
    struct MacroLink { juce::String pid; float lo = 0.f, hi = 1.f; };
    // The ON / OFF key under a macro's knob: its "switch" links jump to MIN (off) or MAX (on), e.g. REPEAT's own on / off.
    // A macro with no switch link uses the key as a bypass: off = what the knob moves goes back to its default.
    // fx = the effect picked for it in EDIT (empty = links set by hand)
    struct MacroDef { juce::String name; bool toggle = false; std::vector<MacroLink> links, sw; bool off = false; juce::String fx; };
    void macroAddSwitch (int deck, int m, const juce::String& pid, float lo = 0.f, float hi = 1.f);
    void macroClearLinks (int deck, int m);            // knob and switch links (the name stays)
    void macroSetFx (int deck, int m, const juce::String& fx);
    bool macroIsOn (int deck, int m);                  // the ON / OFF key's state
    bool macroHasKey (int deck, int m);                // it has something to switch
    void macroPress (int deck, int m);                 // the ON / OFF key
    void macroMigrate();                               // the old 12 default macros (toggles in their own boxes) -> the new ones
    MacroDef macroDef (int deck, int m);
    void macroAddLink (int deck, int m, const juce::String& pid, float lo = 0.f, float hi = 1.f);
    void macroRemoveLink (int deck, int m, int index);
    void macroSetRange (int deck, int m, int index, float lo, float hi);
    void macroSetName (int deck, int m, const juce::String& name);
    void macroSetToggle (int deck, int m, bool toggle);
    void macroClear (int deck, int m);
    void macroDefaults (int deck);                     // the deck's macros as new: the old effects panel (REPEAT ... TIME) on 1-12
    juce::String linkLabel (const juce::String& pid) const;   // "DECK 1 DISTORT DRIVE", "REPEAT LEN" ...
    void macroTick();
    void macroResync() { macroInit = false; }          // (a session loaded: take the macros' places from their targets)
    float rackParam (int bus, int slot, const char* what) const { return apvts.getRawParameterValue (rk::id (bus, slot, what))->load(); }
    void setRackParam (int bus, int slot, const char* what, float v)
    { if (auto* prm = apvts.getParameter (rk::id (bus, slot, what))) prm->setValueNotifyingHost (prm->convertTo0to1 (v)); }
    int routeOf (int deck) const;                    // -1 = master, else destination deck (cycles fall back to master)

private:
    void timerCallback() override;
    void handleMidi (const juce::MidiMessage& m, const BeatContext& ctx);
    void applyTarget (int target, float norm, bool on, const BeatContext& ctx);
    void handleCommands (const BeatContext& ctx);
    // pad timing: each GUI pad hit is placed in the block at the time it came in, one block late (steady, no jitter)
    double prevBlockMs = 0.0, curBlockMs = 0.0;
    long long metroLast = LLONG_MIN;
    // metronome voice: a clock escapement. A very short noise "strike" rings 3 small wooden resonators
    // (two-pole filters); TOCK uses lower, slightly longer modes than TICK
    float metroY1[3] {}, metroY2[3] {}, metroA1[3] {}, metroA2[3] {}, metroG[3] {};
    float metroClick = 0.f, metroLp = 0.f;
    juce::uint32 metroNoise = 22222u;
    int curBlockN = 0;
    void finishRecording (const juce::File& f, juce::int64 samples);
    void finishTake (const juce::File& folder, const juce::Array<juce::File>& files);
    friend class RecordWriterThread;
    friend class TakeWriterThread;
    // take capture: 5 stereo streams (0 = master, 1..4 = decks) in one 10-channel ring
    static constexpr int takeStreams = 1 + Params::numDecks;
    juce::AudioBuffer<float> takeRing;
    juce::AbstractFifo takeFifo { 1 };
    juce::int64 takePos = 0;
    double takeStartBeat = 0.0, takeStopBeat = 0.0;
    bool takeParamWas = false;
    std::atomic<int> takeMask { 0 };        // which streams this take writes
    std::atomic<bool> takeFinalized { false };
    std::atomic<double> takeSampleRate { 44100.0 };
    std::unique_ptr<juce::Thread> takeWriter;
    std::atomic<float> *pTake = nullptr, *pTakeMaster = nullptr, *pArm[Params::numDecks] {};

    std::vector<std::unique_ptr<Deck>> decks;
    std::vector<juce::RangedAudioParameter*> paramList;
    juce::AudioFormatManager formatManager;

    // Command queue GUI -> audio
    struct Command { CmdType type; int deck; int idx; double value; };
    juce::AbstractFifo cmdFifo { 256 };
    std::array<Command, 256> cmdBuf;

    // MIDI map: [channel * 128 + number] -> target (-1 none)
    std::array<std::atomic<int>, 16 * 128> ccMap, noteMap;
    std::atomic<int> learnTarget { -1 };

    // FX rack: one full set of effects per target (0 = Master, 1..4 = deck inserts), so a unit can hit several
    // targets at once and each keeps its own tail
    struct FxSet
    {
        fx::PitchDistort pitchDist; fx::Distort distort; fx::Gate gate; fx::Melt melt;
        fx::Freeze freeze; fx::PingPong pingPong; fx::Reverb reverb;
        int tail[Params::numFx] {};   // samples left to ring out after the target was switched off
    };
    std::array<FxSet, Params::numFxTargets> fxSets;

    // Buffers
    std::array<juce::AudioBuffer<float>, Params::numDecks> deckBufs;
    std::array<juce::AudioBuffer<float>, Params::numDecks> kitOnly;   // this block's kit sound per deck (FX > KIT routing)
    juce::AudioBuffer<float> fxByp, sysInBuf;
    // TRACK EQ per deck: 8 bands (+ output) on all of the deck's sound
    bd::Biquad loopEq[Params::numDecks][Params::numEqBands];
    float loopEqKey[Params::numDecks][Params::numEqBands * 4] {};
    float loopGainSm[Params::numDecks] { 1.f, 1.f, 1.f, 1.f };
    float lkEnv[Params::numDecks] {};
    int lkHold[Params::numDecks] {};
    double kitBeat[Params::numDecks] {};          // each kit's clock (follows its track)
    bool kitClockInit[Params::numDecks] {};
    std::atomic<float> *pLoopVol[Params::numDecks] {}, *pLoopAud[Params::numDecks] {}, *pKitVol[Params::numDecks] {}, *pEq[Params::numDecks][2 + Params::numEqBands * 4] {}, *pLoopFx[Params::numDecks] {}, *pLoopFxM[Params::numDecks] {}, *pLoopFxS[Params::numDecks] {}, *pKitFxM[Params::numDecks] {}, *pKitFxS[Params::numDecks] {}, *pKitFx[Params::numDecks] {};
    // pickwhip duck: a deck routed into another is compressed under it, band by band (low < 200 Hz, mid, high > 2.5 kHz),
    // keyed by the target deck's own sound (before anything is routed into it)
    std::array<juce::AudioBuffer<float>, Params::numDecks> keyBufs, rowKeyBuf;
    struct DuckState { bd::Biquad lpS, hpS, lpK, hpK; float envK[3] {}, gr[3] { 1.f, 1.f, 1.f }; int hold[3] {}; };
    std::array<DuckState, Params::numDecks> duckSt;
    void duckUnder (int src, juce::AudioBuffer<float>& b, const juce::AudioBuffer<float>& key, int n);
public:
    std::atomic<float> uiDuckDb[Params::numDecks] {};   // gain reduction now, per band max (dB, <= 0), for the cable
private:
    // the kit's own output (one block) and its recent history, so Repeat / Stutter / Chop / Glitch can cut it too
    struct KitTapState { juce::AudioBuffer<float> tmp, ring, heard; int w = 0; float tap = 0.f, oldTap = 0.f; int src = 0, oldSrc = 0, xf = 0; };
    std::array<KitTapState, Params::numDecks> kitTaps;
    juce::AudioBuffer<float> fxBus, dryBus, inBuf, extInBuf;
    double sr = 44100.0;
    double internalBeat = 0.0;

    // Recorder
    // Recorder: audio thread -> 20 s ring -> background thread -> WAV on disk (no length limit)
    juce::AudioBuffer<float> recRing;
    juce::AudioBuffer<float> mHist;                          // the master output, the last 48 s (a ring)
    std::atomic<int> mHistW { 0 }, mHistFill { 0 }, mHistSeq { 0 };
    std::atomic<double> mHistBeat { 0.0 }, mHistBpm { 120.0 };
    double mHistSr = 0.0;
    juce::AbstractFifo recFifo { 1 };
    juce::int64 recPos = 0;
    double recStartBeat = 0.0, recStopBeat = 0.0;
    bool recParamWas = false;
    std::atomic<int> recDeck { 0 };
    std::atomic<double> recBpm { 120.0 }, recSampleRate { 44100.0 };
    std::atomic<bool> recQuantised { false }, recFinalized { false };
    std::atomic<int> recDropped { 0 };
    std::unique_ptr<juce::Thread> recWriter;
    float inLevelHold = 0.f;

    std::shared_ptr<std::atomic<bool>> aliveFlag = std::make_shared<std::atomic<bool>> (true);
    ExternalIO externalIO;
    std::unique_ptr<StemSeparator> stemSeparator;
    float subLp1 = 0, subLp2 = 0, subFast = 0, subSlow = 0;
    int subHold = 0;
    std::unique_ptr<juce::XmlElement> pendingExtState;
    bool extWanted = false;
    int stemCleanTicks = 0;

    std::atomic<float>* p (const char* id) { return apvts.getRawParameterValue (id); }
    std::atomic<float> *pBpm, *pHostSync, *pMGain, *pRecTarget, *pRecSource, *pRecQuant, *pRec, *pInMon, *pInGain, *pRecFormat,
        *pdOn, *pdSemi, *pdJit, *pdMix, *dsOn, *dsDrive, *dsCrush, *dsMix, *gtOn, *gtRate, *gtPat, *gtDepth,
        *mlOn, *mlAmt, *mlWob, *mlMix, *fzOn, *fzSize, *fzJit, *fzMix, *ppOn, *ppTime, *ppFb, *ppMix,
        *rvOn, *rvSize, *rvDamp, *rvMix;
    std::atomic<float>* fxTarget[Params::numFx][Params::numFxTargets] {};
    std::atomic<float>* fxSeqOn[Params::numFx] {};
    std::atomic<float>* pFxSeqRate = nullptr;
    juce::AudioBuffer<float> fxDry;   // scratch copy used to measure what each effect is doing
public:
    // How much each FX unit is changing the sound right now: |wet - dry| relative to the input (0..1).
    // Reverb / delay tails keep it up after the input stops. Drives the Meltdown skin.
    std::atomic<float> fxImpact[Params::numFx] {};
    float macroLast[Params::numDecks][Params::numMacros] {};
    bool macroInit = false;
    juce::ValueTree macroNode (int deck, int m, bool create);
    struct MacroTimer : juce::Timer { MeltdeckProcessor& p; explicit MacroTimer (MeltdeckProcessor& pp) : p (pp) {} void timerCallback() override { p.macroTick(); } };
    std::unique_ptr<MacroTimer> macroTimer;
        std::atomic<float> deckFxImpact[Params::numDecks][Params::numFx] {};   // the same, for each deck's own FX RACK chains (deck + KIT A-D)
    // FX step lanes (bit n = step n), saved with the session; uiFxStep = step playing now
    std::atomic<uint32_t> fxSeqMask[Params::numFx] {};
    std::atomic<float>* pMute[Params::numDecks] {};
    std::atomic<float>* pSolo[Params::numDecks] {};
    float muteGain[Params::numDecks] { 1.f, 1.f, 1.f, 1.f };
    std::atomic<int> uiFxStep { -1 };
private:
    float fxImpactSm[Params::numFx] {};
    float fxImpactBlock[Params::numFx] {};
    std::vector<bool> deckFx;
    std::array<bd::KitPlayer, Params::numDecks> kits;
    std::atomic<float> *pKit[Params::numDecks] {}, *pKitLen[Params::numDecks] {}, *pKitTrack[Params::numDecks] {}, *pRoute[Params::numDecks] {},
        *pGainD[Params::numDecks] {}, *pSyncD[Params::numDecks] {}, *pTrimD[Params::numDecks] {}, *pPanD[Params::numDecks] {};
    std::atomic<float> *mbOn = nullptr, *mbAmt = nullptr, *mbLow = nullptr, *mbMid = nullptr, *mbHigh = nullptr, *mbClip = nullptr, *mbX1 = nullptr, *mbX2 = nullptr;
    void autoBreakDown();
    juce::String restoredKitFile[Params::numDecks];   // a saved session's kit pattern belongs to this file
    juce::String savedCut[Params::numDecks];          // a reopened session: how its kit was cut (kitCutKey), for the cuts of that file
    juce::String oldCutFile[Params::numDecks];        // a session from before cut versions: its file is cut the old way
    juce::String savedHits[Params::numDecks];         // a reopened session: its kit's slices (kitHits), put back as they were

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeltdeckProcessor)
};
