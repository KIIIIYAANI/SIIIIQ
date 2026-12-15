#include "RightClick.h"
#import <AppKit/AppKit.h>

namespace rightclick
{
bool testOff = false;
int taken = 0, passed = 0;
static id monitor = nil;
static std::function<void (juce::Component&, juce::Point<int>)> opener;
static juce::Component::SafePointer<juce::Component> pressedTop;
static juce::Point<int> pressedAt;
static bool rightHeld = false, ctrlHeld = false, menuWasOpen = false;

// the window of ours under the event (nullptr: a title bar, a file dialog, the DAW's own windows)
static juce::Component* topAt (NSEvent* e, juce::Point<int>& pos)
{
    if (e.window == nil) return nullptr;
    for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
    {
        auto* peer = juce::ComponentPeer::getPeer (i);
        NSView* view = (__bridge NSView*) peer->getNativeHandle();
        if (view == nil || view.window != e.window) continue;
        const NSPoint p = [view convertPoint: e.locationInWindow fromView: nil];
        if (! NSPointInRect (p, view.bounds)) continue;
        NSView* frame = e.window.contentView.superview != nil ? e.window.contentView.superview : e.window.contentView;
        NSView* hit = [frame hitTest: frame.superview != nil ? [frame.superview convertPoint: e.locationInWindow fromView: nil] : e.locationInWindow];
        if (hit != nil && ! [hit isDescendantOf: view] && ! [view isDescendantOf: hit]) continue;   // something else lies over it
        auto& c = peer->getComponent();
        const double y = view.isFlipped ? p.y : view.bounds.size.height - p.y;
        pos = c.getLocalPoint (nullptr, peer->localToGlobal (juce::Point<float> ((float) p.x, (float) y))).roundToInt();
        return &c;
    }
    return nullptr;
}

// one of our own windows (not a plug-in view inside a DAW's window)
static bool ownWindow (NSEvent* e)
{
    for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
        if (NSView* v = (__bridge NSView*) juce::ComponentPeer::getPeer (i)->getNativeHandle(); v != nil && e.window != nil && v.window == e.window && e.window.contentView == v) return true;
    return false;
}

static void press (juce::Component* top, juce::Point<int> pos)
{
    const bool onMenu = top->getName() == "menu";   // (JUCE's name for a pop-up menu's window)
    pressedTop = onMenu ? nullptr : top;
    pressedAt = pos;
    menuWasOpen = juce::PopupMenu::dismissAllActiveMenus();
}

static void release()
{
    auto go = [t = pressedTop, p = pressedAt] { if (t != nullptr && t->isShowing() && opener) opener (*t, p); };
    pressedTop = nullptr;
    if (menuWasOpen) juce::Timer::callAfterDelay (60, go);   // the old menu closes first
    else juce::MessageManager::callAsync (go);
}

void start (std::function<void (juce::Component&, juce::Point<int>)> open)
{
    opener = std::move (open);
    if (monitor != nil) return;
    const NSEventMask mask = NSEventMaskRightMouseDown | NSEventMaskRightMouseDragged | NSEventMaskRightMouseUp
                           | NSEventMaskLeftMouseDown | NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp;
    monitor = [NSEvent addLocalMonitorForEventsMatchingMask: mask handler: ^NSEvent* (NSEvent* e)
    {
        if (testOff) return e;
        juce::Point<int> pos;
        switch (e.type)
        {
            case NSEventTypeRightMouseDown:
                if (auto* top = topAt (e, pos)) { rightHeld = true; press (top, pos); ++taken; return nil; }
                break;
            case NSEventTypeRightMouseDragged:
                if (rightHeld || ownWindow (e)) { ++taken; return nil; }   // (also one that began outside)
                break;
            case NSEventTypeRightMouseUp:
                if (rightHeld) { rightHeld = false; release(); ++taken; return nil; }
                if (ownWindow (e)) { ++taken; return nil; }
                break;
            case NSEventTypeLeftMouseDown:
                ctrlHeld = false;
                if ((e.modifierFlags & NSEventModifierFlagControl) != 0)
                    if (auto* top = topAt (e, pos); top != nullptr && top->getName() != "menu")   // (Ctrl still down: a menu item can be picked)
                    { ctrlHeld = true; press (top, pos); ++taken; return nil; }
                break;
            case NSEventTypeLeftMouseDragged:
                if (ctrlHeld) { ++taken; return nil; }
                break;
            case NSEventTypeLeftMouseUp:
                if (ctrlHeld) { ctrlHeld = false; release(); ++taken; return nil; }
                break;
            default: break;
        }
        if (e.type == NSEventTypeRightMouseDown || e.type == NSEventTypeRightMouseDragged || e.type == NSEventTypeRightMouseUp
            || (e.modifierFlags & NSEventModifierFlagControl) != 0) ++passed;
        return e;
    }];
}

void post (juce::Component& top, juce::Point<int> pos, Phase ph, bool ctrlLeft, bool plainLeft)
{
    auto* peer = top.getPeer();
    if (peer == nullptr) return;
    NSView* view = (__bridge NSView*) peer->getNativeHandle();
    const auto lp = peer->globalToLocal (top.localPointToGlobal (pos.toFloat()));
    const NSPoint p = [view convertPoint: NSMakePoint (lp.x, view.isFlipped ? lp.y : view.bounds.size.height - lp.y) toView: nil];
    const bool left = ctrlLeft || plainLeft;
    const NSEventType ty = ph == Phase::down ? (left ? NSEventTypeLeftMouseDown : NSEventTypeRightMouseDown)
                         : ph == Phase::drag ? (left ? NSEventTypeLeftMouseDragged : NSEventTypeRightMouseDragged)
                                             : (left ? NSEventTypeLeftMouseUp : NSEventTypeRightMouseUp);
    NSEvent* e = [NSEvent mouseEventWithType: ty location: p modifierFlags: ctrlLeft ? NSEventModifierFlagControl : 0
                                   timestamp: [NSProcessInfo processInfo].systemUptime windowNumber: view.window.windowNumber
                                     context: nil eventNumber: 0 clickCount: 1 pressure: 1.0f];
    [NSApp postEvent: e atStart: NO];
}
}
