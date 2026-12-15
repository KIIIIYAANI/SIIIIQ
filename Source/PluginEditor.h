#pragma once
#include <set>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "Skin.h"
#include "UiProfile.h"

namespace ui
{
// Repaint gate: the editor sets these each tick. Screens redraw only when sound, a setting, or the mouse changed.
inline juce::uint64 uiSig = 0;        // hash of every parameter value
inline juce::uint32 uiSigTick = 0;    // counts the editor ticks
inline bool uiMouseMoved = false;     // the mouse moved during the last half second
// Rotary knob that shows its value inside; click (without dragging) to type a value, alt-click to reset
// Closes a pop-up entry box when the user clicks anywhere outside it (Return and Esc still work too)
struct ClickAwayCloser : public juce::MouseListener
{
    ClickAwayCloser (juce::Component& c, std::function<void()> f) : watched (&c), onAway (std::move (f))
    { juce::Desktop::getInstance().addGlobalMouseListener (this); }
    ~ClickAwayCloser() override { juce::Desktop::getInstance().removeGlobalMouseListener (this); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (watched == nullptr || ! watched->isVisible() || ! onAway) return;
        if (e.eventComponent == watched.getComponent() || watched->isParentOf (e.eventComponent)) return;
        auto f = onAway;
        juce::MessageManager::callAsync (f);
    }
    juce::Component::SafePointer<juce::Component> watched;
    std::function<void()> onAway;
};

// KNOB VALUES while a knob turns: the name and value always show in the status bar at the bottom of the main window.
// 1 (default) = also in a pop-up right over the knob, 0 = only in the status bar (MENU > Knob values)
inline int valueTipMode = 1;
inline juce::String knobReadout;          // the last knob value shown in the status bar
inline juce::uint32 knobReadoutUntil = 0; // shown until then (ms counter)

// RIGHT-CLICK = MENUS ONLY. A right-click (or Ctrl-click) never presses, turns or toggles a control: it opens that
// control's menu (more features and settings). The guard sits over the whole window and takes every right-click,
// except on parts flagged as "rclick" (their own right-click is a menu). Elsewhere it opens: a menu set with
// rclick::setMenu, the knob / switch menu (type a value, back to default), or the menu of the nearest flagged part.
namespace rclick
{
inline void flag (juce::Component& c) { c.getProperties().set ("rclick", true); }
void setMenu (juce::Component& c, std::function<void()> fn);
bool callMenu (juce::Component& c);
// the one way in for a right-click in any window: opens the menu of the part at p, and does nothing else
void open (juce::Component& top, juce::Point<int> p);
}
std::unique_ptr<juce::Component> guardedPopup (std::unique_ptr<juce::Component>);   // a pop-up's content, right-click guarded
class RightClickGuard : public juce::Component
{
public:
    explicit RightClickGuard (juce::Component& root);
    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override;
    // a part's own right-click had nothing at that place: the menu of the nearest flagged part above it
    static void toParent (juce::Component& from, const juce::MouseEvent& e);
    juce::Component* targetAt (juce::Point<int> p);   // the part under p (without the guard)
    bool takes (juce::Point<int> p);                  // (tests) a right-click at p is taken by the guard
    std::function<void (juce::Component&)> onParamMenu;
    static inline bool resolving = false;             // rclick::open looks for the part: every guard is out of the way
private:
    juce::Component& root;
    bool probing = false;
};

class Knob : public juce::Slider
{
public:
    Knob() : juce::Slider (RotaryHorizontalVerticalDrag, NoTextBox) {}
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    juce::String tipName() const;     // popupName, or the start of the hover help
    void flashValue();                // show the name and value for a moment (a controller knob or the wheel moved it)
    juce::String shownTip() const { return tip != nullptr && tip->isVisible() ? tip->name + "  " + tip->text : juce::String(); }   // (tests)
    std::function<void()> onClickToType;
    std::function<bool()> learnActive;
    std::function<bool()> magnetOn;
    double defaultValue = 0.0;
    std::vector<double> detents;      // values the knob clings to
    std::vector<bool> majorDetent;
    double snapValue (double attemptedValue, DragMode) override;
    juce::String popupName;           // shown with the value in the pop-up while the knob turns
    void valueChanged() override;
    // TYPE A VALUE: every knob. A click without a drag opens a small box over the knob (Return sets it, Esc cancels).
    // Knobs with their own typing (onClickToType) use theirs. Text like "1/16", "2 BARS", "HP 40%" or a plain number works
    void startTyping();
    double valueFromTyped (const juce::String& t);
    bool isTyping() const { return typer != nullptr; }
    void typeAndCommit (const juce::String& t) { setValue (valueFromTyped (t), juce::sendNotificationSync); }   // (tests)
    ~Knob() override;
private:
    bool dragged = false, resetClick = false, turning = false;
    int typeTicket = 0;               // a pending "open the box" after one click (a double-click cancels it)
    std::unique_ptr<juce::TextEditor> typer;
    std::unique_ptr<ClickAwayCloser> clickAway;
    void finishTyping (bool commit);
    // the pop-up over a knob while it turns: its name and value, in the skin's look
    struct ValueTip : public juce::Component, private juce::Timer
    {
        juce::String name, text;
        ValueTip() { setInterceptsMouseClicks (false, false); setAlwaysOnTop (true); }
        void paint (juce::Graphics&) override;
        void timerCallback() override { stopTimer(); setVisible (false); }
        void hideSoon() { startTimer (900); }
        void stayUp() { stopTimer(); }
    };
    std::unique_ptr<ValueTip> tip;
    void showTip();
};

// A labelled control bound to one parameter; picks knob / toggle / menu from the parameter type.
class ParamControl : public juce::Component
{
public:
    ParamControl (MeltdeckProcessor&, const juce::String& paramID, const juce::String& label, juce::Colour accent);
    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    int target;
    juce::String pid;                                  // parameter ID
    juce::RangedAudioParameter* param = nullptr;
    bool isToggle() const { return button != nullptr; }
    juce::TextButton* getButton() { return button.get(); }
    juce::ComboBox* getCombo() { return combo.get(); }
    Knob* getKnob() { return slider.get(); }
    void setLabelVisible (bool v) { label.setVisible (v); resized(); }
    void setLabelSize (float px) { if (std::abs (px - labelPx) < 0.01f) return; labelPx = px; label.setFont (bold (px)); resized(); }

private:
    void startTyping();
    void finishTyping (bool commit);
    MeltdeckProcessor& proc;
    juce::Label label;
    float labelPx = 9.f;
    std::unique_ptr<Knob> slider;
    std::unique_ptr<juce::TextButton> button;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::TextEditor> typer;
    std::unique_ptr<ClickAwayCloser> clickAway;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sa;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> ba;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> ca;
};

class Scope : public juce::Component
{
public:
    Scope (const ScopeBuffer& b, juce::Colour c) : buf (b), col (c) {}
    void paint (juce::Graphics&) override;
private:
    const ScopeBuffer& buf;
    juce::Colour col;
};

// LOOP CLOCK of a deck: where the deck is in its loop, to time the next sequence (on this deck or another one).
// One loop wide: the kit pattern when KIT ON (DRUMS page), else the LOOP when it is on, else 1 bar of the master clock.
// Bars as blocks, beats as ticks, the part played so far filled, the playhead, the beat now lit, and the countdown to
// the end. A cued pattern shows where it will take over (at the kit's CUE timing). (Class name kept from the spectrogram.)
class Spectro : public juce::Component, public juce::SettableTooltipClient
{
public:
    Spectro (MeltdeckProcessor& p, int d, juce::Colour c);
    void paint (juce::Graphics&) override;
    void tick();
    double loopBeats() const;
    double phase() const { return frac; }   // 0..1 through the loop (tests)
    int columnsDrawn = 0;   // repaints while it moved (tests)
private:
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour col;
    double frac = 0.0, lenBeats = 4.0, barBeats = 4.0, cueFrac = -1.0;
    int pat = -1, cued = -1, mode = 0;   // mode 0 = 1 bar clock, 1 = LOOP, 2 = kit pattern
    bool live = false;
    int lastPx = -1, lastBeat = -1;
};

class ArtView : public juce::Component
{
public:
    ArtView (MeltdeckProcessor& p, int d, const SkinState& s) : proc (p), deck (d), skin (s) {}
    void paint (juce::Graphics&) override;
    // drag the art onto another deck: that deck gets the same track (a duplicate). A plain click passes to the deck.
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    bool dragging = false;
    MeltdeckProcessor& proc;
    int deck;
    const SkinState& skin;
};

// One-sided waveform: bars rise from the baseline, coloured by frequency or stacked by stem;
// beat grid, chop window, loop, cues; six zoom levels from the whole track down to 1 bar.
class Waveform : public juce::Component, public juce::SettableTooltipClient
{
public:
    Waveform (MeltdeckProcessor& p, int deck, const SkinState& s) : proc (p), deck (deck), skin (s) { rclick::flag (*this); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    int sliceLineAt (float x, float y) const;   // the slice line under the mouse (-1 = none)
    int sliceDrag = -1;                          // dragging this slice line (Shift: the whole set)
    bool sliceDragAll = false;
    double sliceLast = 0.0;
    double zoom = 0.0;   // 0 = whole track ... 5 = 1 bar (a gesture can stop between two steps)
    void mouseMagnify (const juce::MouseEvent&, float scale) override;                              // pinch
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;   // two fingers up / down, or a wheel
    void zoomBy (double octaves);          // + = closer (1 = twice as close)
    std::function<void()> onZoom;          // a gesture changed the zoom: the ZOOM knob follows
    bool kitTab = false;   // the deck shows its KIT tab (the screen modes apply there)
    static constexpr double zoomBeats[] { 0.0, 128.0, 64.0, 32.0, 16.0, 4.0 };
private:
public:
    bool getView (double& v0, double& v1) const;
private:
    void paintLive (juce::Graphics&, juce::Rectangle<float>);   // KIT ON: the kit's live scrolling scope
    void paintTrack (juce::Graphics&, juce::Rectangle<float>);  // the track waveform (zoom, grid, loop, cues, playhead)
    void ditherOver (juce::Graphics&, juce::Rectangle<float>, double fadeT, float duck);
    int kitScreen() const;      // KIT ON: 1 = split, 2 = ghost
    double scrubFrom = 0.0;
    int liveZoom = 3;            // the kit scope's span (2 beats): close up, to see the hits
    int wheelAxis = 0; juce::uint32 wheelAt = 0;   // one scroll gesture, one direction
    bool ignoreClick = false;
    int lastKitStep = -1;
    bool kitOn() const { return proc.apvts.getRawParameterValue (Params::d (deck, "kit"))->load() > 0.5f; }
    static float trackShare() { return 0.5f; }   // KIT ON: the track waveform's share of the height (top)
    void seekTo (float x, bool exact = false);
    MeltdeckProcessor& proc;
    int deck;
    const SkinState& skin;
    bool loopDrag = false;
    double dragBeat0 = 0.0, loopMoved = 0.0;
    double enterMs[2] { -1.0e9, -1.0e9 }, quietSince[2] { 0.0, 0.0 };
    juce::Image ghostImg;                 // KIT ghost mode: cached grey track
    juce::Image barsImg;                  // the waveform bars, made again only when the view / stems / volumes change
    juce::String barsKey;
    juce::uint32 ghostAt = 0;
    bool wasKit = false;   // split scope: when KIT / LOOP came in
};

// Big tempo readout. Drag to change, click to type, right-click for x2 / /2.
// Deck version: number = the sample's grid BPM, lamp = SYNC (click it), bottom = tempo it actually plays at
// (green when it matches the master).
class BigBpm : public juce::Component, public juce::SettableTooltipClient
{
public:
    BigBpm (MeltdeckProcessor&, int deck /* -1 = master */, juce::Colour accent);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    juce::RangedAudioParameter* param() const;
    bool showsMaster() const;
    juce::Rectangle<float> lampArea() const;
    void setBpm (double v);
    void startTyping();
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour accent;
    double dragStartValue = 0.0;
    bool dragged = false, gesture = false;
    std::unique_ptr<juce::TextEditor> typer;
    std::unique_ptr<ClickAwayCloser> clickAway;
};

// DUCK SHAPE: a small panel (in a call-out) with DEPTH, ATTACK, HOLD, RELEASE and KNEE, and a picture of one dip
class DuckPanel : public juce::Component, private juce::Timer
{
public:
    struct Row { juce::String name; std::function<float()> get; std::function<void (float)> set; std::function<juce::String()> text; };
    struct Shape { float depth, atkMs, holdMs, relMs, knee01; };
    DuckPanel (juce::String t, std::vector<Row> r, std::function<Shape()> sh, juce::Colour c) : title (std::move (t)), rows (std::move (r)), shape (std::move (sh)), col (c)
    {
        for (auto& rw : rows)
        {
            auto* sl = sliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox));
            sl->setRange (0.0, 1.0);
            sl->setValue (rw.get(), juce::dontSendNotification);
            sl->setColour (juce::Slider::thumbColourId, col);
            sl->setColour (juce::Slider::trackColourId, col.withAlpha (0.6f));
            sl->setColour (juce::Slider::backgroundColourId, ck::inkC);
            sl->setDoubleClickReturnValue (false, 0.0);
            auto* set = &rw;
            sl->onValueChange = [this, sl, set] { set->set ((float) sl->getValue()); repaint(); };
            addAndMakeVisible (sl);
        }
        setSize (300, 92 + 26 * (int) rows.size());
        startTimerHz (10);   // a MIDI controller or the menu may change them too
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10).withTrimmedTop (86);
        for (auto* sl : sliders) sl->setBounds (r.removeFromTop (26).withTrimmedLeft (72).withTrimmedRight (64));
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (ck::slateLo);
        auto r = getLocalBounds().reduced (10);
        g.setColour (ck::paper); g.setFont (ck::mono (11.f));
        g.drawText (title, r.removeFromTop (14), juce::Justification::centredLeft);
        // one dip: gain (top = no dip) over time
        auto gr = r.removeFromTop (66).reduced (0, 4).toFloat();
        g.setColour (ck::screen); g.fillRoundedRectangle (gr, 3.f);
        const auto s = shape();
        const float span = juce::jmax (60.f, (s.atkMs + s.holdMs + s.relMs * 2.5f) * 1.15f);
        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float t = span * i / 120.f;
            float e;
            if (t < s.atkMs) e = t / juce::jmax (0.1f, s.atkMs);
            else if (t < s.atkMs + s.holdMs) e = 1.f;
            else e = std::exp (-(t - s.atkMs - s.holdMs) / juce::jmax (1.f, s.relMs * 0.35f));
            const float soft = e * e * (3.f - 2.f * e);
            const float gain = 1.f - s.depth * (e + (soft - e) * s.knee01);
            const float x = gr.getX() + gr.getWidth() * i / 120.f, y = gr.getY() + 4.f + (gr.getHeight() - 8.f) * (1.f - gain);
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (col); g.strokePath (p, juce::PathStrokeType (1.8f));
        g.setColour (ck::stencil.withAlpha (0.7f)); g.setFont (ck::mono (8.5f));
        g.drawText (juce::String (juce::roundToInt (span)) + " ms", gr.reduced (4.f, 2.f), juce::Justification::bottomRight);
        auto lr = getLocalBounds().reduced (10).withTrimmedTop (86);
        g.setFont (ck::mono (9.5f));
        for (auto& rw : rows)
        {
            auto row = lr.removeFromTop (26);
            g.setColour (ck::stencil); g.drawText (rw.name, row.removeFromLeft (70), juce::Justification::centredLeft);
            g.setColour (ck::phos); g.drawText (rw.text(), row.removeFromRight (62), juce::Justification::centredRight);
        }
    }
