#include "Pressure.h"
#include <juce_core/juce_core.h>
#import <AppKit/AppKit.h>

namespace pressure
{
static float value = -1.f;
static double lastMs = 0.0;
static id monitor = nil;

void start()
{
    if (monitor != nil) return;
    monitor = [NSEvent addLocalMonitorForEventsMatchingMask: NSEventMaskPressure
                                                    handler: ^NSEvent* (NSEvent* e)
    {
        // stage 0 = released, 1 = a normal click (pressure 0..1), 2 = a deep (force) click: count it as full
        value = e.stage >= 2 ? 1.f : (e.stage == 0 ? 0.f : juce::jlimit (0.f, 1.f, (float) e.pressure));
        lastMs = juce::Time::getMillisecondCounterHiRes();
        return e;
    }];
}

float now() { return value; }
double lastChangeMs() { return lastMs; }
}
