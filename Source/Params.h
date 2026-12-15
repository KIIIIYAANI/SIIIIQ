#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace Params
{
constexpr int numDecks = 4;
constexpr int numCues  = 8;

inline juce::String d (int deck, const char* name) { return "d" + juce::String (deck + 1) + "_" + name; }
constexpr int numMacros = 16;
inline juce::String macroID (int deck, int m) { return "d" + juce::String (deck + 1) + "_mc" + juce::String (m + 1); }

// Musical lengths in beats (quarter notes) used as magnetic detents: 1/64 note ... 8 bars
inline const double beatDetents[] { 1.0 / 16, 1.0 / 8, 1.0 / 4, 1.0 / 2, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0 };
inline const double beatDetentsDotted[] { 3.0 / 16, 3.0 / 8, 3.0 / 4, 1.5, 3.0 };

// Exact logarithmic range so every doubling (1/16 -> 1/8 -> 1/4 ...) gets the same knob travel
inline juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float a, float b, float t) { return a * std::pow (b / a, t); },
             [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); } };
}
inline const juce::StringArray sliceCounts { "4", "8", "16", "32" };
inline const int               sliceN[]    { 4, 8, 16, 32 };
// Finger-drum slicing: where the pads' slices come from, how long each hit plays, how hits are triggered
inline const juce::StringArray sliceModes { "Grid", "Transients", "Track", "Hot Cues" };
inline const juce::StringArray hitLens    { "To Next", "1/32", "1/16", "1/8", "1/4", "1/2", "1 Bar", "2 Bars", "Hold" };
inline const double            hitLenBeats[] { -1.0, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 1.0e9 };
constexpr int hitLenToNext = 0, hitLenHold = 8;
inline const juce::StringArray hitModes   { "One-Shot", "Gate" };
// Time stretch: the deck runs at a multiple of the master tempo (pitch kept with KEY on), still grid-locked
inline const juce::StringArray stretchNames { "1/4x", "1/2x", "3/4x", "1x", "1.5x", "2x", "4x" };
inline const double stretchFactor[] { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0 };
constexpr int maxSlices = 64;
// one quantize per deck for hot cues and slice hits: Off, or the next 1/64 note ... 4 bars
inline const juce::StringArray hitQuants  { "Off", "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars" };
inline const double            hitQuantBeats[] { 0.0, 0.0625, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
inline const juce::StringArray hitVoiceModes { "Mono (choke)", "Poly" };
// Laptop keys play pads: each half of the keyboard is a 4x4 pad grid (MPC order: bottom row = pads 1-4)
inline const juce::StringArray keyDecks { "Deck 1", "Deck 2", "Deck 3", "Deck 4" };
constexpr int keyMidiChannel = 16;     // keys arrive as notes on this channel, so MIDI Learn works with them too
inline const char* keyLeft  = "zxcvasdfqwer1234";
inline const char* keyRight = "m,./jkl;uiop7890";
inline const juce::StringArray tdModes    { "Tape Stop", "Wobble", "Half Time", "Warp", "Rewind" };
inline const juce::StringArray cueModes   { "Trigger", "Gate" };
// TRACK EQ: 8 bands. Type per band: 4 low cut, 0 low shelf, 1 bell, 2 high shelf, 3 high cut (bd::Biquad types)
constexpr int numEqBands = 8;
inline const int   eqBandType[numEqBands] { 4, 0, 1, 1, 1, 1, 2, 3 };
inline const float eqBandHz[numEqBands]   { 30.f, 90.f, 250.f, 700.f, 2000.f, 5000.f, 10000.f, 18000.f };
inline const float eqBandQ[numEqBands]    { 0.707f, 0.707f, 1.f, 1.f, 1.f, 1.f, 0.707f, 0.707f };
inline const bool  eqBandOn[numEqBands]   { false, true, true, true, true, true, true, false };
inline const juce::StringArray launchNames { "Off", "1 Bar", "1/2", "1/4", "1/8", "1/16", "2 Bars", "4 Bars" };   // (new sizes go at the end: saved sessions keep their index)
inline const double            launchBeats[] { 0.0, 4.0, 2.0, 1.0, 0.5, 0.25, 8.0, 16.0 };   // "1 Bar" follows the time signature
// time signature: clicks per bar and the click's length in beats (x/8 clicks on eighths); bar = units * unitBeats
inline const juce::StringArray timeSigNames { "4/4", "3/4", "2/4", "5/4", "6/8", "7/8", "12/8" };
inline const int               timeSigUnits[] { 4, 3, 2, 5, 6, 7, 12 };
inline const double            timeSigUnitBeats[] { 1.0, 1.0, 1.0, 1.0, 0.5, 0.5, 0.5 };
inline double barBeatsFor (int sig) { const int s = juce::jlimit (0, 6, sig); return timeSigUnits[s] * timeSigUnitBeats[s]; }
inline const juce::StringArray quantModes { "Off", "1/16", "1/8", "1/4", "1 Beat", "1 Bar" };
inline const float             quantBeats[] { 0.f, 0.25f, 0.5f, 1.f, 1.f, 4.f };
inline const juce::StringArray glitchModes { "Any Glitch", "Stutter", "Reverse", "Oct Up", "Oct Down", "Dropout", "Jump", "Mash" };
inline const juce::StringArray gatePatterns { "Straight", "Trance A", "Trance B", "Offbeat", "Random" };
// Stems: 0 vocals, 1 drums, 2 bass (<230 Hz, no vocals/drums), 3 music (230 Hz-20 kHz, no vocals/drums)
constexpr int numStems = 4;
inline const char* stemNames[]   { "Vocals", "Drums", "Bass", "Music" };
inline const char* stemShort[]   { "VOX", "DRM", "BASS", "MUS" };
inline const char* stemVolIDs[]  { "svVox", "svDrm", "svBas", "svMus" };
inline const char* stemMuteIDs[] { "smVox", "smDrm", "smBas", "smMus" };
constexpr float stemCrossoverHz = 230.f;
inline const char* fxPrefixes[] { "pd", "ds", "gt", "ml", "fz", "pp", "rv" };
inline const char* fxNames[] { "PitchDist", "Distort", "Gate", "Melt", "Freeze", "PingPong", "Reverb" };
constexpr int numFx = 7;
// Each FX unit can hit any mix of targets: 0 = Master (every deck), 1..4 = that deck only (an insert)
constexpr int numFxTargets = 5;
inline const char* fxTargetShort[] { "M", "1", "2", "3", "4" };
inline juce::String targetID (int fx, int t) { return juce::String (fxPrefixes[fx]) + "_t" + fxTargetShort[t]; }
inline juce::String fxSeqID (int fx) { return juce::String (fxPrefixes[fx]) + "_seq"; }

// Step sequencer: 16 steps; lanes per deck, one lane per FX unit
constexpr int numSteps = 16;
enum Lane { laneStutter = 0, laneRepeat, laneGlitch, laneChop, laneRev, laneMash, numLanes };
inline const char* laneNames[] { "STUTTER", "REPEAT", "GLITCH", "CHOP", "REV", "MASH" };
inline const juce::StringArray seqRates { "1/32", "1/16", "1/8", "1/4" };
inline const double seqRateBeats[] { 0.125, 0.25, 0.5, 1.0 };
// Pattern length: 1 to 32 bars. Steps = bars x steps per bar (up to 32 bars of 1/32 notes)
inline const juce::StringArray seqLens { "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars", "32 Bars" };
inline const int seqLenBars[] { 1, 2, 4, 8, 16, 32 };
constexpr int maxSeqSteps = 32 * 32;
inline int seqStepCount (int lenIdx, int rateIdx)
{
    return juce::jlimit (1, maxSeqSteps, (int) std::round (seqLenBars[juce::jlimit (0, 5, lenIdx)] * 4.0 / seqRateBeats[juce::jlimit (0, 3, rateIdx)]));
}
// the launch grid size in beats: the bar sizes follow the time signature
inline double launchBeatsFor (int li, int sig)
{
    li = juce::jlimit (0, launchNames.size() - 1, li);
    if (li == 1) return barBeatsFor (sig);
    if (li == 6) return 2.0 * barBeatsFor (sig);
    if (li == 7) return 4.0 * barBeatsFor (sig);
    return launchBeats[li];
}
// Routing: each deck feeds the master bus or another deck (through that deck's inserts, mute and solo)
inline const juce::StringArray routeNames { "Master", "Deck 1", "Deck 2", "Deck 3", "Deck 4" };
inline const juce::StringArray recFormats { "WAV 24-bit", "MP3 320 kbps", "AAC 320 kbps" };
inline const juce::StringArray recSources { "Plugin/App Input", "External Input", "Master (Resample)", "Computer Audio", "Deck 1", "Deck 2", "Deck 3", "Deck 4" };   // (new ones at the end)

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto fl = [&] (String id, String name, float lo, float hi, float def, float skewCentre = -1.f)
    {
        NormalisableRange<float> r (lo, hi);
        if (skewCentre > 0) r.setSkewForCentre (skewCentre);
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def));
    };
    auto beats = [&] (String id, String name, float lo, float hi, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, logRange (lo, hi), def)); };
    auto bl = [&] (String id, String name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto ch = [&] (String id, String name, const StringArray& c, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };

    // Master
    fl ("bpm", "Master BPM", 60.f, 200.f, 120.f);
    bl ("hostSync", "Follow Host Tempo", true);
    fl ("mgain", "Master Gain", 0.f, 2.f, 1.f, 0.7f);

    // Recorder
    ch ("recTarget", "Record Target Deck", StringArray { "Deck 1", "Deck 2", "Deck 3", "Deck 4" }, 0);
    ch ("recSource", "Record Source", recSources, 0);
    bl ("recQuant", "Record Bar Quantize", true);
    ch ("recFormat", "Record Format", recFormats, 1);
    bl ("rec", "Record", false);
    fl ("inMon", "Input Monitor", 0.f, 1.f, 0.f);
    fl ("inGain", "Record Input Gain", -24.f, 24.f, 0.f);   // dB: the level going into REC (and the monitor and meter)
    // Takes: record the master mix and every armed deck at once, sample-aligned, one file each
    bl ("take", "Record Take", false);
    bl ("takeMaster", "Take Includes Master", true);
    // Launch: PLAY waits for the next boundary of this size on the master clock (Off = at once), and starts from the
    // deck's START marker. Pause to start: a paused deck goes back to its START marker
    ch ("launchQ", "Play Launch Grid", launchNames, 1);
    bl ("pauseToStart", "Pause Returns To Start", true);
    bl ("metro", "Metronome", false);                             // CLICK: a click on the master tempo (not recorded, not sent to virtual out)
    ch ("timeSig", "Time Signature", timeSigNames, 0);

    for (int i = 0; i < numDecks; ++i)
    {
        String p = "Deck " + String (i + 1) + " ";
        fl (d (i, "gain"),  p + "Gain", 0.f, 2.f, 1.f, 0.7f);
        fl (d (i, "trim"),  p + "Track Gain", -24.f, 24.f, 0.f);   // dB, before the deck VOLUME: brings a quiet or loud file to level
        fl (d (i, "pan"),   p + "Pan", -1.f, 1.f, 0.f);
        fl (d (i, "pitch"), p + "Pitch", -24.f, 24.f, 0.f);
        fl (d (i, "rate"),  p + "Rate", 0.25f, 4.f, 1.f, 1.f);
        bl (d (i, "sync"),  p + "Tempo Sync", true);
        fl (d (i, "sbpm"),  p + "Sample BPM", 40.f, 240.f, 120.f);
        bl (d (i, "keylock"), p + "Keylock", true);
        bl (d (i, "rev"),   p + "Reverse", false);
        bl (d (i, "wrap"),  p + "Loop Sample", true);
        ch (d (i, "cueMode"), p + "Cue Mode", cueModes, 0);
        ch (d (i, "slices"),  p + "Slices", sliceCounts, 2);
        bl (d (i, "pads"),     p + "Slice Pads", false);          // pads 1-8 play slices instead of hot cues
        ch (d (i, "sliceMode"), p + "Slice By", sliceModes, 0);
        bl (d (i, "sliceSnap"), p + "Snap Transients To Grid", true);  // transient slices start on the nearest 1/16
        beats (d (i, "sliceGrid"), p + "Slice Space", 1.f / 16, 8.f, 0.5f);      // how far apart slices are
        beats (d (i, "sliceRange"), p + "Slice Range", 1.f / 4, 128.f, 16.f);   // how far from cue 1 to look for slices
        fl (d (i, "seqFill"), p + "Scatter Fill", 0.f, 1.f, 0.7f);              // how many steps DICE fills
        ch (d (i, "stretch"), p + "Time Stretch", stretchNames, 3);            // plays the deck slower / faster on the grid
        ch (d (i, "hitLen"),   p + "Hit Length", hitLens, 0);
        ch (d (i, "hitMode"),  p + "Hit Trigger", hitModes, 0);
        ch (d (i, "hitQ"),     p + "Hit Quantize", hitQuants, 0);
        ch (d (i, "hitVoices"), p + "Hit Voices", hitVoiceModes, 0);
        bl (d (i, "hitVel"),   p + "Hit Velocity", true);
        bl (d (i, "loop"),    p + "Loop", false);
        beats (d (i, "loopLen"), p + "Loop Length", 1.f / 16, 128.f, 4.f);   // up to 32 bars
        bl (d (i, "repeat"),  p + "Repeat", false);
        bl (d (i, "repKit"),  p + "Repeat Cuts Kit", true);
        bl (d (i, "stutKit"), p + "Stutter Cuts Kit", true);
        bl (d (i, "chopKit"), p + "Chop Cuts Kit", true);
        bl (d (i, "glitchKit"), p + "Glitch Cuts Kit", true);
        // ... and the loop (track) part: off = the effect only cuts the kit (MACROS AUDIO: LOOP / KIT / BOTH)
        bl (d (i, "repLoop"),  p + "Repeat Cuts Loop", true);
        bl (d (i, "stutLoop"), p + "Stutter Cuts Loop", true);
        bl (d (i, "chopLoop"), p + "Chop Cuts Loop", true);
        bl (d (i, "glitchLoop"), p + "Glitch Cuts Loop", true);
        beats (d (i, "repLen"), p + "Repeat Length", 1.f / 16, 4.f, 0.25f);
        bl (d (i, "chop"),    p + "Chop", false);
        beats (d (i, "chopRate"), p + "Chop Step", 1.f / 16, 4.f, 0.5f);
        beats (d (i, "chopLen"), p + "Chop Length", 1.f / 8, 128.f, 4.f);   // how far from the playhead it cuts from
        fl (d (i, "chopPos"), p + "Chop Position", -1.f, 1.f, -0.5f);    // -1 behind playhead, 0 around it, +1 ahead
        fl (d (i, "filter"), p + "Filter", -1.f, 1.f, 0.f);   // DJ filter: left = low pass, right = high pass
        bl (d (i, "stutter"), p + "Stutter", false);
        beats (d (i, "stutRate"), p + "Stutter Rate", 1.f / 16, 2.f, 0.25f);
        fl (d (i, "stutRoll"), p + "Stutter Roll", 0.f, 1.f, 0.f);       // speeds the stutter up while held
        fl (d (i, "stutDecay"), p + "Stutter Decay", 0.f, 1.f, 0.15f);   // each repeat a little quieter
        bl (d (i, "seq"), p + "Sequencer", false);
        ch (d (i, "seqRate"), p + "Sequencer Step", seqRates, 1);
        ch (d (i, "seqLen"), p + "Sequencer Length", seqLens, 0);
        bl (d (i, "seqRec"), p + "Sequencer Record Pads", false);      // pads / keys / MIDI hits are written into the steps
        bl (d (i, "seqTrack"), p + "Track Under Slices", false);       // off: a slice pattern replaces the track
        bl (d (i, "mute"), p + "Mute", false);
        bl (d (i, "solo"), p + "Solo", false);
        bl (d (i, "arm"), p + "Arm For Take", false);          // this deck gets its own file in a take
        bl (d (i, "quant"), p + "Quantize Jumps", true);
        beats (d (i, "jumpQ"), p + "Jump Grid", 1.f / 8, 128.f, 4.f);   // 1/32 note ... 32 bars
        bl (d (i, "glitch"),  p + "Glitch", false);
        fl (d (i, "glitchAmt"), p + "Glitch Chance", 0.f, 1.f, 0.6f);
        ch (d (i, "glitchMode"), p + "Glitch Mode", glitchModes, 0);
        beats (d (i, "glitchGrid"), p + "Glitch Step", 1.f / 32, 1.f, 0.25f);
        beats (d (i, "glitchLen"), p + "Glitch Length", 1.f / 8, 128.f, 1.f);   // window the glitches are taken from (mirrors Chop Len)
        fl (d (i, "glitchPos"), p + "Glitch Position", -1.f, 1.f, -0.5f);    // window placement (mirrors Chop Pos)
        fl (d (i, "mash"), p + "Data Mash", 0.f, 1.f, 0.f);                  // datamosh corruption on every glitch hit
        beats (d (i, "glitchSize"), p + "Glitch Size", 1.f / 128, 0.25f, 1.f / 32);
        bl (d (i, "kit"), p + "Breakdown Kit", false);                   // the breakdown rows play (replacing the track)
        ch (d (i, "kitLen"), p + "Breakdown Length", seqLens, 2);
        bl (d (i, "kitTrack"), p + "Track Under Kit", false);
        ch (d (i, "route"), p + "Output To", routeNames, 0);
        // LOOP VOL: the loop's own level. KIT VOL: the kit's own level. TRACK EQ: 8 bands on all of the deck's output.
        // FX > LOOP / FX > KIT: the deck's FX rack inserts run on the loop, the kit, or both
        fl (d (i, "loopVol"), p + "Loop Volume", 0.f, 2.f, 1.f);
        fl (d (i, "kitVol"), p + "Kit Volume", 0.f, 2.f, 1.f);
        bl (d (i, "loopAud"), p + "Loop Audio On", true);   // LOOP on / off: the loop (track) part is heard or not, LOOP VOL kept
        bl (d (i, "eqOn"), p + "Track EQ On", true);
        fl (d (i, "eqOut"), p + "Track EQ Output", -12.f, 12.f, 0.f);
        for (int b = 0; b < numEqBands; ++b)
        {
            const juce::String bp = "eq" + juce::String (b + 1), bn = p + "EQ " + juce::String (b + 1) + " ";
            bl (d (i, (bp + "On").toRawUTF8()), bn + "On", eqBandOn[b]);
            fl (d (i, (bp + "Hz").toRawUTF8()), bn + "Freq", 20.f, 20000.f, eqBandHz[b], 1000.f);
            fl (d (i, (bp + "Db").toRawUTF8()), bn + "Gain", -15.f, 15.f, 0.f);
            fl (d (i, (bp + "Q").toRawUTF8()), bn + "Q", 0.3f, 8.f, eqBandQ[b], 1.2f);
        }
        bl (d (i, "loopFx"), p + "FX Rack On Loop", true);
        // LOOP <> KIT duck: one part dips under the other (sidechain), by Amount
        ch (d (i, "lkDuck"), p + "Loop / Kit Duck", juce::StringArray { "Off", "Loop under Kit", "Kit under Loop" }, 0);
        fl (d (i, "lkDuckAmt"), p + "Loop / Kit Duck Amount", 0.f, 1.f, 0.6f);
        bl (d (i, "kitFx"), p + "FX Rack On Kit", true);
        // FX M / S: which part of the stereo goes through the deck's FX, for the loop and the kit on their own.
        // Mid = L + R (the centre), Side = L - R (the width). The part switched off skips the FX (it stays dry)
        bl (d (i, "loopFxM"), p + "FX On Loop Mid", true);
        bl (d (i, "loopFxS"), p + "FX On Loop Side", true);
        bl (d (i, "kitFxM"), p + "FX On Kit Mid", true);
        bl (d (i, "kitFxS"), p + "FX On Kit Side", true);
        fl (d (i, "duck"), p + "Duck Under Target", 0.f, 1.f, 0.6f);
        // duck SHAPE (the cable duck and the LOOP / KIT duck): attack, hold, release (ms) and knee (dB)
        fl (d (i, "dkAtk"),  p + "Duck Attack",  0.5f, 100.f, 4.f, 10.f);
        fl (d (i, "dkHold"), p + "Duck Hold",    0.f, 500.f, 0.f, 80.f);
        fl (d (i, "dkRel"),  p + "Duck Release", 20.f, 1000.f, 160.f, 200.f);
        fl (d (i, "dkKnee"), p + "Duck Knee",    0.f, 24.f, 6.f);   // pickwhip: this deck is pressed under the deck it feeds (3 bands)            // Master, or into another deck's inserts
        bl (d (i, "tdist"),   p + "Time Distort", false);
        ch (d (i, "tdMode"),  p + "Time Distort Mode", tdModes, 0);
        fl (d (i, "tdDepth"), p + "Time Distort Depth", 0.f, 1.f, 0.5f);
        for (int s = 0; s < 4; ++s)
        {
            fl (d (i, stemVolIDs[s]), p + stemNames[s] + " Volume", 0.f, 1.25f, 1.f);
            bl (d (i, stemMuteIDs[s]), p + stemNames[s] + " Mute", false);
        }
    }

    // Master FX
    bl ("pd_on", "PitchDist On", false);
    fl ("pd_semi", "PitchDist Semitones", -24.f, 24.f, -5.f);
    fl ("pd_jit", "PitchDist Jitter", 0.f, 1.f, 0.3f);
    fl ("pd_mix", "PitchDist Mix", 0.f, 1.f, 1.f);

    bl ("ds_on", "Distort On", false);
    fl ("ds_drive", "Distort Drive", 0.f, 1.f, 0.5f);
    fl ("ds_crush", "Distort Crush", 0.f, 1.f, 0.f);
    fl ("ds_mix", "Distort Mix", 0.f, 1.f, 1.f);

    bl ("gt_on", "Gate On", false);
    beats ("gt_rate", "Gate Rate", 1.f / 16, 4.f, 0.25f);
    ch ("gt_pat", "Gate Pattern", gatePatterns, 1);
    fl ("gt_depth", "Gate Depth", 0.f, 1.f, 1.f);

    bl ("ml_on", "Melt On", false);
    fl ("ml_amt", "Melt Amount", 0.f, 1.f, 0.5f);
    fl ("ml_wob", "Melt Wobble", 0.f, 1.f, 0.4f);
    fl ("ml_mix", "Melt Mix", 0.f, 1.f, 1.f);

    bl ("fz_on", "Freeze On", false);
    fl ("fz_size", "Freeze Size", 0.f, 1.f, 0.4f);
    fl ("fz_jit", "Freeze Jitter", 0.f, 1.f, 0.3f);
    fl ("fz_mix", "Freeze Mix", 0.f, 1.f, 1.f);

    bl ("pp_on", "PingPong On", false);
    beats ("pp_time", "PingPong Time", 1.f / 16, 8.f, 0.75f);
    fl ("pp_fb", "PingPong Feedback", 0.f, 0.95f, 0.5f);
    fl ("pp_mix", "PingPong Mix", 0.f, 1.f, 0.4f);

    bl ("rv_on", "Reverb On", false);
    fl ("rv_size", "Reverb Size", 0.f, 1.f, 0.7f);
    fl ("rv_damp", "Reverb Damping", 0.f, 1.f, 0.4f);
    fl ("rv_mix", "Reverb Mix", 0.f, 1.f, 0.35f);

    for (int f = 0; f < numFx; ++f)
    {
        for (int t = 0; t < numFxTargets; ++t)
            bl (targetID (f, t), String (fxNames[f]) + (t == 0 ? String (" On Master") : " On Deck " + String (t)), t == 0);
        bl (fxSeqID (f), String (fxNames[f]) + " Sequenced", false);
    }
    ch ("fxSeqRate", "FX Sequencer Step", seqRates, 1);
    // Squash: 3-band master compressor + clipper
    bl ("mb_on", "Squash On", false);
    fl ("mb_amt", "Squash Amount", 0.f, 1.f, 0.4f);
    fl ("mb_low", "Squash Low", -12.f, 12.f, 0.f);
    fl ("mb_mid", "Squash Mid", -12.f, 12.f, 0.f);
    fl ("mb_high", "Squash High", -12.f, 12.f, 0.f);
    fl ("mb_clip", "Squash Clip", 0.f, 1.f, 0.f);
    fl ("mb_x1", "Squash Low/Mid", 60.f, 500.f, 160.f, 160.f);
    fl ("mb_x2", "Squash Mid/High", 1000.f, 10000.f, 3000.f, 3000.f);
    ch ("keysLeft",  "Keyboard Left Pads",  keyDecks, 0);
    ch ("keysRight", "Keyboard Right Pads", keyDecks, 1);
    // FX RACK chains (see Rack.h): 5 buses (MAIN, Deck 1-4) x 8 slots; each slot: on, mix and 4 knobs (0..1, the device
    // maps them). The device in each slot is session state, not a parameter.
    // buses 5..20: KIT A-D of each deck (rk::kitBus)
    for (int b = 0; b < 5 + 4 * numDecks; ++b)
        for (int q = 0; q < 8; ++q)
        {
            const String pre = "rk" + String (b) + "_" + String (q) + "_";
            const String bn = b == 0 ? String ("Rack Main") : b < 5 ? "Rack Deck " + String (b)
                                     : "Rack D" + String ((b - 5) / 4 + 1) + " Kit " + String::charToString ((juce_wchar) ('A' + (b - 5) % 4));
            const String nm = bn + " Slot " + String (q + 1);
            bl (pre + "on", nm + " On", true);
            fl (pre + "mix", nm + " Mix", 0.f, 1.f, 1.f);
            for (int k = 1; k <= 4; ++k) fl (pre + "k" + String (k), nm + " Knob " + String (k), 0.f, 1.f, 0.5f);
        }

    // MACROS: 16 per deck. Each one moves the parameters linked to it (the links are session state, see Macros)
    for (int dk = 0; dk < numDecks; ++dk)
        for (int m = 0; m < numMacros; ++m)
            fl (macroID (dk, m), "Deck " + String (dk + 1) + " Macro " + String (m + 1), 0.f, 1.f, 0.f);

    return l;
}
} // namespace Params