private:
    void timerCallback() override
    {
        bool ch = false;
        for (size_t i = 0; i < rows.size(); ++i)
            if (! sliders[(int) i]->isMouseButtonDown() && std::abs (sliders[(int) i]->getValue() - rows[i].get()) > 1.0e-4)
            { sliders[(int) i]->setValue (rows[i].get(), juce::dontSendNotification); ch = true; }
        if (ch) repaint();
    }
    juce::String title;
    std::vector<Row> rows;
    std::function<Shape()> shape;
    juce::Colour col;
    juce::OwnedArray<juce::Slider> sliders;
};

// SLICE START: a close view of one slice's sound. Drag the lit line (or use the nudge keys) to move where the slice
// starts; its end stays. The dim line is where the analysis cut it. Mouse wheel zooms.
class SliceStartPanel : public juce::Component, private juce::Timer
{
public:
    // SLICE EDIT: start, end (length) and the slice's own band. The view shows the source through that band (what sits on
    // those frequencies), the overview above it the whole track. Wheels: ZOOM, CENTRE (Hz), RADIUS (octaves), LENGTH
    SliceStartPanel (MeltdeckProcessor&, int deck, int row, int hit, juce::Colour, std::function<void()> hear);
    ~SliceStartPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    void zoomAt (juce::Point<float> p, double times);   // the point under the fingers stays
    bool keyPressed (const juce::KeyPress&) override;   // left / right: the slice before / after; up / down: the rank
    // go to another slice without closing the editor (the title's arrows, its menu, the arrow keys)
    void goTo (int row, int hit);
    void stepSlice (int dir);
    void stepRank (int dir);
    int currentRow() const { return row; }
    int currentHit() const { return hit; }
    // (tests)
    Knob& centreKnob() { return centreK; }
    Knob& radiusKnob() { return radiusK; }
    Knob& lengthKnob() { return lenK; }
    Knob& stemKnob (int i) { return stemK[i]; }
    int filteredFor() const { return (int) filtKeyHp; }
private:
    const bd::Hit* hitNow() const;
    juce::Rectangle<float> titleArea() const { return { 108.f, 4.f, 430.f, 20.f }; }   // click: a menu of every slice
    juce::Rectangle<float> labelOf (const Knob&) const;   // a wheel's name and value (click: type a value)
    void sliceMenu();
    juce::TextButton prevSliceBtn, nextSliceBtn, prevRankBtn, nextRankBtn;
    juce::Rectangle<float> overview() const { return { 10.f, 28.f, (float) getWidth() - 20.f, 34.f }; }
    juce::Rectangle<float> view() const { return { 10.f, 68.f, (float) getWidth() - 20.f, 150.f }; }
    double xToPos (float x) const;
    float posToX (double p) const;
    void apply (double start, double len, bool hearIt);   // start / length (source samples)
    void applyBand();
    void centre();
    void syncKnobs();
    void timerCallback() override;   // the filtered view, a moment after the band changes
    void refilter();
    bd::RowBand shownBand() const;
    MeltdeckProcessor& proc;
    int deck, row, hit;
    juce::Colour col;
    std::function<void()> hear;
    double v0 = 0.0, vLen = 1.0;   // the view (source samples)
    int dragging = 0;              // 1 = start, 2 = end
    bool syncing = false;
    std::vector<float> filt;       // the source (mono) through the band shown
    std::vector<float> ovLo, ovHi; // the overview: min / max of filt per column
    float filtKeyHp = -9.f, filtKeyLp = -9.f;
    Knob zoomK, centreK, radiusK, lenK;
    // STEMS: how much of each stem this slice plays (VOCALS, DRUMS, BASS, MUSIC). RANK SOURCE = its rank's own stem again
    Knob stemK[4];
    juce::TextButton stemsOffBtn { "RANK SOURCE" }, takesBtn { "TAKE LANES" };
    // QUANTIZE: the START, the END and the LENGTH snap to the track's beat grid (Alt while dragging = free)
    juce::TextButton quantBtn { "QUANTIZE 1/16" }, toGridBtn { "PUT ON GRID" };
    double onGrid (double pos, bool free, int dir = 0) const;   // dir: 0 = nearest line, 1 / -1 = the next / previous one
    void syncQuant();
    void quantMenu();
    juce::TextButton stemsGetBtn { "SEPARATE STEMS" };   // no stems yet: split the track (the STEMS knobs need them)
    int shownCan = -1;   // (the STEMS row is made again when the stems come)
public:
    bool stemsKnobsOn() const { return stemK[0].isEnabled(); }
    juce::TextButton& separateStemsButton() { return stemsGetBtn; }
private:
    void applyStems();
    juce::TextButton b10L { "< 10ms" }, b1L { "< 1ms" }, b1R { "1ms >" }, b10R { "10ms >" }, snapBtn { "SNAP TO HIT" }, hearBtn { "HEAR" },
                     resetBtn { "BACK TO CUT" }, bandOffBtn { "RANK BAND" }, setStartBtn { "SET START" }, setEndBtn { "SET END" };
    // a right-click never acts here (this window is not under the main window's guard): menus only
    std::unique_ptr<RightClickGuard> rcGuard;
    juce::uint32 refilterDue = 0;   // when the filtered view is due again (0 = not)
    double shownPlay = -2.0;        // the playhead drawn last (source samples; < 0 = none)
    double playPos() const;         // where this slice plays now (< 0 = it does not)
public:
    double playheadPos() const { return playPos(); }   // (tests)
    void tickNow() { timerCallback(); }                // (tests)
private:
    int setMode = 0;   // SET START (1) / SET END (2) lit: a click in the view puts that marker there; the nudges move it
public:
    juce::TextButton& setStartButton() { return setStartBtn; }   // (tests)
    juce::TextButton& setEndButton() { return setEndBtn; }
    juce::TextButton& quantButton() { return quantBtn; }
    juce::TextButton& toGridButton() { return toGridBtn; }
    juce::TextButton& nudgeRight() { return b10R; }
    bool takesShown() const { return takesBtn.isVisible(); }
    juce::Rectangle<float> viewArea() const { return view(); }
    bool rightClickTaken (juce::Point<int> p) { return rcGuard != nullptr && rcGuard->takes (p); }   // (tests)
    juce::TextButton& nextSliceButton() { return nextSliceBtn; }
    float xOf (double p) const { return posToX (p); }
};

