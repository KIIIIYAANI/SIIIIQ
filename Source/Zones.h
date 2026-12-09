#pragma once
// The containers of the window: each has a title you drag (onto another container = swap; out of the window = its own
// window), borders you drag to resize, and content that shrinks as a whole when its place is too small (never cut off).
// Included by PluginEditor.h, after DeckStrip.
namespace ui
{
// one part of the open deck (DECK, WAVE, SCREEN, KIT): a plate that holds that deck's controls
class DeckZone : public Plate
{
public:
    DeckZone (const SkinState& s, int z) : Plate (s, juce::Colours::white, 11 + z * 5), zone (z) { rclick::flag (*this); }
    void setStrip (DeckStrip* st)
    {
        strip = st;
        if (st != nullptr) { setAccent (st->getAccent()); setLook (st->getLook()); }
        repaint();
    }
    void paint (juce::Graphics& g) override { Plate::paint (g); if (strip != nullptr) strip->paintZone (g, zone); }
    void mouseDown (const juce::MouseEvent& e) override { if (strip != nullptr && e.mods.isPopupMenu()) strip->mouseDown (e); }
private:
    int zone;
    DeckStrip* strip = nullptr;
};

class ZoneBox : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    static constexpr int titleH = 13, gripW = 14;
    ZoneBox (int z, juce::Component& c) : zone (z), content (c)
    {
        addAndMakeVisible (content);
        addAndMakeVisible (title);
        title.setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        title.setTooltip (juce::String (zoneNames[z]) + ": drag this title onto another container to swap them, or out of the window to give it its own window. "
                          "Double-click: own window / back. Right-click: more");
        rclick::flag (title);
    }
    std::function<void (int zone)> onLayout, onMenu, onToggleWindow;
    std::function<void (int zone, juce::Point<int> screen, bool released)> onDrag;
    std::function<DeckStrip*()> openDeck;   // where a dropped file goes
    std::function<float()> boardScale;      // text in an own window is at least as big as on the board
    bool windowed = false, hot = false, lockedNow = false;

    static std::vector<juce::Point<int>> minSizes (int z)
    {
        switch (z)
        {
            case zTop:    return { { 1460, 92 }, { 930, 190 }, { 560, 290 } };
            case zDeck:   return { { 214, 244 }, { 132, 590 } };
            case zWave:   return { { 560, 200 } };
            case zScreen: return { { 560, 236 }, { 340, 350 } };
            case zKit:    return { { 960, 290 } };
            case zCards:  return { { 1080, 96 }, { 1080, 216 }, { 350, 300 } };
            default:      return { { 700, 22 } };
        }
    }
    void resized() override { relayout(); }
    void relayout()
    {
        auto r = getLocalBounds();
        if (r.isEmpty()) return;
        title.setBounds (zoneIsBar (zone) ? r.removeFromLeft (gripW) : r.removeFromTop (titleH));
        const float w = (float) juce::jmax (1, r.getWidth()), h = (float) juce::jmax (1, r.getHeight());
        float want = 1.f, best = 0.f;
        if (windowed) want = juce::jmax (boardScale != nullptr ? boardScale() : 1.f, 0.85f * juce::jmin (w / zoneNatW[zone], h / zoneNatH[zone]));
        for (auto m : minSizes (zone)) best = juce::jmax (best, juce::jmin (w / m.x, h / m.y));
        scale = juce::jlimit (0.1f, 4.f, juce::jmin (want, best));
        if (scale > 0.999f && scale < 1.001f) { scale = 1.f; content.setTransform ({}); content.setBounds (r); }
        else
        {
            content.setTransform (juce::AffineTransform::scale (scale).translated ((float) r.getX(), (float) r.getY()));
            content.setBounds (0, 0, juce::roundToInt (w / scale), juce::roundToInt (h / scale));
        }
        if (onLayout != nullptr) onLayout (zone);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! hot) return;
        g.setColour (ck::orange.withAlpha (0.14f)); g.fillRect (getLocalBounds());
        g.setColour (ck::orange); g.drawRect (getLocalBounds(), 3);
    }
    void setHot (bool h) { if (hot != h) { hot = h; repaint(); } }
    bool isDeckZone() const { return zone == zDeck || zone == zWave || zone == zScreen || zone == zKit; }
    // a track dropped on any part of the open deck loads there
    bool isInterestedInFileDrag (const juce::StringArray&) override { return isDeckZone(); }
    void fileDragEnter (const juce::StringArray&, int, int) override { setHot (true); }
    void fileDragExit (const juce::StringArray&) override { setHot (false); }
    void filesDropped (const juce::StringArray& f, int x, int y) override { setHot (false); if (auto* d = openDeck()) d->filesDropped (f, x, y); }
    bool isInterestedInDragSource (const SourceDetails& sd) override { auto* d = isDeckZone() ? openDeck() : nullptr; return d != nullptr && d->isInterestedInDragSource (sd); }
    void itemDragEnter (const SourceDetails&) override { setHot (true); }
    void itemDragExit (const SourceDetails&) override { setHot (false); }
    void itemDropped (const SourceDetails& sd) override { setHot (false); if (auto* d = openDeck()) d->itemDropped (sd); }

    const int zone;
    juce::Component& content;
    float scale = 1.f;

    struct Title : public juce::Component, public juce::SettableTooltipClient
    {
        Title (ZoneBox& b) : box (b) { setRepaintsOnMouseActivity (true); }
        void paint (juce::Graphics& g) override
        {
            const bool over = isMouseOver() || moving;
            const auto c = over ? ck::orange : ck::stencil.withAlpha (0.75f);
            auto r = getLocalBounds().toFloat();
            g.setColour (c);
            if (zoneIsBar (box.zone))
            {
                for (int k = -2; k <= 2; ++k)
                    for (int q = 0; q < 2; ++q) if (r.getHeight() > 26.f || std::abs (k) < 2) g.fillRect (r.getX() + 3.f + q * 4.f, r.getCentreY() + k * 5.f - 1.f, 2.f, 2.f);
                return;
            }
            for (int k = 0; k < 3; ++k) for (int q = 0; q < 2; ++q) g.fillRect (r.getX() + 8.f + k * 4.f, r.getCentreY() - 3.f + q * 4.f, 2.f, 2.f);
            g.setFont (ck::mono (9.5f));
            g.drawText (zoneNames[box.zone], r.withTrimmedLeft (24.f), juce::Justification::centredLeft, false);
            if (over) g.drawText (box.windowed ? "double-click: back in the main window" : box.lockedNow ? "locked" : "drag: move    double-click: own window", r.withTrimmedRight (10.f), juce::Justification::centredRight, false);
        }
        void mouseDown (const juce::MouseEvent& e) override { moving = false; if (e.mods.isPopupMenu() && box.onMenu) box.onMenu (box.zone); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || box.lockedNow || box.windowed || (! moving && e.getDistanceFromDragStart() < 6)) return;
            moving = true;
            if (box.onDrag) box.onDrag (box.zone, e.getScreenPosition(), false);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! moving) return;
            moving = false;
            repaint();
            if (box.onDrag) box.onDrag (box.zone, e.getScreenPosition(), true);
        }
        void mouseDoubleClick (const juce::MouseEvent&) override { if (! box.lockedNow && box.onToggleWindow) box.onToggleWindow (box.zone); }
        ZoneBox& box;
        bool moving = false;
    } title { *this };
};

