#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

// COMPUTER AUDIO: records what the computer plays (a video, a call, a movie clip) through a macOS audio tap
// (macOS 14.2 or later). Nothing runs until you pick the Computer Audio source; then macOS asks once for
// permission. STEM SIIQ's own output is left out of the tap, so it never records itself.
class SystemAudio
{
public:
    SystemAudio();
    ~SystemAudio();
    static bool isSupported();                 // macOS 14.2+
    bool start (double hostRate);              // message thread; false (and status says why) if it can't
    void stop();                               // message thread
    bool isRunning() const { return running.load(); }
    juce::String getStatus() const;
    int pull (float* l, float* r, int n);      // audio thread: samples read (rest zero-filled), at hostRate

    struct Impl;
private:
    std::unique_ptr<Impl> impl;
    std::atomic<bool> running { false };
    juce::String status { "Off" };
};