// TAKE LANES: build one slice from takes of the track, stem by stem. Takes (up to 6) are the same length at different
// places; each take shows its 4 stem lanes; click / drag cells to pick which take each stem plays there (Shift = all 4
// stems, Alt = mute that cell). The COMP row on top is what the slice plays
class TakeLanesPanel : public juce::Component, private juce::Timer
{
public:
    TakeLanesPanel (MeltdeckProcessor&, int deck, int row, int hit, juce::Colour);   // row -1 = the deck's running LOOP
    ~TakeLanesPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    // (tests)
    bool addTakeAt (double start);        // source samples (< 0 = right after the last take)
    void pick (int take, int lane, int cell, bool allLanes, bool mute);
    void setCells (int n);
    int numTakes() const { return (int) cur().starts.size(); }
    juce::Rectangle<float> laneRect (int take, int lane) const;
    juce::TextButton& takesOffButton() { return offBtn; }
private:
    static constexpr float lbl = 92.f;
    bool isLoop() const { return row < 0; }
    void refreshLoop();                   // loop mode: the running loop as a slice (its place, takes, stem levels, sound)
    bd::Hit loopHit; bool loopThere = false;
    std::shared_ptr<SampleData> src() const;
    const juce::AudioBuffer<float>& stemBuf (int lane) const;
    bool setTakes (const bd::Takes* t);
    const bd::Hit* hitNow() const;
    bd::Takes cur() const;                // the slice's takes, or one take = the slice as it is
    void commit (const bd::Takes&);
    void rebuild();                       // the waveforms
    void timerCallback() override;
    juce::Rectangle<float> overview() const { return { 10.f, 30.f, (float) getWidth() - 20.f, 40.f }; }
    juce::Rectangle<float> compRow() const { return { lbl, 78.f, (float) getWidth() - lbl - 10.f, 40.f }; }
    juce::Rectangle<float> lanesArea() const { return { lbl, 126.f, (float) getWidth() - lbl - 10.f, (float) getHeight() - 126.f - 62.f }; }
    float laneH() const;
    double ovFrom() const;                // the overview's window (source samples)
    double ovLen() const;
    int cellAt (float x) const;
    MeltdeckProcessor& proc;
    int deck, row, hit;
    juce::Colour col;
    bool can = false;
    std::vector<float> ovLo, ovHi;        // the overview (full mix, mono)
    double ovKeyFrom = -1.0, ovKeyLen = -1.0;
    std::vector<float> pk[bd::Takes::maxTakes][bd::Takes::numLanes];   // peak per column, per take and stem
    std::vector<float> compPk;
    juce::TextButton addBtn { "+ TAKE" }, cellsBtn { "CELLS 16" }, hearBtn { "HEAR" }, offBtn { "TAKES OFF" };
    int dragTake = -1; double dragGrab = 0.0;               // moving a take in the overview
    int paintTake = -1, paintLane = -1, lastCell = -1;       // painting cells (paintLane -1 = all lanes)
    bool paintMute = false;
    double shownPlay = -2.0;
    std::unique_ptr<RightClickGuard> rcGuard;   // a right-click never acts here: menus only
public:
    bool rightClickTaken (juce::Point<int> p) { return rcGuard != nullptr && rcGuard->takes (p); }   // (tests)
};

// SLICE BANK BROWSER: every slice you saved, by category and song. Click = hear it (your speakers only), the star =
// favourite, drag a row into your DAW or onto a deck, right-click for more.
class BankBrowser : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit BankBrowser (MeltdeckProcessor&);
    ~BankBrowser() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void rescan();
    struct Item { juce::File file; juce::String cat, song, label; double secs = 0.0; bool fav = false; };
    int numAll() const { return (int) all.size(); }
    int numShown() const { return (int) shown.size(); }
    int numFav() const { int n = 0; for (auto& i : all) n += i.fav ? 1 : 0; return n; }
    void showFavourites (bool f) { favOnly = f; filter(); }
private:
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int row, bool selected, juce::Component* existing) override;
    void timerCallback() override;
    void filter();
    void toggleFav (int idx);
    void rowMenu (int idx);
    void hear (int idx);
    juce::File favFileFor (const Item&) const;
    struct Row;
    MeltdeckProcessor& proc;
    std::vector<Item> all;
    std::vector<int> shown;
    int cat = -1;                  // -1 = all categories
    bool favOnly = false;
    int playing = -1;              // index into all
    juce::ListBox list { {}, this };
    juce::TextEditor search;
    juce::TextButton allTab { "ALL" }, favTab { juce::CharPointer_UTF8 ("\xe2\x98\x85 FAVOURITES") }, folderBtn { "OPEN FOLDER" }, refreshBtn { "REFRESH" }, stopBtn { "STOP" };
    std::vector<juce::Rectangle<float>> catRects;   // the category list at the left (painted)
    int catCount[bd::numRows] {};
    float lastProg = -2.f;
};

// Top bar: a labelled frame around a group of controls (does not take clicks)
class GroupBox : public juce::Component
{
public:
    GroupBox() { setInterceptsMouseClicks (false, false); getProperties().set ("overlay", true); }
    juce::String title;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f, 4.5f).withTrimmedTop (2.f);
        const auto f = juce::Font (juce::FontOptions (9.5f, juce::Font::bold)).withExtraKerningFactor (0.12f);
        const float tw = f.getStringWidthFloat (title) + 10.f;
        juce::Path p;
        p.addRoundedRectangle (r, 5.f);
        g.setColour (ck::stencil.withAlpha (0.28f));
        g.strokePath (p, juce::PathStrokeType (1.f));
        // the title sits in a gap in the top edge
        auto tr = juce::Rectangle<float> (r.getX() + 8.f, 0.f, tw, 12.f);
        g.setColour (ck::slate); g.fillRect (tr.withHeight (r.getY() + 1.5f).withY (r.getY() - 1.f).reduced (0.f, 0.f));
        g.setColour (ck::stencil.withAlpha (0.9f)); g.setFont (f);
        g.drawText (title, tr.translated (0.f, r.getY() - 6.f), juce::Justification::centred);
    }
};

// Top bar: the master PLAY / PAUSE, big enough to find at a glance
class BigPlayButton : public juce::Button
{
public:
    BigPlayButton() : juce::Button ("PLAY ALL") {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();   // something plays: the button shows PAUSE
        auto r = getLocalBounds().toFloat().reduced (2.f);
        if (down) r.translate (1.f, 1.f);
        const auto lit = juce::Colour (0xff3fd16b);
        g.setColour (ck::shadowCol().withAlpha (0.6f)); g.fillRoundedRectangle (r.translated (2.f * ck::sx(), 3.f), 7.f);
        g.setColour (on ? lit.darker (0.15f) : (over ? ck::slateHi : ck::key)); g.fillRoundedRectangle (r, 7.f);
        g.setColour (on ? lit.brighter (0.4f) : ck::keyEdge); g.drawRoundedRectangle (r.reduced (0.5f), 7.f, 1.2f);
        const auto ink = on ? juce::Colour (0xff0a1a10) : ck::paper;
        auto icon = r.withTrimmedBottom (r.getHeight() * 0.32f).reduced (r.getWidth() * 0.3f, r.getHeight() * 0.14f);
        g.setColour (ink);
        const float s = juce::jmin (icon.getWidth(), icon.getHeight());
        icon = icon.withSizeKeepingCentre (s, s);
        if (on)
        {
            const float bw = s * 0.3f;
            g.fillRoundedRectangle (icon.getX() + s * 0.12f, icon.getY(), bw, s, 2.f);
            g.fillRoundedRectangle (icon.getRight() - s * 0.12f - bw, icon.getY(), bw, s, 2.f);
        }
        else
        {
            juce::Path t;
            t.addTriangle (icon.getX() + s * 0.12f, icon.getY(), icon.getX() + s * 0.12f, icon.getBottom(), icon.getRight(), icon.getCentreY());
            g.fillPath (t);
        }
        g.setFont (juce::Font (juce::FontOptions (12.f, juce::Font::bold)).withExtraKerningFactor (0.08f));
        g.drawText (on ? "PAUSE ALL" : "PLAY ALL", r.removeFromBottom (r.getHeight() * 0.34f).translated (0.f, -2.f), juce::Justification::centred);
    }
};

