#pragma once
#include <juce_audio_devices/juce_audio_devices.h>

// A second, independent audio device opened by Meltdeck itself.
//  - OUTPUT: mirrors Meltdeck's master output to any device, e.g. "BlackHole 2ch".
//    Any other app (Ableton, OBS, Zoom...) can then record BlackHole like a microphone.
//  - INPUT: captures a mic / audio-interface input that Meltdeck can record or monitor,
//    even when running as a plugin inside a DAW.
class ExternalIO : private juce::AudioIODeviceCallback
{
public:
    ExternalIO();
    ~ExternalIO() override;

    void enable (double preferredSampleRate, const juce::XmlElement* savedState);
    void disable();
    bool isEnabled() const { return enabled; }
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }
    std::unique_ptr<juce::XmlElement> createStateXml() { return deviceManager.createStateXml(); }
    juce::String getStatus() const;

    // Called from the plugin's audio thread
    void pushOutput (const float* l, const float* r, int n);
    int pullInput (float* l, float* r, int n); // returns samples read (rest zero-filled)

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

    struct Ring
    {
        static constexpr int size = 1 << 15;
        juce::AbstractFifo fifo { size };
        juce::AudioBuffer<float> buf { 2, size };
        void reset() { fifo.reset(); }
        void write (const float* l, const float* r, int n);
        int read (float* l, float* r, int n);
    };

    juce::AudioDeviceManager deviceManager;
    Ring toDevice, fromDevice;
    bool enabled = false;
    std::atomic<bool> primed { false };
};
