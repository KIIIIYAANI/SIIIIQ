#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include "Deck.h"
#include "StemEngine.h"

// Separates stems in the background, natively through CoreML (StemEngine), progressively from the playhead.
// Falls back to the old Python Demucs install only if the CoreML model is missing. Output is Meltdeck's four stems:
//   Vocals | Drums | Bass (<230 Hz of everything else) | Music (230 Hz-20 kHz of everything else)
// Results are cached in ~/Music/Meltdeck/Stems/<track>_<hash>/ so a file is only separated once,
// and the stem WAVs there can be dragged straight into Ableton.
class StemSeparator : private juce::Thread
{
public:
    using DoneFn = std::function<void (int deck, SampleData* original, std::shared_ptr<SampleData> withStems)>;
    explicit StemSeparator (DoneFn onDone);
    ~StemSeparator() override;

    enum State { idle = 0, queued, running, building, done, failed };

    static juce::File engineFolder();
    static juce::File pythonExe();
    static bool engineInstalled() { return pythonExe().existsAsFile(); }
    static juce::File cacheDirFor (const juce::File& source);
    static bool isCached (const juce::File& source);

    // ---- Auto-delete ----
    // Stem folders are stamped when they're created and deleted once older than the retention time
    // (4 / 6 / 12 / 24 hours, or 0 = never). The setting lives in the engine folder, shared by app and plugin.
    static constexpr int retentionChoices[] { 4, 6, 12, 24, 0 };
    static juce::File stemsRoot();
    static bool getAutoStems();               // separate automatically when a track loads (default on)
    static void setAutoStems (bool on);
    static int  getRetentionHours();
    static void setRetentionHours (int hours);
    static int  cleanupExpired (const juce::File& keep = {});   // returns number of folders deleted
    static int  deleteAllStems (const juce::File& keep = {});
    static juce::Time createdTime (const juce::File& stemDir);
    juce::File activeDir() const { const juce::ScopedLock sl (lock); return currentDir; }

    void request (int deck, std::shared_ptr<SampleData> sample);
    std::function<double (int deck)> playheadOf;   // deck position in source samples; steers progressive separation
    static void restoreKitOther (SampleData&);   // kitOther from the saved Bass / Music stems and the full-range bass
    static bool nativeAvailable() { return StemEngine::available(); }
    int getState (int deck) const { return state[deck].load(); }
    float getProgress (int deck) const { return progress[deck].load(); }
    juce::String getMessage (int deck) const;

private:
    void run() override;
    bool runDemucs (int deck, const SampleData& src, const juce::File& outDir, juce::String& err);
    std::shared_ptr<SampleData> build (const SampleData& src, const juce::File& demucsDir, const juce::File& outDir, juce::String& err);
    std::shared_ptr<SampleData> loadSplit (const SampleData& src, const juce::File& outDir, juce::String& err);
    std::shared_ptr<SampleData> copyOf (const SampleData& src) const;
    bool loadStereo (const juce::File& f, const SampleData& src, juce::AudioBuffer<float>& dest, juce::String& err);
    void writeSplit (const SampleData& s, const juce::File& outDir);
    void post (int deck, std::shared_ptr<SampleData> original, std::shared_ptr<SampleData> result);
    StemEngine engine;

    struct Job { int deck; std::shared_ptr<SampleData> sample; };
    DoneFn onDone;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    juce::CriticalSection lock;
    std::deque<Job> jobs;
    juce::String messages[Params::numDecks];
    std::atomic<int> state[Params::numDecks];
    std::atomic<float> progress[Params::numDecks];
    juce::AudioFormatManager formats;
    juce::File currentDir;
};