class InputMeter : public juce::Component
{
public:
    explicit InputMeter (MeltdeckProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
private:
    MeltdeckProcessor& proc;
};

class CuePad : public juce::Component
{
public:
    CuePad (MeltdeckProcessor& p, int deck, int cue);
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void tick();
private:
    MeltdeckProcessor& proc;
    int deck, cue;
    bool down = false;
    int lastSig = -1;
    juce::uint32 lastPaintMs = 0;
};

class ActionButton : public juce::TextButton
{
public:
    ActionButton (MeltdeckProcessor& p, const juce::String& t, int learnTarget) : juce::TextButton (t), proc (p)
    { getProperties().set ("lt", learnTarget); }
    void paintOverChildren (juce::Graphics&) override;
private:
    MeltdeckProcessor& proc;
};

// 16-step sequencer grid. Deck version: one row per lane (Stutter, Repeat, Glitch, Chop, Rev, Mash).
// FX version: a single row for one FX unit. Click or drag to paint steps; click a lane name to clear it.
class SeqGrid : public juce::Component
{
public:
    SeqGrid (std::atomic<uint32_t>* masks, int numLanes, const char* const* names, std::atomic<int>& playStep, juce::Colour c, const SkinState& s)
        : masks (masks), lanes (numLanes), names (names), step (playStep), col (c), skin (s) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    int labelW = 56;
private:
    bool cellAt (juce::Point<float> p, int& lane, int& st) const;
    std::atomic<uint32_t>* masks;
    int lanes;
    const char* const* names;
    std::atomic<int>& step;
    juce::Colour col;
    const SkinState& skin;
    bool paintValue = true;
    int dragLane = -1;
};

// The deck's sequencer, up front under the waveform. Shows one lane at a time: Slices (each step plays a slice:
// hit a pad, then click steps to place it; drag up/down or scroll on a step to change its slice) or one effect
// lane (click/drag to light steps). Patterns run 1-32 bars: the bar strip on top is the whole pattern and
// fills the same space whatever the length; the cells below are the page you're editing (follows the
// playhead until you pick a bar).
class SeqStrip : public juce::Component
{
public:
    SeqStrip (MeltdeckProcessor&, int deck, juce::Colour, const SkinState&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void tick();                                   // follow the playing page, repaint
    void viewRange (int& first, int& count) const; // steps on screen (shared with the SEQ page)
    int lane = -1;                                 // -1 = slices, else Params::Lane
    std::function<void()> onEdit;
private:
    juce::Rectangle<float> cellsArea() const;
    juce::Rectangle<float> barsArea() const;
    int stepAt (juce::Point<float>) const;         // absolute step, -1 = none
    int sliceCount() const;
    int brush (int step) const;                    // slice a click places: AUTO = the slice at that spot, else the last pad hit
    void dice();                                   // scatter slices over the pattern from Range / Space / Fill
    float gridLeft() const { return lane < 0 ? 486.f : 296.f; }
    bool autoBrush = true;
    int lastHitCount = -1;
    void setStep (int st, int value);
    int getStep (int st) const;
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour col;
    const SkinState& skin;
    std::unique_ptr<ParamControl> onBtn, lenBox, rateBox, recBtn, trackBtn, rangeKnob, spaceKnob, fillKnob;
    juce::TextButton diceBtn { "DICE" };
    juce::ComboBox laneBox;
    juce::TextButton clearBtn { "CLR" };
    int page = 0;
    juce::uint32 manualUntil = 0;
    int dragMode = 0, dragStep = -1, dragStartVal = 0;   // 1 paint, 2 erase, 3 change slice
    float dragY0 = 0.f;
};

// SEQ page: all six effect lanes for the steps on screen in the strip above
class DeckLaneGrid : public juce::Component
{
public:
    DeckLaneGrid (MeltdeckProcessor& p, int d, SeqStrip& s, juce::Colour c, const SkinState& sk) : proc (p), deck (d), strip (s), col (c), skin (sk) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    int labelW = 56;
private:
    bool cellAt (juce::Point<float>, int& lane, int& st) const;
    MeltdeckProcessor& proc;
    int deck;
    SeqStrip& strip;
    juce::Colour col;
    const SkinState& skin;
    bool paintValue = true;
    int dragLane = -1;
};

// Drag-out handle: drag it into a DAW / Finder to drop a WAV. makeFile renders or finds the file when the drag starts.
class DragOut : public juce::Component, public juce::SettableTooltipClient
{
public:
    DragOut (juce::Colour c, juce::String lbl = {}) : col (c), label (std::move (lbl)) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    std::function<juce::File()> makeFile;
    std::function<juce::StringArray()> makeFiles;   // several files at once (used instead of makeFile when set)
    std::function<bool()> ready;          // greyed out while false
    void paint (juce::Graphics&) override;
    std::function<void()> onNotReady;     // pressed while greyed: tell the user why
    void mouseDown (const juce::MouseEvent&) override { started = false; if (ready != nullptr && ! ready() && onNotReady) onNotReady(); }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    juce::Colour col;
    juce::String label;
private:
    bool started = false;
    juce::uint32 flashUntil = 0;
};

// Pickwhip socket: drag a cable out of it and drop it on a deck (or the top bar for master).
class RouteJack : public juce::Component, public juce::SettableTooltipClient
{
public:
    RouteJack() { setMouseCursor (juce::MouseCursor::CrosshairCursor); }
    std::function<void (juce::Point<int> screenPos, bool released)> onWire;
    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { wiring = false; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! wiring && e.getDistanceFromDragStart() < 4) return;
        wiring = true;
        if (onWire) onWire (e.getScreenPosition(), false);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (wiring) { if (onWire) onWire (e.getScreenPosition(), true); }
        else if (onClick) onClick();
        wiring = false;
    }
    juce::Point<float> socketCentre() const { const float d = socketD(); return { 2.f + d * 0.5f, getHeight() * 0.5f }; }
    float socketD() const { return juce::jmin ((float) getHeight() - 4.f, 18.f); }
    juce::Colour col { juce::Colours::white };
    juce::String label { "OUT" };
    bool plugged = false;
private:
    bool wiring = false;
};

// KIT page: the track broken down into rows (kick, snare, hat ... sub bass, mid bass ... adlib, unique). Each row: its
// hit (arrows, or click the name for the full list), a dice, a clear, the steps of the pattern, its chain (vol, pitch,
// attack, sustain, low / mid / high), mute / solo and a drag-out handle.
// Steps: click an empty step to place the row's hit, click a lit step to clear it, drag a lit step up / down to set its
// velocity (VEL) or to choose which hit it plays (HIT). SELECT (or shift-drag) draws a box: copy, paste, duplicate.
// Patterns A-D: click to edit (and play it next); CHAIN plays them in order, each for its repeat count.
// PADS view: 9 MPC-style pads (pad 1 bottom left) with REC, note repeat, full level, erase and MIDI learn.
// KIT DRAG OUT options (the button beside DRAG OUT): which patterns, wet or dry, FX tails, trim silence
class KitOutPanel : public juce::Component
{
public:
    KitOutPanel (MeltdeckProcessor& p, int d, juce::Colour c);
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    void apply();
    void sync();
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour col;
    juce::TextButton patB[3] { juce::TextButton ("THIS PATTERN"), juce::TextButton (juce::CharPointer_UTF8 ("A\xe2\x86\x92" "D ONE FILE")),
                               juce::TextButton (juce::CharPointer_UTF8 ("A\xe2\x80\x93" "D SEPARATE")) };
    juce::TextButton wetB { "WET" }, dryB { "DRY" };
    juce::TextButton wholeB[3] { juce::TextButton ("LOOP"), juce::TextButton ("WHOLE TRACK + KIT"), juce::TextButton ("TRACK | KIT FILES") };
    juce::ToggleButton tailB { "Keep the FX tail (don't cut it at the loop end)" }, trimB { "Trim silence at start / end" };
    juce::Label note;
};

class KitPage : public juce::Component, public juce::DragAndDropTarget
{
public:
    KitPage (MeltdeckProcessor&, int deck, juce::Colour, const SkinState&);
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;   // the ranks' scroll bar
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;   // pinch: steps on screen (1 .. 16 bars)
    void zoomAround (int bars, float x);   // new bars on screen, the step under x stays in view
    bool keyPressed (const juce::KeyPress&) override;
    void tick();
    bool showsPads() const { return padView && isShowing(); }
    // laptop keys for the pads: B N M = pads 1-3, G H J = 4-6, T Y U = 7-9 (as the pads sit on screen); 5 6 7 8 = bank
    static constexpr const char* padKeys = "bnmghjtyu";
    void padKey (int pad, bool down);
    int slotOf (int pd) const { return proc.getKit (deck).padBank.load() * bd::numPads + pd; }   // bank pad -> kit pad slot
    void setPadBank (int b);
    juce::String bankLabel (int b) const;   // the user's name, or 1 2 3 4
    void renameBank (int b);
    static bool padKeysOn (MeltdeckProcessor& p) { return (bool) p.apvts.state.getProperty ("padKeys", true); }
    // drag a rank's slice (its name box) onto a pad
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("slice:"); }
    void itemDropped (const SourceDetails& d) override;
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    static constexpr int headH = 64, inspH = 58;   // head, the picked rank's strip (bottom)
    static int minRowH() { return ui::prefs().bigRows ? 30 : 20; }   // LAYOUT > Big ranks
    // ONE rank list (no DRUMS / MUSIC pages): rowsVis ranks on screen, scroll up / down (wheel, trackpad, the scroll bar)
    // as many as fit in the height; the order is the user's own (ui::prefs().order)
    int rowsVis() const { return nVis; }
    static int posOf (int rank) { return ui::prefs().posOf (rank); }                                     // rank -> its place in the list
    static int rankAt (int pos) { return ui::prefs().order[juce::jlimit (0, bd::numRows - 1, pos)]; }   // place -> rank
    int rowPage() const { return bd::groupOf (rankAt (rowTop + nVis / 2)); }   // the group most of the view shows (status, follow)
    void setRowPage (int pg) { scrollRowsTo (pg == 0 ? 0 : bd::numRows - nVis); }   // (shows that group's ranks)
    void scrollRowsTo (int top);
    int rowTopNow() const { return rowTop; }
    int viewFirst() const { return pageFirst(); }   // (tests) the first step on screen
    void stepScroll (int halves) { pageBy (halves); }   // (tests) the steps by half a view
    void setZoomSteps (int steps) { setZoom (steps); }   // (tests)
    int visSteps() const { return vis(); }   // (tests)
    int pageR0() const { return rowTop; }
    int pageR1() const { return rowTop + nVis; }   // (places in the list)
    bool onPage (int r) const { const int q = posOf (r); return q >= pageR0() && q < pageR1(); }
    void setInsp (int rank);          // the rank whose controls the strip shows
    int inspRank() const { return insp; }
    void prefsChanged();
    int rowAt (float y) const;   // the rank under y on this page (-1 = none)
    // set by the editor: true while the laptop KEYS play the decks (then plain letter hotkeys need Shift)
    static inline std::function<bool()> laptopKeysOn;
private:
    int nVis = 9, insp = bd::kick, prefsGen = -1, orderTo = -1;
    juce::uint64 gridSig = 0;
    juce::Rectangle<int> inspKnobs;
    juce::TextButton inspPrev { "<" }, inspNext { ">" };
    bool inSel (int rank) const { const int q = posOf (rank); return q >= selR0 && q <= selR1; }
    void rankMenu (int rank);
    void addLookItems (juce::PopupMenu&, int rank);
    // steps on screen: 1 .. 16 bars (of the time signature); a shorter pattern fills the width
    int vis() const { const int bs = juce::jmax (4, proc.getKit (deck).barSteps.load()); return juce::jmax (bs, juce::jmin (zoomBars * bs, totalSteps())); }
    void setZoom (int steps);
    void setFollow (bool on);
    void pageBy (int delta);
    int hoverRow() const;
    void playRow (int r);
    int zoomBars = 2;
    float pinchAcc = 1.f; juce::uint32 pinchAt = 0;
    bool follow = true;
    struct Cols { float play, grip, name, hitL, hitName, hitR, grid, gridW, dk, m, s; };
    Cols cols() const;
    int rowTop = 0, rowH = 20;   // rowTop: the first rank on screen; rowH: set in resized() (evenly spaced)
    float swipeAcc = 0.f, stepAcc = 0.f; juce::uint32 swipeAt = 0, swipeLast = 0, edgeScrollAt = 0;
    juce::Rectangle<float> rowBar() const;   // the ranks' scroll bar (left edge)
    bool rowBarDrag = false;
    juce::Rectangle<float> rowRect (int r) const
    { return onPage (r) ? juce::Rectangle<float> { 0.f, (float) headH + (posOf (r) - pageR0()) * rowH, (float) getWidth(), (float) rowH } : juce::Rectangle<float> { 0.f, -10000.f, (float) getWidth(), (float) rowH }; }
    juce::Rectangle<float> patRect (int p) const { return { patX + p * 28.f, 1.f, 26.f, 22.f }; }
    juce::Rectangle<float> padRect (int pad) const;
public:
    juce::Rectangle<float> cellRect (int r, int kk) const;   // (public for the tests)
private:
    int pageFirst() const;
    int totalSteps() const { return proc.kitSteps (deck); }
    int stepAt (float x) const;
    void setSel (int row, int sel, bool audition);
    // STEP PITCH: a step (or, when it is in the box, every lit step of the box) up / down by semitones
    bool inBox (int row, int st) const { return hasSel && inSel (row) && st >= selS0 && st <= selS1; }
    void nudgeSemis (int row, int st, int delta);
    void setSemisFor (int row, int st, int semis);
    juce::String semisInfo (int row, int st) const;   // "PITCH +3 (D#2)"
    // NOTE PITCH: the one note you last placed, clicked or pitched (a ring marks it). Its knob in the rank strip moves
    // only that note; the rank's ROW PITCH knob moves every note of the rank.
    int noteR = -1, noteSt = -1, notePat = -1;
    juce::Rectangle<int> noteArea;
    Knob noteK;
    void setNote (int r, int st);
    bool noteValid() const;
public:
    Knob& noteKnob() { return noteK; }   // (tests)
    void pickNote (int r, int st) { setNote (r, st); }   // (tests)
private:
    bool litUnderMouse (int& row, int& st) const;
    int dragKind (bool cmd) const { return pitchBtn.getToggleState() ? (cmd ? 1 : 2) : (hitBtn.getToggleState() != cmd ? 1 : 0); }   // 0 velocity, 1 slice, 2 pitch
    void nudgeHits (int row, int delta);   // the selected steps on this row play the next / previous hit
    void patternMenu (int p);
    void padMenu (int pad);
    void stepMenu (int row, int step);   // right-click a step: split it / the rank into 1/32s
    void audition (int row, int hit, int semis = 0);
    bool auditionOn() const { return audBtn.getToggleState(); }
    void copySel();
    void pasteAt (int step, int row);
    void duplicateSel();
    void deleteSel();
    void setView (bool pads);
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour col;
    const SkinState& skin;
    std::unique_ptr<ParamControl> onBtn, trackBtn;
    juce::ComboBox lenCombo, nrCombo, exportBox, cueCombo;
    juce::TextButton chainBtn { "CHAIN" }, stepsBtn { "STEPS" }, padsBtn { "PADS" }, audBtn { "AUDITION" }, velBtn { "VEL" }, hitBtn { "HIT" }, pitchBtn { "PITCH" },
        selBtn { "SELECT" };
    juce::TextButton grooveBtn { "GROOVE" }, diceAllBtn { "DICE ALL" }, clearBtn { "CLEAR" }, scanBtn { "RESCAN" },
        copyBtn { "COPY" }, pasteBtn { "PASTE" }, dupBtn { "DUP" }, prevBtn { "<" }, nextBtn { ">" }, followBtn { "FOLLOW" }, zoomBtn { "2 BARS" };
    juce::TextButton bankBtns[bd::numPadBanks], padKeysBtn { "KEYS > PADS" }, metroBtn { "CLICK" };
    juce::ComboBox sigBox;   // time signature (global)
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> metroAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sigAtt;
    bool dropHover = false;
    juce::TextButton recBtn { "REC > STEPS" }, nrBtn { "SLICE LEN" }, fullBtn { "FULL LEVEL" }, eraseBtn { "ERASE" }, learnBtn { "LEARN MIDI" };
    juce::Label status;
    juce::OwnedArray<Knob> knobs;                 // numRows x 7 (TONE)
    juce::OwnedArray<Knob> fxKnobs;               // numRows x 7 (FX)
    juce::TextButton toneBtn { "TONE" }, fxBtn { "FX" }, bandsBtn { "BANDS" };
    // AUDITION NOTE: on = moving a TONE / FX knob plays the note it changes (the picked note, else the rank's slice), with
    // its effects, as the NOTE PITCH knob does; off = the sound is cut at once
    juce::TextButton trackAudBtn { "AUDITION NOTE" };
    juce::uint32 audLast = 0;
    void auditionPoke();
    struct AudHook : juce::MouseListener
    {
        std::function<void()> f;
        void mouseDown (const juce::MouseEvent&) override { if (f) f(); }
        void mouseDrag (const juce::MouseEvent&) override { if (f) f(); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override { if (f) f(); }
    } audHook;
public:
    juce::TextButton& trackAuditionButton() { return trackAudBtn; }   // (tests)
    void pokeAudition() { auditionPoke(); }
private:
    bool fxBank = false;
    void setBank (bool fx);
    juce::OwnedArray<juce::TextButton> muteB, soloB, diceB, clrB, revB, swB, playB;
    juce::ComboBox swingBox;   // kit SWING amount (50% straight .. 75%)
    juce::OwnedArray<DragOut> drags;
    DragOut dragAll;
    juce::TextButton dragOpts { juce::CharPointer_UTF8 ("\xe2\x96\xbe") };   // DRAG OUT options (KitOutPanel)
    void refreshDragOptsTip();
    juce::Random rnd;
    float patX = 0.f;
    bool padView = false;
    int page = 0;
    juce::uint32 manualUntil = 0;
    // mouse
    enum class Drag { none, paint, cell, marquee, pad, slice, whip, rankName, order, move };
    // MOVE: a lit note dragged sideways goes along with the mouse (its hit, velocity, reverse, pitch and split go too).
    // A note it passes over comes back when it moves on; the one under it when you let go is replaced.
    struct StepData { int hit = 0, raw = 0, semis = 0; bool split = false; };
    StepData moving, under;
    int moveAt = -1;
    juce::Point<float> whipPos;
    juce::Point<float> whipEnd (int r) const;   // a rank's DUCK whip handle
    static juce::Path whipPath (juce::Point<float> from, juce::Point<float> to);
    int whipAt (juce::Point<float>) const;      // the rank whose whip line is under the mouse (-1 = none)
    void duckMenu (int r);
    void showDuckShape (int r);
    Drag drag = Drag::none;
    int dragRow = -1, dragVal = 0, lastStep = -1;
    std::vector<int> startSemis;   // PITCH drag: what the box's steps had
    float semisAcc = 0.f; juce::uint32 semisAt = 0;
    // a trackpad gesture over the steps keeps the direction it started with: side to side = the view moves,
    // up / down = the pitch of the note under the mouse (never both, never the slice)
    int wheelAxis = 0; juce::uint32 wheelAt = 0;
    bool stripDrag = false;   // dragging in the bar strip: the view follows
    bool stripHot = false;    // the mouse is over the bar strip (it lights up)
    void mouseMove (const juce::MouseEvent& e) override
    {
        const bool h = ! padView && posStrip().expanded (0.f, 3.f).contains (e.position);
        if (h != stripHot) { stripHot = h; repaint (posStrip().expanded (2.f, 6.f).getSmallestIntegerContainer()); }
        setMouseCursor (h ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { if (stripHot) { stripHot = false; repaint (posStrip().expanded (2.f, 6.f).getSmallestIntegerContainer()); } setMouseCursor (juce::MouseCursor::NormalCursor); }
    void stripJump (float x);
public:
    juce::Rectangle<float> posStrip() const;   // the bar strip over the steps (wheel / swipe / click: move the view) (public for the tests)
    int firstStep() const { return pageFirst(); }   // (tests)
private:
    juce::uint64 stripSig = 0;
    int cellR = -1, cellSt = -1, startVel = 0, startHit = 0, axis = 0;
    int placedR = -1, placedSt = -1; juce::uint32 placedAt = 0;   // the note the last click placed (its double-click must not clear it)
    float downX = 0.f, downY = 0.f;
    juce::String dragInfo;
    // selection (rows / steps, inclusive) and the cursor (paste point)
    bool hasSel = false;
    int selR0 = 0, selR1 = 0, selS0 = 0, selS1 = 0, anchorR = 0, anchorS = 0, cursorR = 0, cursorSt = 0;
    struct Clip { int row0 = 0, rows = 0, steps = 0; std::vector<int> hit, vel, split, semis; };
    static Clip clip;
    int padSel = 0, padDownIdx = -1;
    // SLICE BANK: right-click a rank name or its slice name
    void sliceMenu (int row);
    void refreshBankMarks (bool force);          // which slices are already in the bank / favourites (file checks)
    std::set<int> bankMarks, favMarks;           // row * 100 + hit
    const void* marksKit = nullptr;
    juce::String marksSong, note;                // note: a short message in the status line until noteUntil
    juce::uint32 noteUntil = 0;
};

// LOOP EQ screen (in the VIS screen's place): live spectrum of the loop audio (ruby neon bars + a flickering hologram
// layer), the EQ curve on a log frequency axis and a dB scale, 3 handles to drag (low shelf, mid bell, high shelf),
// EQ on / bypass, FLAT, output gain, LOOP and KIT volume, and FX > LOOP / FX > KIT. The VIS tag flips back to the FX visuals.
class EqScreen : public juce::Component, private juce::Timer
{
public:
    EqScreen (MeltdeckProcessor& p, int deck);
    std::function<void()> onRecPress, onToPick;   // SAMPLER REC / TO DECK tags (the deck strip picks the target)
    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    int mode = 0;                          // 0 EQ, 1 SAMPLER, 2 VIS (the FX visuals show; only the tabs are drawn)
    bool bare = true;                      // tabs and controls are outside the screen (DeckStrip): draw only the display
    std::function<void()> onModeChange;
    void resized() override;
private:
    juce::Image crtImg;   // the CRT scanlines + vignette, made once per size
    void timerCallback() override;
    juce::RangedAudioParameter* prm (const char* id) const;
    float val (const char* id) const;
    void set (const char* id, float v);
    float val0 (const char* id) const;            // a global parameter
    void setG (const char* id, float v);
    juce::Rectangle<float> plot() const;
    float xOf (float hz) const;
    float hzOf (float x) const;
    float yOf (float db) const;
    float dbOf (float y) const;
    juce::Point<float> handle (int b) const;
    double response (double hz) const;     // the EQ curve in dB
    struct Tag { juce::Rectangle<float> r; int id; };
    std::vector<Tag> tags;                 // clickable words along the top (set in paint)
    juce::Rectangle<float> modeTag (int m) const;
    void paintSampler (juce::Graphics&, juce::Rectangle<float> f);
    DragOut takeOut { juce::Colour (0xffd8475f), "WAV" };
    MeltdeckProcessor& proc;
    int deck;
    juce::dsp::FFT fft { 11 };
    std::array<float, 4096> fftBuf {};
    std::array<float, 64> bars {}, peaks {};
    juce::uint64 drawnSig = 0; std::array<float, 64> drawnBars {}, drawnPeaks {};
    int dragBand = -1, dragTag = -1, hover = -1;
    float dragStartV = 0.f, dragStartY = 0.f;
};

// A tall tab with its name turned on its side (KIT / LOOP / MORE, left of the deck's pages)
class VertTab : public juce::Button
{
public:
    VertTab (const juce::String& n, juce::Colour c) : juce::Button (n), col (c) { setClickingTogglesState (false); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.f);
        const bool on = getToggleState();
        g.setColour (on ? col : juce::Colour (0xff23272e).brighter (over ? 0.15f : 0.f));
        g.fillRoundedRectangle (r.translated (0.f, down ? 1.f : 0.f), 4.f);
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (r, 4.f, 1.f);
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, r.getCentreX(), r.getCentreY()));
        g.setColour (on ? juce::Colour (0xff101214) : juce::Colours::white.withAlpha (0.8f));
        g.setFont (juce::FontOptions (12.f, juce::Font::bold));
        g.drawText (getName(), juce::Rectangle<float> (r.getHeight(), r.getWidth()).withCentre (r.getCentre()), juce::Justification::centred);
    }
    juce::Colour col;
};

