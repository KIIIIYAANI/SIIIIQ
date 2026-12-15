#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
// A RIGHT-CLICK IS NOT A CLICK (macOS). Every right button press, drag and release (also Ctrl-click and the two-finger
// click) over one of our windows is taken out of the event stream before JUCE sees it: no button, knob, step, list or menu
// item can receive it. When the button is let go, "open" is called with the window and the place of the press, and it may
// only open a menu. (On release, because a menu that opens while the button is held fires the item under the pointer when
// the button comes up.) A right-click while a menu is open closes that menu and picks nothing. Message thread.
namespace rightclick
{
void start (std::function<void (juce::Component& top, juce::Point<int> pos)> open);   // once (safe to call again)
extern bool testOff;   // (tests) let the events through, to prove that the test sees them
extern int taken, passed;   // (tests) right-click events taken out / let through so far
enum class Phase { down, drag, up };
// (tests) puts a real mouse event in the app's queue, at a place in a window
void post (juce::Component& top, juce::Point<int> pos, Phase, bool ctrlLeft = false, bool plainLeft = false);
}