// the gap between two containers: drag it to resize them
class ZoneBorder : public juce::Component
{
public:
    std::function<void (int px, bool start)> onDrag;
    std::function<void()> onDone;
    bool row = false;
    ZoneBorder() { setRepaintsOnMouseActivity (true); }
    void setRow (bool r) { row = r; setMouseCursor (r ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor); }
    void paint (juce::Graphics& g) override
    {
        if (! isMouseOverOrDragging()) return;
        g.setColour (ck::orange.withAlpha (0.8f));
        g.fillRoundedRectangle (row ? getLocalBounds().toFloat().withSizeKeepingCentre (2.5f, getHeight() - 8.f) : getLocalBounds().toFloat().withSizeKeepingCentre (getWidth() - 8.f, 2.5f), 1.f);
    }
    // (positions from the parent: the border itself moves while you drag it)
    int at (const juce::MouseEvent& e) const { const auto p = e.getEventRelativeTo (getParentComponent()).getPosition(); return row ? p.x : p.y; }
    void mouseDown (const juce::MouseEvent& e) override { from = at (e); if (onDrag) onDrag (0, true); }
    void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (at (e) - from, false); }
    void mouseUp (const juce::MouseEvent&) override { if (onDone) onDone(); }
private:
    int from = 0;
};

// a container in its own window (for a second screen). Closing the window puts it back
class ZoneWindow : public juce::DocumentWindow
{
public:
    struct Root : public juce::Component, public juce::DragAndDropContainer
    {
        Root (MeltdeckEditor& e, ZoneBox& b) : editor (e), box (b)
        {
            setOpaque (true);
            setWantsKeyboardFocus (true);
            addAndMakeVisible (box);
            addAndMakeVisible (guard);
        }
        void paint (juce::Graphics& g) override { g.fillAll (ink); }
        void resized() override { box.setTransform ({}); box.setBounds (getLocalBounds().reduced (4)); box.relayout(); guard.setBounds (getLocalBounds()); }
        // the same keys as the main window
        bool keyPressed (const juce::KeyPress& k) override { return onKey != nullptr && onKey (k); }
        bool keyStateChanged (bool down) override { return onKeyState != nullptr && onKeyState (down); }
        std::function<bool (const juce::KeyPress&)> onKey;
        std::function<bool (bool)> onKeyState;
        MeltdeckEditor& editor;
        ZoneBox& box;
        RightClickGuard guard { *this };
        juce::TooltipWindow tips { this, 700 };
    };
    ZoneWindow (MeltdeckEditor& e, ZoneBox& b, juce::LookAndFeel& l)
        : juce::DocumentWindow ("SIIIIQ  " + juce::String (zoneNames[b.zone]), ink, juce::DocumentWindow::allButtons, true), root (e, b)
    {
        setLookAndFeel (&l);
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (260, 80, 8000, 6000);
        setContentNonOwned (&root, false);
    }
    ~ZoneWindow() override { clearContentComponent(); setLookAndFeel (nullptr); }
    void closeButtonPressed() override { if (onClose != nullptr) onClose(); }
    void moved() override { juce::DocumentWindow::moved(); if (onMoved) onMoved(); }
    void resized() override { juce::DocumentWindow::resized(); if (onMoved) onMoved(); }
    std::function<void()> onClose, onMoved;
    Root root;
};
} // namespace ui