// A stem button you can slide: click = mute / unmute, drag up / down = the stem's volume (the fill shows it)
class StemSlide : public juce::Component, public juce::SettableTooltipClient
{
public:
    StemSlide (MeltdeckProcessor& p, int d, int st, juce::Colour c) : proc (p), deck (d), stem (st), col (c)
    { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    MeltdeckProcessor& proc;
    int deck, stem;
    juce::Colour col;
    float startV = 0.f;
    bool moved = false;
};

// A sequence tab (A - D) on a deck card: click plays it; right-click picks the CUE timing
struct SeqTab : public juce::TextButton
{
    SeqTab() { rclick::flag (*this); }
    std::function<void()> onRight;
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) { if (onRight) onRight(); return; } juce::TextButton::mouseDown (e); }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) return; juce::TextButton::mouseUp (e); }
};
// play sequence q on a deck now (KIT ON if it was off); while the kit plays it is cued at the kit's CUE timing
void playSequence (MeltdeckProcessor&, int deck, int q);
// the CUE timing menu (END, 1 BAR .. 1/16, NOW) for a deck's kit
void showCueMenu (MeltdeckProcessor&, int deck, juce::Component* target);

// MACROS on the open deck (under the VIS screen): 16 macros, 8 on screen (4 x 2). They scroll one way only: SIDE
// (columns, 1-8 then 9-16 to the right) or UP / DOWN (rows, 9-16 under 1-8); the key at the top switches. Each macro is a
// soft knob or a toggle that moves the parameters linked to it (+ = link; right-click = rename, knob / toggle, ranges).
// It is a portal to the FX RACK: it has the rack's CRT look, and RACK opens this deck's chains.
class MacroPanel : public juce::Component
{
public:
    MacroPanel (MeltdeckProcessor&, int deck, juce::Colour);
    ~MacroPanel() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void wheel (float dx, float dy);                // one axis only (see the class note)
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void tick();
    void scrollTo (int step, bool animate = true);
    int scrollStep() const { return target; }
    int maxStep() const { return axis == 0 ? 4 : 2; }
    void setAxis (int a);
    int getAxis() const { return axis; }
    bool isMacroShown (int m) const;              // fully on screen now (tests)
    void showLinkMenu (int m, juce::Component* at);
    void showMacroMenu (int m, juce::Component* at);
    void showEdit (int m, juce::Component* at);   // MACRO EDIT pop-up
    std::function<void()> onOpenRack;
    struct Cell : public juce::Component
    {
        Cell (MacroPanel&, int m);
        void paint (juce::Graphics&) override;
        void resized() override;
        void sync();
        MacroPanel& owner;
        int m;
        Knob knob;
        juce::TextButton toggle, linkBtn { "EDIT" }, keyBtn { "OFF" };   // keyBtn: ON / OFF under the knob
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sa;
        juce::String name;
        bool isToggle = false;
        int numLinks = 0;
        float act = 0.f;
    };
    Cell* cell (int m) { return cells[m]; }
    juce::TextButton axisBtn, rackBtn { "RACK" };
private:
    juce::Rectangle<int> cellRect (int m) const;   // in the grid, at the current scroll
    juce::Rectangle<float> barRect() const;
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour col;
    CrtLook crtLook;
    juce::Component grid;
    juce::OwnedArray<Cell> cells;
    int axis = 0, target = 0;
    float pos = 0.f, wheelAcc = 0.f;
    juce::Rectangle<int> head;
};

