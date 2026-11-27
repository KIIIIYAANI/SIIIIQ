#include "SystemAudio.h"
#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
 #import <CoreAudio/AudioHardwareTapping.h>
 #import <CoreAudio/CATapDescription.h>
 #define SIIQ_HAS_TAPS 1
#else
 #define SIIQ_HAS_TAPS 0
#endif

struct SystemAudio::Impl
{
    static constexpr int ringSize = 1 << 16;
    juce::AbstractFifo fifo { ringSize };
    juce::AudioBuffer<float> ring { 2, ringSize };
    double tapRate = 48000.0, hostRate = 48000.0, readPos = 0.0;
    AudioObjectID tap = kAudioObjectUnknown, agg = kAudioObjectUnknown;
    AudioDeviceIOProcID proc = nullptr;
    std::atomic<bool> primed { false };

    void write (const float* l, const float* r, int n)
    {
        if (fifo.getFreeSpace() < n) return;   // reader stalled: drop
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        if (n1 > 0) { ring.copyFrom (0, s1, l, n1); ring.copyFrom (1, s1, r, n1); }
        if (n2 > 0) { ring.copyFrom (0, s2, l + n1, n2); ring.copyFrom (1, s2, r + n1, n2); }
        fifo.finishedWrite (n1 + n2);
    }
};

SystemAudio::SystemAudio() : impl (std::make_unique<Impl>()) {}
SystemAudio::~SystemAudio() { stop(); }

bool SystemAudio::isSupported()
{
#if SIIQ_HAS_TAPS
    if (@available (macOS 14.2, *)) return true;
#endif
    return false;
}

juce::String SystemAudio::getStatus() const { return status; }

bool SystemAudio::start (double hostRate)
{
    if (running.load()) return true;
    impl->hostRate = hostRate > 0 ? hostRate : 48000.0;
#if SIIQ_HAS_TAPS
    if (@available (macOS 14.2, *))
    {
        // leave this app's own sound out of the tap
        NSMutableArray<NSNumber*>* exclude = [NSMutableArray array];
        {
            pid_t pid = getpid();
            AudioObjectID me = kAudioObjectUnknown;
            UInt32 sz = sizeof (me);
            AudioObjectPropertyAddress a { kAudioHardwarePropertyTranslatePIDToProcessObject, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
            if (AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, sizeof (pid), &pid, &sz, &me) == noErr && me != kAudioObjectUnknown)
                [exclude addObject: @(me)];
        }
        CATapDescription* desc = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses: exclude];
        desc.name = @"STEM SIIQ computer audio";
        desc.privateTap = YES;
        desc.muteBehavior = CATapUnmuted;
        if (AudioHardwareCreateProcessTap (desc, &impl->tap) != noErr || impl->tap == kAudioObjectUnknown)
        { status = "macOS did not allow the tap (System Settings > Privacy > Audio Capture)"; return false; }

        // the tap's format (its sample rate)
        {
            AudioStreamBasicDescription f {};
            UInt32 sz = sizeof (f);
            AudioObjectPropertyAddress a { kAudioTapPropertyFormat, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
            if (AudioObjectGetPropertyData (impl->tap, &a, 0, nullptr, &sz, &f) == noErr && f.mSampleRate > 0) impl->tapRate = f.mSampleRate;
        }
        // a private aggregate device that holds only the tap
        NSString* uid = [[NSUUID UUID] UUIDString];
        NSDictionary* d = @{ @kAudioAggregateDeviceNameKey: @"STEM SIIQ tap", @kAudioAggregateDeviceUIDKey: uid,
                             @kAudioAggregateDeviceIsPrivateKey: @YES, @kAudioAggregateDeviceTapAutoStartKey: @YES,
                             @kAudioAggregateDeviceTapListKey: @[ @{ @kAudioSubTapUIDKey: desc.UUID.UUIDString, @kAudioSubTapDriftCompensationKey: @YES } ] };
        if (AudioHardwareCreateAggregateDevice ((__bridge CFDictionaryRef) d, &impl->agg) != noErr)
        { AudioHardwareDestroyProcessTap (impl->tap); impl->tap = kAudioObjectUnknown; status = "Could not open the tap device"; return false; }

        impl->fifo.reset(); impl->primed = false; impl->readPos = 0.0;
        Impl* im = impl.get();
        const OSStatus e = AudioDeviceCreateIOProcIDWithBlock (&impl->proc, impl->agg, nil,
            ^(const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp*, AudioBufferList*, const AudioTimeStamp*)
            {
                if (in == nullptr || in->mNumberBuffers == 0) return;
                float l[1024], r[1024];
                const AudioBuffer& b0 = in->mBuffers[0];
                if (in->mNumberBuffers >= 2)   // non-interleaved
                {
                    const int n = juce::jmin (1024, (int) (b0.mDataByteSize / sizeof (float)));
                    const float* a = (const float*) b0.mData; const float* b = (const float*) in->mBuffers[1].mData;
                    im->write (a, b != nullptr ? b : a, n);
                }
                else
                {
                    const int ch = juce::jmax (1, (int) b0.mNumberChannels);
                    const int n = juce::jmin (1024, (int) (b0.mDataByteSize / sizeof (float)) / ch);
                    const float* x = (const float*) b0.mData;
                    if (x == nullptr) return;
                    for (int i = 0; i < n; ++i) { l[i] = x[i * ch]; r[i] = x[i * ch + (ch > 1 ? 1 : 0)]; }
                    im->write (l, r, n);
                }
            });
        if (e != noErr || AudioDeviceStart (impl->agg, impl->proc) != noErr)
        { stop(); status = "Could not start the tap"; return false; }
        running = true;
        status = "Recording what the computer plays";
        return true;
    }
#endif
    status = "Needs macOS 14.2 or later (or use a loopback device on External Input)";
    return false;
}

