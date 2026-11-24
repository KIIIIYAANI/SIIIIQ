#include "ExternalIO.h"

void ExternalIO::Ring::write (const float* l, const float* r, int n)
{
    if (fifo.getFreeSpace() < n) return; // drop if consumer is not running
    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    if (n1 > 0) { buf.copyFrom (0, s1, l, n1); buf.copyFrom (1, s1, r, n1); }
    if (n2 > 0) { buf.copyFrom (0, s2, l + n1, n2); buf.copyFrom (1, s2, r + n1, n2); }
    fifo.finishedWrite (n1 + n2);
}

int ExternalIO::Ring::read (float* l, float* r, int n)
{
    const int avail = juce::jmin (n, fifo.getNumReady());
    int s1, n1, s2, n2;
    fifo.prepareToRead (avail, s1, n1, s2, n2);
    if (n1 > 0) { std::memcpy (l, buf.getReadPointer (0, s1), sizeof (float) * (size_t) n1); std::memcpy (r, buf.getReadPointer (1, s1), sizeof (float) * (size_t) n1); }
    if (n2 > 0) { std::memcpy (l + n1, buf.getReadPointer (0, s2), sizeof (float) * (size_t) n2); std::memcpy (r + n1, buf.getReadPointer (1, s2), sizeof (float) * (size_t) n2); }
    fifo.finishedRead (n1 + n2);
    for (int i = avail; i < n; ++i) { l[i] = 0.f; r[i] = 0.f; }
    return avail;
}

ExternalIO::ExternalIO() {}
ExternalIO::~ExternalIO() { disable(); }

void ExternalIO::enable (double preferredSampleRate, const juce::XmlElement* savedState)
{
    if (enabled) return;
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.sampleRate = preferredSampleRate;
    setup.bufferSize = 256;

    // Prefer BlackHole as the default virtual output when nothing was saved
    juce::String preferredOut;
    if (savedState == nullptr)
    {
        deviceManager.getAvailableDeviceTypes();
        if (auto* type = deviceManager.getCurrentDeviceTypeObject())
        {
            type->scanForDevices();
            for (auto& name : type->getDeviceNames (false))
                if (name.containsIgnoreCase ("BlackHole") && name.contains ("2ch")) preferredOut = name;
        }
    }
    deviceManager.initialise (2, 2, savedState, true, preferredOut, savedState == nullptr && preferredOut.isNotEmpty() ? &setup : nullptr);
    if (preferredOut.isNotEmpty() && savedState == nullptr)
    {
        auto s = deviceManager.getAudioDeviceSetup();
        s.outputDeviceName = preferredOut;
        s.sampleRate = preferredSampleRate;
        deviceManager.setAudioDeviceSetup (s, true);
    }
    toDevice.reset();
    fromDevice.reset();
    deviceManager.addAudioCallback (this);
    enabled = true;
}

void ExternalIO::disable()
{
    if (! enabled) return;
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
    enabled = false;
}

juce::String ExternalIO::getStatus() const
{
    if (! enabled) return "Virtual out: off";
    auto* dev = deviceManager.getCurrentAudioDevice();
    if (dev == nullptr) return "Virtual out: no device";
    auto s = deviceManager.getAudioDeviceSetup();
    return "Out: " + s.outputDeviceName + "  In: " + (s.inputDeviceName.isEmpty() ? "none" : s.inputDeviceName)
           + "  @" + juce::String ((int) dev->getCurrentSampleRate());
}

void ExternalIO::audioDeviceAboutToStart (juce::AudioIODevice*)
{
    toDevice.reset();
    fromDevice.reset();
    primed = false;
}

void ExternalIO::pushOutput (const float* l, const float* r, int n)
{
    if (enabled) toDevice.write (l, r, n);
}

int ExternalIO::pullInput (float* l, float* r, int n)
{
    if (! enabled) { juce::FloatVectorOperations::clear (l, n); juce::FloatVectorOperations::clear (r, n); return 0; }
    return fromDevice.read (l, r, n);
}

void ExternalIO::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                   int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    // Input side -> plugin
    if (numIn > 0)
    {
        const float* l = in[0];
        const float* r = numIn > 1 ? in[1] : in[0];
        if (l != nullptr && r != nullptr) fromDevice.write (l, r, numSamples);
    }

    // Plugin -> output side. Wait for a little buffered audio first to absorb jitter between the two clocks.
    if (! primed && toDevice.fifo.getNumReady() >= numSamples * 3) primed = true;
    // If the plugin produces faster than we consume (clock drift), drop the excess.
    while (toDevice.fifo.getNumReady() > numSamples * 8) toDevice.fifo.finishedRead (numSamples);

    if (numOut == 0) return;
    float* l = out[0];
    float* r = numOut > 1 ? out[1] : nullptr;
    if (primed && l != nullptr)
    {
        juce::HeapBlock<float> tmp;
        if (r == nullptr) { tmp.allocate ((size_t) numSamples, true); r = tmp.get(); }
        if (toDevice.read (l, r, numSamples) < numSamples) primed = false;
    }
    else
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], numSamples);
    }
    for (int c = 2; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], numSamples);
}