// MACRO EDIT (the EDIT key on a macro): its name, the effect it plays (a deck effect, a mixer control or a device in this
// deck's FX RACK), which control the knob turns, its range, and which audio the effect cuts (LOOP / KIT / BOTH)
struct MacroFx
{
    juce::String key, name, onPid;                                  // onPid: the effect's own on / off (empty = the key bypasses)
    std::vector<std::pair<juce::String, juce::String>> knobs;       // pid, label
    juce::String loopPid, kitPid, audioNote;                        // AUDIO: the effect's LOOP / KIT switches, or a note on where it runs
    juce::String group;
};
std::vector<MacroFx> macroFxList (MeltdeckProcessor&, int deck);

class MacroEditPanel : public juce::Component
{
public:
    MacroEditPanel (MeltdeckProcessor&, int deck, int m, juce::Colour);
    void paint (juce::Graphics&) override;
    void resized() override;
    void sync();
    void pickFx (int index);                 // (tests) an entry of fxList
    void pickKnob (int index);               // (tests) a control of the picked effect
    void setAudio (int which);               // 0 LOOP, 1 KIT, 2 BOTH
    int audioNow() const;                    // -1 = no choice for this effect
    std::function<void()> onChange, onMoreLinks;
    std::vector<MacroFx> fxList;
    juce::ComboBox fxBox, knobBox;
    juce::TextEditor nameEd;
    juce::TextButton audB[3] { juce::TextButton ("LOOP"), juce::TextButton ("KIT"), juce::TextButton ("BOTH") };
    juce::TextButton moreB { "MORE LINKS..." }, clearB { "CLEAR" };
    juce::Slider minS, maxS;
private:
    int fxIndex() const;
    MeltdeckProcessor& proc;
    int deck, m;
    juce::Colour col;
    juce::String keyText, audText;
};

class DeckStrip : public Plate, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    DeckStrip (MeltdeckProcessor&, int deck, const SkinState&);
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh();
    juce::uint64 drawnSig = 0; double drawnPos = -1.0; const void* drawnSample = nullptr; float drawnStem = -1.f; int quietTicks = 0; juce::uint64 bpmKey = 0;
    // The stack: one deck is open (full console), the others are slim cards. Click a card to open it.
    void setCollapsed (bool);
    bool isCollapsed() const { return collapsed; }
    std::function<void()> onSelect;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    // another deck's art dropped here: duplicate that deck's track into this one
    bool isInterestedInDragSource (const SourceDetails& sd) override { return sd.description.toString().startsWith ("deck:") && (int) sd.description.toString().getTrailingIntValue() != deck; }
    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; repaint(); }
    void itemDropped (const SourceDetails& sd) override;

private:
    void chooseFile();
    void setFocus (int page);
    MeltdeckProcessor& proc;
    int deck;
public:
    // Effect pages: the tab row toggles an effect and shows its controls below
    enum Page { pgLoop = 0, pgRepeat, pgStutter, pgChop, pgGlitch, pgTime, pgSeq, pgPads, pgKit, pgMore, numPages };
    int getFocus() const { return focus; }
    juce::Component& waveComp() { return wave; }
    // the open deck's controls live in the window's containers (Zones.h); a card keeps its own
    std::function<juce::Component* (int zone)> zoneHost;
    void layoutZone (int zone);
    void paintZone (juce::Graphics&, int zone);
    void setZoom (int bars) { kitPage->setZoomSteps (bars * bd::stepsPerBar); }
    KitPage* kit() const { return kitPage.get(); }
    KitPage* getKitPage() const { return focus == pgKit && ! collapsed ? kitPage.get() : nullptr; }
private:
    int focus = pgChop;
    juce::Rectangle<int> pageArea;
    juce::Rectangle<int> fxTabArea;      // the EFFECTS group of tabs (Repeat, Stutter, Chop, Glitch, Time), apart from LOOP / KIT
    juce::OwnedArray<ParamControl> sideToggles, mixKnobs;
    // LOOP tab slice group: Slices On, Slice By, Cuts, Hit Quant (line 1), Snap + SLICE HERE / RESET (line 2), Range / Space knobs
    juce::OwnedArray<ParamControl> sliceCtrls;
    juce::TextButton sliceHereBtn { "SLICE HERE" }, sliceResetBtn { "RESET" };
    juce::Rectangle<int> sliceArea;   // painted: a "SLICES" tag over the group
    juce::OwnedArray<juce::TextButton> tabs;     // view only: lit while that effect is on, underlined while shown
    std::atomic<float>* tabParam[numPages] {};
    juce::TextButton moreTab { "MORE" };
    juce::OwnedArray<ParamControl> pageCtrls[numPages];
    juce::String pageHelp[numPages];
    juce::Label helpLabel;
    std::unique_ptr<SeqStrip> seqStrip;
    std::unique_ptr<DeckLaneGrid> seqGrid;
    std::unique_ptr<KitPage> kitPage;
    juce::TextButton seqClear { "CLEAR" };
    std::unique_ptr<ParamControl> muteBtn, soloBtn, armBtn, stretchBox;
    std::unique_ptr<ParamControl> trimKnob;   // TRACK GAIN (dB), under VOLUME on the open deck
    juce::Colour col;
    juce::Label title, info, trackTitle, trackArtist, stemStatus;
    ArtView art;
    Scope scope;
public:
    Spectro spec;   // the live loop spectrogram (card: in the mini screen's place; open deck: right end of the screen)
private:
    juce::TextButton loadBtn { "LOAD" }, stemsBtn { "STEMS" }, gridBtn { "GRID" };
    juce::TextButton deckMenuBtn { juce::CharPointer_UTF8 ("\xe2\x96\xbe") };   // deck menu: load, fresh deck, export
    void showDeckMenu();
    juce::TextButton expandBtn { juce::CharPointer_UTF8 ("OPEN \xe2\x96\xbe") };
    BigBpm bpm;
    Knob zoomKnob;
    juce::Label zoomLabel;
    ActionButton playBtn, stopBtn;
    Waveform wave;
    juce::OwnedArray<CuePad> pads;
    // compact card: the pad row shows the 8 HOT CUES or the kit's SEQUENCE tabs A-D (the CUES / SEQ key switches)
    juce::TextButton cardModeBtn { "CUES" };
    SeqTab seqTabs[bd::numPats];
    bool cardSeq = false;
    void applyCardMode();
public:
    void syncCardMode();   // the card mode changed elsewhere (the MiniDeck)
private:
    juce::OwnedArray<ParamControl> stemKnobs, stemMutes;
    juce::String stemWhy { "-" };
    juce::Rectangle<int> deckStripe;
    std::unique_ptr<juce::FileChooser> chooser;
    bool dragOver = false;
    bool collapsed = false;
    VisScreen vis;
    EqScreen eq;
    // the screen section: EQ / SMP / VIS tabs above the screen; each tab's controls under it
    juce::TextButton scrTabs[3];
    juce::TextButton fxGroupTabs[2];               // (old: CHOP · STUTTER · REPEAT  |  GLITCH · TIME; hidden: MACROS took their place)
public:
    std::unique_ptr<MacroPanel> macros;            // VIS + MACROS: under the screen
    void showMacros() { setScreenMode (2); }
private:
    int fxGroup = 0;
    juce::OwnedArray<ParamControl> eqCtrls, eqBandBtns, smpCtrls, msCtrls;
    // SAMPLER: REC records into this deck by default. "To Deck" changed here = your choice until the tab is opened again
    bool recToPicked = false;
    void recToOwnDeck();
    struct SmpHook : juce::MouseListener
    {
        std::function<void()> f;
        void mouseDown (const juce::MouseEvent&) override { if (f) f(); }
    } recHook, toHook;
public:
    void pressSamplerTab() { scrTabs[1].triggerClick(); }   // (tests)
    void pressEqTab() { scrTabs[0].triggerClick(); }
private:
    juce::Rectangle<int> scrCtrlArea;
    juce::OwnedArray<VertTab> vTabs;               // KIT, LOOP, MORE
    juce::OwnedArray<StemSlide> stemSlides;
    void setScreenMode (int m);
    void layoutScreenControls();
    DragOut smpWav { juce::Colour (0xffd8475f), "TAKE WAV" };
    juce::TextButton duckShapeBtn { "SHAPE" };   // LOOP / KIT duck: attack, hold, release, knee
public:
    void showDuckShape (bool cable, juce::Component* near);   // cable = the duck under the cable target, else LOOP / KIT