void SystemAudio::stop()
{
#if SIIQ_HAS_TAPS
    if (@available (macOS 14.2, *))
    {
        if (impl->agg != kAudioObjectUnknown)
        {
            if (impl->proc != nullptr) { AudioDeviceStop (impl->agg, impl->proc); AudioDeviceDestroyIOProcID (impl->agg, impl->proc); impl->proc = nullptr; }
            AudioHardwareDestroyAggregateDevice (impl->agg);
            impl->agg = kAudioObjectUnknown;
        }
        if (impl->tap != kAudioObjectUnknown) { AudioHardwareDestroyProcessTap (impl->tap); impl->tap = kAudioObjectUnknown; }
    }
#endif
    running = false;
    status = "Off";
}

int SystemAudio::pull (float* l, float* r, int n)
{
    juce::FloatVectorOperations::clear (l, n);
    juce::FloatVectorOperations::clear (r, n);
    if (! running.load()) return 0;
    auto& im = *impl;
    const double step = im.tapRate / im.hostRate;
    // wait for ~20 ms of audio before the first read (a cushion against jitter)
    if (! im.primed) { if (im.fifo.getNumReady() < (int) (0.02 * im.tapRate) + 4) return 0; im.primed = true; }
    int done = 0;
    for (; done < n; ++done)
    {
        const int need = (int) (im.readPos + step) + 2;
        if (im.fifo.getNumReady() < need) { im.primed = false; break; }
        int s1, n1, s2, n2;
        im.fifo.prepareToRead (2, s1, n1, s2, n2);
        const int i0 = s1, i1 = n1 >= 2 ? s1 + 1 : s2;
        const float f = (float) im.readPos;
        l[done] = im.ring.getSample (0, i0) + (im.ring.getSample (0, i1) - im.ring.getSample (0, i0)) * f;
        r[done] = im.ring.getSample (1, i0) + (im.ring.getSample (1, i1) - im.ring.getSample (1, i0)) * f;
        im.readPos += step;
        const int adv = (int) im.readPos;
        if (adv > 0) { im.fifo.finishedRead (adv); im.readPos -= adv; }
    }
    // keep the delay short: if far behind, skip ahead
    if (im.fifo.getNumReady() > (int) (0.25 * im.tapRate)) im.fifo.finishedRead (im.fifo.getNumReady() - (int) (0.05 * im.tapRate));
    return done;
}
