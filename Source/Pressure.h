#pragma once
// Force Touch trackpad pressure (macOS). JUCE passes pressure only with mouse moves; this also catches the
// pressure changes while the finger stays still. Message thread.
namespace pressure
{
void start();               // once (safe to call again)
float now();                // 0..1 while the trackpad is pressed (stage 1), -1 = no pressure news yet
double lastChangeMs();      // Time::getMillisecondCounterHiRes() of the last pressure event
}