private:
    struct FxLabel { int page; juce::Rectangle<int> r; };
    juce::Array<FxLabel> fxLabelRows;            // effect names left of their rows (painted)
public:
    RouteJack outJack;                    // where this deck's output goes: master or another deck (daisy chain)
    DragOut takeDrag { juce::Colours::white, "EXP" };
    // LOOP tab: drag the loop out as a WAV (its length, and which effect is printed on it)
    DragOut loopDrag { juce::Colours::white, "DRAG LOOP" };
    juce::ComboBox loopBarsBox, loopFxBox;
    juce::TextButton loopTakesBtn { "TAKE LANES" };
private:
    void layoutCard (juce::Rectangle<int>);
    void layoutSmallCard (juce::Rectangle<int>);
    void layoutPage (juce::Rectangle<int>);
    int zoneOf (juce::Component*) const;
    void moveToHosts();
    bool hovered();
};
} // namespace ui
class MeltdeckEditor;
#include "Zones.h"
namespace ui
{

// XY PAD (over an FX unit's screen): click and hold to play the effect. X = its 1st knob, Y = its 2nd knob,
// pressure (Force Touch trackpad) = its 3rd knob. While held the effect is on; let go and everything goes back
// (unless LATCH). MIDI: in MIDI LEARN click the pad, move your controller's X, then its Y.
class XyPad : public juce::Component, private juce::Timer
{
public:
    XyPad (MeltdeckProcessor&, int unit, juce::StringArray ids, juce::StringArray labels, juce::Colour);
    ~XyPad() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool latch() const;
    bool held() const { return holding; }
    void refresh();
private:
    void timerCallback() override;
    juce::RangedAudioParameter* prm (int i) const;   // 0 = on, 1 = X, 2 = Y, 3 = pressure
    void setFrom (juce::Point<float> p, float pressure);
    void showMenu();
    MeltdeckProcessor& proc;
    int unit;
    juce::StringArray ids, labels;
    juce::Colour col;
    bool holding = false, turnedOn = false, usePressure = true;
    float prev[4] {};
    float lastP = -1.f, zNow = 0.f;
    double downMs = 0.0, pressAtDown = 0.0;
    int learnStep = 0, learnSeen = -1;      // 1 = waiting for X, 2 = waiting for Y
    juce::Point<float> trail[12];
    int trailN = 0;
    juce::uint64 drawnKey = 0;
};

// One FX rack unit: name/on, target buttons (M = master bus, 1-4 = deck inserts, any combination),
// its knobs, and a 16-step lane that gates it when SEQ is on.
class FxUnit : public Plate
{
public:
    FxUnit (MeltdeckProcessor&, int unitIndex, const juce::StringArray& ids, const juce::StringArray& labels, juce::Colour, const SkinState&, int seed);
    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    void refresh();
    // Drawer: closed = a slim front (name / on key, where it runs, the pickwhip); open = the full rack, big and clear
    void setDrawerOpen (bool o);
    bool isDrawerOpen() const { return drawerOpen; }
    std::function<void()> onPull;              // click the front (closed) or the pull tab (open)
    int openW = 520;                           // the open rack is laid out at this width (it is revealed as it slides out)
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
private:
    bool drawerOpen = true;
    bool spine() const { return ! drawerOpen && getWidth() < 80; }
    juce::Rectangle<float> pullTab, lampArea, onLamp;
    MeltdeckProcessor& proc;
    int unit;
    juce::OwnedArray<ParamControl> controls, targets;
    std::unique_ptr<ParamControl> seqBtn;
    std::unique_ptr<SeqGrid> lane;
    VisScreen vis;
    XyPad xy;
public:
    RouteJack outJack;                    // drag onto a deck / the top bar to switch that target on or off
    void toggleTarget (int t) { if (auto* b = targets[t]->getButton()) b->triggerClick(); }
};

// Squash: 3-band compressor + clipper on the master bus (after the master inserts)
class SquashUnit : public Plate
{
public:
    SquashUnit (MeltdeckProcessor&, const SkinState&);
    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void setDrawerOpen (bool o);
    bool isDrawerOpen() const { return drawerOpen; }
    std::function<void()> onPull;
    int openW = 420;
private:
    bool drawerOpen = true;
    bool spine() const { return ! drawerOpen && getWidth() < 80; }
    juce::Rectangle<float> pullTab, onLamp;
    // the band screen: frequency left to right (log), crossovers you can drag, each band's level, threshold and squash
    float xOf (float hz) const;
    float hzOf (float x) const;
    int lineNear (float x) const;
    MeltdeckProcessor& proc;
    juce::OwnedArray<ParamControl> controls;
    juce::Rectangle<float> screen;
    int dragLine = -1;
};

// While the FX RACK is open, each deck shrinks to this: its art, its scope, and under the scope the kit's 4 SEQUENCE
// tabs or the 8 HOT CUES (the key at the right switches; same setting as the compact card). Click the art: that deck opens.
class MiniDeck : public juce::Component
{
public:
    MiniDeck (MeltdeckProcessor&, int deck, const SkinState&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick();
    void syncMode();
    std::function<void (int)> onOpen;
private:
    MeltdeckProcessor& proc;
    int deck;
    juce::Colour col;
    ArtView art;
    Scope scope;
    Spectro spec;
    juce::OwnedArray<CuePad> cues;
    SeqTab seqTabs[bd::numPats];
    juce::TextButton modeBtn;
    bool seqMode = false;
};

// FX RACK: build an effect chain for MAIN (the master bus) or for each deck. Left: the chain (drag to reorder,
// click the lamp for on / off, x to take a device out). Right: each device's knobs, in chain order.
class RackDrawer : public juce::Component
{
public:
    RackDrawer (MeltdeckProcessor&, const SkinState&);
    ~RackDrawer() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void tick();
    void setBus (int b);
    int getBus() const { return bus; }
    void visibilityChanged() override { if (! isVisible()) proc.rack.scopeBus.store (-1); }
    std::function<void()> onClose;
    void addDevice (int type);   // (public for the tests)
    // one device: name block, on key, its 4 knobs (named for the device) and MIX
    struct Row : public juce::Component
    {
        Row (MeltdeckProcessor&, int bus, int slot, int type);
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void resized() override;
        MeltdeckProcessor& proc;
        int bus, slot, type;
        juce::OwnedArray<ParamControl> knobs;   // k1..k4 (the used ones), MIX
        std::unique_ptr<ParamControl> onBtn;
        juce::TextButton removeBtn { "x" };
        float lvl = 0.f;
        juce::Rectangle<float> scopeArea;   // LIVE VIEW: the sound before (grey) and after (colour) this device
        void paintScope (juce::Graphics&);
    };
private:
    void rebuild();
    juce::Rectangle<float> listItem (int i) const;   // chain list entry i (in chain order)
    std::vector<int> chain() const;                  // the used slots, in order
    MeltdeckProcessor& proc;
    const SkinState& skin;
    int bus = 0;
    // MAIN, DECK 1-4; for a deck, its own chain (TRACK) or KIT A-D under it
public:
    juce::TextButton& subTab (int k) { return subTabs[k]; }   // (tests)
private:
    juce::TextButton busTabs[rk::numDeckBuses], subTabs[1 + rk::kitBusesPerDeck], addBtn { "+ FX" }, copyBtn { "COPY TO" }, clearBtn { "CLEAR" }, closeBtn { "CLOSE" };
    CrtLook crtLook;
    juce::Viewport view;
    juce::Component holder;
    juce::OwnedArray<Row> rows;
    juce::String builtSig;
    juce::Rectangle<int> listArea;
    int dragFrom = -1, dragTo = -1;
    float dragY = 0.f;
public:
    static constexpr int rowH = 92, listW = 210;
};

// The slim strip where the FX row was: one chip per bus (MAIN, DECK 1-4) with its chain and how hard it works.
// Click a chip: the FX RACK opens on that bus. FX RACK (right) opens / closes it.
class RackStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit RackStrip (MeltdeckProcessor& p) : proc (p) { setTooltip ("FX RACK chains. Click a bus to open its chain in the FX RACK"); }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void tick();
    std::function<void (int)> onOpenBus;
    juce::Rectangle<float> chip (int b) const;
private:
    MeltdeckProcessor& proc;
    juce::String sig;
};

class TopPlate : public Plate, public juce::SettableTooltipClient
{
public:
    TopPlate (const SkinState& s, MeltdeckProcessor& p) : Plate (s, learn, 99), proc (p) {}
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;          // click the beat lights: metronome on / off
    void mouseMove (const juce::MouseEvent&) override;
    static juce::Rectangle<float> beatLights() { return { 28.f, 62.f, 78.f, 24.f }; }
private:
    MeltdeckProcessor& proc;
};

// Everything lives on this fixed-size board; the editor scales it to fit the window and shakes it on sub hits.
class Board : public juce::Component
{
public:
    explicit Board (const SkinState& s) : skin (s) {}
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    std::function<void (juce::Graphics&)> overlay;   // routing cables
private:
    void cacheCockpit (float pixelScale);
    const SkinState& skin;
    juce::Image bgImg, ovImg;   // cockpit: the background and the glass shading, drawn once (they were gradients over the whole board per paint)
    juce::int64 bgKey = -1; float bgScale = 1.f;
};
} // namespace ui

class MeltdeckEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit MeltdeckEditor (MeltdeckProcessor&);
    ~MeltdeckEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    // Laptop keyboard as pads (KEYS on): left/right 4x4 key grids, see Params::keyLeft / keyRight
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void focusLost (FocusChangeType) override { releaseAllKeys(); }

    static constexpr int designW = 1580, designH = 1070;

private:
    void timerCallback() override;
    void openAudioSetup();
    juce::Component::SafePointer<juce::DialogWindow> audioWin;
    void showFilesMenu();
    void saveProgress (bool saveAs);   // SAVE button / Cmd+S (Shift+Cmd+S = save as)
    void updateMeltdown (float dt, double now);
    void trackActivity (float dt);
    void applySkin();
    // (safe pointers: a deck part can be made again while the list still holds its old controls)
    struct Watched { juce::Component::SafePointer<ui::ParamControl> pc; juce::Component::SafePointer<ui::Plate> plate; float last; };
    std::vector<Watched> watched;
    void collectWatched();
    void layoutBoard();
    void setStackFocus (int deck, bool animate);
    int stackFocus = 0;
    // squash & stretch: the deck stack springs to its new layout (overshoot + a jelly squash while it moves)
    struct StackAnim { juce::Rectangle<int> from, to; };
    std::vector<StackAnim> stackAnim;
    double stackAnimT0 = 0.0, stackAnimLast = 0.0;
    std::unique_ptr<juce::VBlankAttachment> stackVb;
    void stackAnimStep();
    // FX RACK drawer: slides up over the decks (they shrink to MiniDecks across the top) and the FX row
    std::unique_ptr<ui::RackDrawer> rackDrawer;
    juce::OwnedArray<ui::MiniDeck> minis;
    juce::TextButton rackBtn { "FX RACK" };
    std::unique_ptr<ui::RackStrip> rackStrip;   // (made in the constructor: proc is declared later)
    bool rackOpen = false;
    float rackT = 0.f;                     // 0 = closed .. 1 = open (eased in the timer)
    juce::Rectangle<int> rackFull, miniRow;
    void layoutRack();
