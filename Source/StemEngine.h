#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

struct SampleData;

// Native, in-process stem separation (htdemucs, run through Apple's CoreML on the GPU / Neural Engine).
// No Python. The network is a CoreML model converted once from the Demucs weights (Tools/export_coreml.py);
// the spectrogram, inverse spectrogram and segment blending are done here exactly as Demucs does them.
//
// Separation is progressive: 7.8 s segments are processed starting at the playhead and moving forward,
// and each finished stretch of the track is marked ready in SampleData::stemReady straight away,
// so the deck can use stems there within about a second while the rest is still being separated.
class StemEngine
{
public:
    StemEngine();
    ~StemEngine();

    static juce::File modelPackage();     // <engine folder>/models/htdemucs.mlpackage
    static bool available() { return modelPackage().isDirectory(); }

    // Load (and on first use compile) the model. Cheap after the first call.
    bool load (juce::String& err);

    // Fills target.stems[0..3] = Vocals, Drums, Bass (<crossover), Music (>crossover) from target.buffer.
    // target must already have its stem buffers allocated and cleared and its readiness flags set up
    // (SampleData::prepareProgressiveStems). playhead() returns the deck position in source samples and
    // steers which part gets separated next. Returns false on error or when shouldExit() becomes true.
    bool separate (SampleData& target,
                   std::function<double()> playhead,
                   std::function<bool()> shouldExit,
                   std::function<void (float)> progress,
                   juce::String& err);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