public:
    void setRackOpen (bool open);
    bool isRackOpen() const { return rackOpen; }
    ui::RackDrawer* getRackDrawer() { return rackDrawer.get(); }
private:
    void applyBoardTransform();
    // ---- containers (Zones.h) ----
    ui::LayoutTree tree;
    struct Host : public juce::Component { Host() { setInterceptsMouseClicks (false, true); } };
    Host cardsHost, rackHost;
    std::unique_ptr<ui::DeckZone> deckZones[ui::numZones];
    std::unique_ptr<ui::ZoneBox> boxes[ui::numZones];
    std::unique_ptr<ui::ZoneWindow> zoneWins[ui::numZones];
    juce::OwnedArray<ui::ZoneBorder> borderBars;
    std::vector<ui::LayoutTree::Border> borders;
    juce::Rectangle<int> zoneRects[ui::numZones], zoneArea;
    int dragA = 0, dragB = 0;
    bool winsRestored = false, winsMoved = false;
    juce::TextButton layoutBtn { "LAYOUT" };
    void layoutZoneContent (int zone);
    void layoutTop();
    std::vector<juce::Rectangle<int>> cardPlaces();
    void dragZone (int zone, juce::Point<int> screen, bool released);
    void zoneMenu (int zone);
    void keepLayout();
    void askProfileName();
    void repaintAll();
    void eachRoot (const std::function<void (juce::Component&)>&);
    void buildDecks();
    int deckAt (juce::Point<int> screen);
public:
    void layoutZones();
    void popOut (int zone, juce::Rectangle<int> screenBounds = {});
    void dock (int zone, bool keep = true);
    void showLayoutMenu();
    void applyProfile (const juce::File&);
    void prefsApplied();          // prefs() changed as a whole: layout, windows, colours, zoom
    bool setLayoutText (const juce::String&);
    void swapZones (int a, int b) { tree.swap (a, b); keepLayout(); layoutZones(); }
    ui::ZoneBox& box (int z) { return *boxes[z]; }
    bool isPoppedOut (int z) const { return zoneWins[z] != nullptr; }
    ui::ZoneBorder* borderBar (int i) { return borderBars[i]; }
    static MeltdeckEditor* of (juce::Component&);   // the editor of any part, also one in its own window
private:
    std::unique_ptr<juce::DocumentWindow> bankWin;
public:
    void showBankBrowser();
    // tests: a cable from a to b, bent around a mouse at m
    juce::Path testBentCable (juce::Point<float> a, juce::Point<float> b, juce::Point<float> m) { const auto o = repelAt; repelAt = m; auto p = bentCable (a, b, 1.f); repelAt = o; return p; }
private:
    void updateTextBoost();   // TEXT SIZE: Auto (bigger when the window is small) / Normal / Large / Larger
    void releaseAllKeys();
    bool keysOn() const { return keysBtn.getToggleState(); }
    int heldKeyCode[32] {};       // keyboard key code held per pad key (0 = up)
    int heldKitKey[9] {};         // ... and per kit pad (pad view)
    int heldKitDeck[9] {}, heldKitSlot[9] {};

    MeltdeckProcessor& proc;
    ui::LookAndFeel lnf;
    ui::SkinState skin;
    ui::Board board { skin };
    // DUCK tags on the deck whips: drag up / down to set how hard the deck ducks under its target
    struct DuckTag : public juce::Component
    {
        MeltdeckProcessor* proc = nullptr;
        int deck = 0;
        float startV = 0.f;
        bool dragging = false;
        DuckTag() { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); setRepaintsOnMouseActivity (false); ui::rclick::flag (*this); }
        std::function<void (int)> onMenu;   // right-click: what it ducks under (whole track or kit rows)
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onMenu) onMenu (deck); return; }
            dragging = true;
            if (auto* p = proc->apvts.getParameter (Params::d (deck, "duck"))) { startV = p->getValue(); p->beginChangeGesture(); }
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (auto* p = proc->apvts.getParameter (Params::d (deck, "duck")))
                p->setValueNotifyingHost (juce::jlimit (0.f, 1.f, startV - e.getDistanceFromDragStartY() * 0.006f));
            if (auto* t = getParentComponent()) t->repaint();
        }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (! dragging) return;
            dragging = false;
            if (auto* p = proc->apvts.getParameter (Params::d (deck, "duck"))) p->endChangeGesture();
        }
        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            if (auto* p = proc->apvts.getParameter (Params::d (deck, "duck"))) p->setValueNotifyingHost (p->getDefaultValue());
        }
    };
    DuckTag duckTags[Params::numDecks];
    // right-click on a routing cable (anywhere along it) unplugs it. Only takes the mouse for right-clicks near a cable
    struct CableHit : public juce::Component
    {
        std::function<int (juce::Point<float>)> at;   // the source deck of the cable under the point (-1 = none)
        std::function<void (int)> cut;
        bool hitTest (int x, int y) override
        {
            return juce::ModifierKeys::currentModifiers.isPopupMenu() && at != nullptr && at ({ (float) x, (float) y }) >= 0;
        }
        void mouseDown (const juce::MouseEvent& e) override { if (const int i = at (e.position); i >= 0 && cut != nullptr) cut (i); }
    };
    CableHit cableHit;
    std::function<void (int)> unplugDeck;   // (the cable's menu)
    ui::RightClickGuard rcGuard { *this };   // right-click = menus only (over the whole window)
    juce::Path cablePath[Params::numDecks];
    // cables bend away from the mouse (a ring of repelR px) so you can see and use what is under them. Hold SHIFT to
    // let them come back (to right-click one off). The DUCK tag does the opposite: it leans toward a nearby mouse
    juce::Path cableRest[Params::numDecks];            // the unbent curves (hover tests)
    float cableRepel[Params::numDecks] {};             // 0 .. 1, eased
    juce::Point<float> repelAt { -1.0e6f, -1.0e6f };   // the mouse on the board
    juce::Point<float> tagOff[Params::numDecks];       // DUCK tag pull toward the mouse
    static constexpr float repelR = 64.f;
    juce::Path bentCable (juce::Point<float> a, juce::Point<float> b, float amount) const;
    void tickCables();
    void duckRowsMenu (int deck);
    juce::Rectangle<float> duckTagRect[Params::numDecks];
    ui::TopPlate topPlate { skin, proc };
    unsigned shimmerTick = 0;
    std::unique_ptr<juce::LookAndFeel> titleLnf;               // standalone title bar: skips areas it does not cover
    juce::Component::SafePointer<juce::DocumentWindow> titleWin;
    juce::OwnedArray<ui::DeckStrip> strips;
    juce::OwnedArray<ui::FxUnit> fxUnits;
    std::unique_ptr<ui::SquashUnit> squashUnit;
    // FX drawers: units 0-6 and SQUASH (7). One is open at a time (or none: the row tucks down to the fronts).
    static constexpr int numDrawers = 8;
    int fxDrawer = -1;
    juce::Rectangle<float> drawerR[numDrawers];
    void drawerTargets (juce::Rectangle<float>* out) const;
    bool drawersPlaced = false;
    juce::Rectangle<int> fxRow;
    void pullDrawer (int i);
    void layoutFxRow (bool snap);
    juce::Component* drawerComp (int i);
    // the open drawer's place in the spine line-up: a lit slot with an arrow toward the open drawer
    struct DrawerSlot : public juce::Component
    {
        DrawerSlot() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            const float cx = r.getCentreX();
            g.setColour (ui::ck::lime.withAlpha (0.18f));
            g.fillRoundedRectangle (r.reduced (2.f, 6.f), 2.f);
            g.setColour (ui::ck::lime.withAlpha (0.85f));
            g.fillRoundedRectangle (cx - 1.f, r.getY() + 8.f, 2.f, r.getHeight() - 16.f, 1.f);
            juce::Path a;   // small arrow at mid height, pointing right to the open drawer
            const float y = r.getCentreY();
            a.addTriangle (cx + 1.f, y - 5.f, cx + 1.f, y + 5.f, r.getRight() - 1.f, y);
            g.fillPath (a);
        }
    } drawerSlot;
    ui::DragOut masterDrag { juce::Colour (0xffc4ff4a), "MASTER" };
    juce::TextButton masterDragMenu { juce::CharPointer_UTF8 ("\xe2\x96\xbe") };   // file type, master / each track
    int masterSrc = 1;   // 0/1/2 = the last 4 / 8 / 16 bars of the master as it plays now, 3 = the last TAKE, 4 = each deck whole track + kit, 5 = all decks A-D in turn
    int masterFmt = 0, masterWhat = 0;   // 0 WAV, 1 AIFF, 2 MP3, 3 AAC (M4A) | 0 master, 1 master + each deck, 2 each deck
    juce::StringArray masterDragFiles();
    juce::Point<float> lastMousePos; double lastMouseMoveT = 0.0; juce::uint64 masterSig = 0; int masterQuiet = 0; float inDrawn = 1.f; juce::uint64 masterBpmKey = 0;
    juce::Array<juce::File> masterDragSources() const;
    // pickwhip
    void wire (bool fromFx, int index, juce::Point<int> screenPos, bool released);
    void drawCables (juce::Graphics&);
    bool wireLive = false, wireFx = false;
    int wireSrc = -1;
    juce::Point<float> wireEnd;
    juce::String cableKey;
    juce::OwnedArray<ui::ParamControl> topControls;
    juce::TextButton learnBtn { "MIDI LEARN" }, clearMapBtn { "CLEAR MAP" }, virtBtn { "VIRTUAL OUT" }, setupBtn { "AUDIO" },
        folderBtn { "MENU" }, saveBtn { "SAVE" }, undoBtn { "UNDO" }, redoBtn { "REDO" }, tremorBtn { "TREMOR" }, magnetBtn { "MAGNET" },
        keysBtn { "KEYS" };
    ui::BigPlayButton allPlayBtn;
    ui::GroupBox topGroups[5];   // PLAY, MASTER, RECORD + TAKE, LAPTOP KEYS, SETUP
    juce::ComboBox skinBox;
    juce::Label status, recStatus, takeStatus;
    ui::Scope masterScope;
    ui::BigBpm masterBpm;
    ui::InputMeter inMeter;
    juce::TooltipWindow tooltips { this, 700 };   // shows the hover help on knobs and buttons
    double tipShownAt = -1.0;
    int lastLearned = -1, lastHit = 0;
    juce::Point<float> shakeOffset;
    float shakeRot = 0.f;
    double lastTime = 0.0, lastAutosave = 0.0, lastBackupTick = 0.0;
    void offerCrashRestore();
    double lastUndoTick = 0.0;
    bool kitWasOn[Params::numDecks] {};   // KIT ON turns the deck's Loop Sample on (once, at the switch)
    void doUndo (bool redo);   // the app did not close normally: offer the newest autosave
    std::unique_ptr<juce::FileChooser> chooser;
    long long lastPulseBeat[Params::numDecks] {}, lastUnitBeat[Params::numFx] {};
};
