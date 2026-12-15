#include <typeinfo>
#include "PluginEditor.h"
#include "Pressure.h"
#include "RightClick.h"
#include "BinaryData.h"
#include "Metadata.h"
#include "AudioPanel.h"
#include "Updater.h"

juce::PropertiesFile* updateSettings();
void runUpdateCheck (juce::Component* parent, bool manual);
#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

using namespace ui;

//==============================================================================
// Value text shown inside knobs (and parsed back when typed)
namespace
{
enum class Fmt { percent, bpm, semis, rate, pan, beats, hp, lp, pos, filter, plain };

Fmt formatFor (const juce::String& id, const juce::NormalisableRange<float>& r)
{
    if (id.endsWith ("filter")) return Fmt::filter;
    if (id.endsWith ("stutRate") || id.endsWith ("sliceGrid") || id.endsWith ("sliceRange") || id.endsWith ("loopLen") || id.endsWith ("repLen") || id.endsWith ("chopRate") || id.endsWith ("chopLen") || id.endsWith ("jumpQ") || id.endsWith ("glitchGrid") || id.endsWith ("glitchSize") || id.endsWith ("glitchLen")
        || id == "gt_rate" || id == "pp_time") return Fmt::beats;
    if (id.endsWith ("_hp")) return Fmt::hp;
    if (id.endsWith ("_lp")) return Fmt::lp;
    if (id.endsWith ("chopPos") || id.endsWith ("glitchPos")) return Fmt::pos;
    if (id.containsIgnoreCase ("bpm")) return Fmt::bpm;
    if (id.endsWith ("pitch") || id == "pd_semi") return Fmt::semis;
    if (id.endsWith ("rate")) return Fmt::rate;
    if (id.endsWith ("pan")) return Fmt::pan;
    if (r.end <= 1.5f && r.start >= 0.f) return Fmt::percent;
    return Fmt::plain;
}

// beats (quarter notes) <-> musical names
const std::pair<double, const char*> beatNames[] {
    { 1.0 / 32, "1/128" }, { 1.0 / 16, "1/64" }, { 3.0 / 32, "1/64D" }, { 1.0 / 8, "1/32" }, { 3.0 / 16, "1/32D" }, { 1.0 / 4, "1/16" }, { 3.0 / 8, "1/16D" },
    { 1.0 / 2, "1/8" }, { 3.0 / 4, "1/8D" }, { 1.0, "1/4" }, { 1.5, "1/4D" }, { 2.0, "1/2" }, { 3.0, "1/2D" },
    { 4.0, "1 BAR" }, { 8.0, "2 BARS" }, { 16.0, "4 BARS" }, { 32.0, "8 BARS" }, { 64.0, "16 BARS" }, { 128.0, "32 BARS" } };

juce::String beatsToText (double b)
{
    for (auto& [v, name] : beatNames) if (std::abs (b / v - 1.0) < 0.012) return name;
    return b >= 4.0 ? juce::String (b / 4.0, 2) + " BAR" : juce::String (b, b < 0.1 ? 3 : 2) + "b";
}

double textToBeats (juce::String t)
{
    t = t.trim().toUpperCase();
    for (auto& [v, name] : beatNames) if (t == name) return v;
    const bool dotted = t.endsWith ("D");
    if (t.contains ("/"))
    {
        const double num = t.upToFirstOccurrenceOf ("/", false, false).getDoubleValue();
        const double den = t.fromFirstOccurrenceOf ("/", false, false).retainCharacters ("0123456789.").getDoubleValue();
        if (den > 0) return num / den * 4.0 * (dotted ? 1.5 : 1.0);      // note fraction -> beats
    }
    const double v = t.retainCharacters ("0123456789.").getDoubleValue();
    if (t.contains ("BAR")) return v * 4.0;
    return v;                                                          // plain number / "b" = beats
}

juce::String toText (Fmt f, double v)
{
    switch (f)
    {
        case Fmt::percent: return juce::String (juce::roundToInt (v * 100.0)) + "%";
        case Fmt::bpm:     return juce::String (v, 1);
        case Fmt::semis:   return (v > 0.05 ? "+" : "") + juce::String (v, 1);
        case Fmt::rate:    return juce::String (v, 2) + "x";
        case Fmt::beats:   return beatsToText (v);
        case Fmt::hp:
        case Fmt::lp:
            if ((f == Fmt::hp && v <= 20.5) || (f == Fmt::lp && v >= 19900.0)) return "OFF";
            return v >= 1000.0 ? (v >= 10000.0 ? juce::String (juce::roundToInt (v / 1000.0)) : juce::String (v / 1000.0, 1)) + "k" : juce::String (juce::roundToInt (v)) + "Hz";
        case Fmt::pos:     return std::abs (v) < 0.02 ? juce::String ("CTR") : (v < 0 ? "<" + juce::String (juce::roundToInt (-v * 100)) + "%"
                                                                                      : juce::String (juce::roundToInt (v * 100)) + "%>");
        case Fmt::pan:     return std::abs (v) < 0.01 ? juce::String ("C") : (v < 0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (v) * 100.0));
        case Fmt::filter:  return std::abs (v) <= 0.02 ? juce::String ("OFF") : (v < 0 ? "LP " : "HP ") + juce::String (juce::roundToInt (std::abs (v) * 100.0));
        default:           return juce::String (v, 2);
    }
}

double fromText (Fmt f, const juce::String& t)
{
    auto s = t.trim();
    switch (f)
    {
        case Fmt::percent: return s.retainCharacters ("0123456789.-").getDoubleValue() / 100.0;
        case Fmt::pan:
        {
            const double v = s.retainCharacters ("0123456789.").getDoubleValue() / 100.0;
            return s.startsWithIgnoreCase ("L") || s.startsWith ("-") ? -v : v;
        }
        case Fmt::beats: return textToBeats (s);
        case Fmt::filter:
        {
            if (s.equalsIgnoreCase ("off")) return 0.0;
            const double v = s.retainCharacters ("0123456789.").getDoubleValue() / 100.0;
            return s.startsWithIgnoreCase ("L") || s.startsWith ("-") ? -v : v;
        }
        case Fmt::hp: case Fmt::lp:
        {
            if (s.equalsIgnoreCase ("off")) return f == Fmt::hp ? 20.0 : 20000.0;
            const double v = s.retainCharacters ("0123456789.").getDoubleValue();
            return s.containsIgnoreCase ("k") ? v * 1000.0 : v;
        }
        case Fmt::pos:
        {
            if (s.equalsIgnoreCase ("ctr") || s.equalsIgnoreCase ("c")) return 0.0;
            const double v = s.retainCharacters ("0123456789.").getDoubleValue() / 100.0;
            return s.startsWith ("<") || s.startsWith ("-") ? -v : v;
        }
        default: return s.retainCharacters ("0123456789.-").getDoubleValue();
    }
}

// Magnetic detents per kind of knob (major ones draw bigger ticks)
void makeDetents (Fmt f, float lo, float hi, std::vector<double>& d, std::vector<bool>& major)
{
    auto add = [&] (double v, bool m) { if (v >= lo - 1e-6 && v <= hi + 1e-6) { d.push_back (v); major.push_back (m); } };
    switch (f)
    {
        case Fmt::percent: for (int k = 0; k <= 8; ++k) add (k * 0.25, k % 2 == 0); break;
        case Fmt::bpm:
            for (int b = 40; b <= 240; b += 10) add (b, b % 20 == 0);
            add (128, true); add (174, true); add (85, false); add (95, false);
            break;
        case Fmt::semis: for (int st = -24; st <= 24; ++st) add (st, st % 12 == 0 || std::abs (st) == 7 || std::abs (st) == 5); break;
        case Fmt::rate: for (double r : { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0 }) add (r, r == 0.5 || r == 1.0 || r == 2.0); break;
        case Fmt::pan: for (double p : { -1.0, -0.5, 0.0, 0.5, 1.0 }) add (p, p == 0.0); break;
        case Fmt::pos: for (double p : { -1.0, -0.5, 0.0, 0.5, 1.0 }) add (p, p != 0.5 && p != -0.5); break;
        case Fmt::filter: for (double p : { -1.0, -0.5, 0.0, 0.5, 1.0 }) add (p, p == 0.0); break;
        case Fmt::hp: case Fmt::lp:
            for (double hz : { 20.0, 50.0, 100.0, 230.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
                add (hz, hz == 230.0 || hz == 1000.0 || hz == 100.0 || hz == 10000.0 || hz == 20.0 || hz == 20000.0);
            break;
        case Fmt::beats:
            add (1.0 / 32, true);   // 1/128 note (glitch size)
            for (double b : Params::beatDetents) add (b, true);
            for (double b : Params::beatDetentsDotted) add (b, false);
            break;
        default: break;
    }
    // keep sorted (paired)
    std::vector<size_t> idx (d.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort (idx.begin(), idx.end(), [&] (size_t a, size_t b) { return d[a] < d[b]; });
    std::vector<double> d2; std::vector<bool> m2;
    for (auto i : idx) { d2.push_back (d[i]); m2.push_back (major[i]); }
    d.swap (d2); major.swap (m2);
}

void drawLearnOverlay (juce::Graphics& g, juce::Component& c, MeltdeckProcessor& proc, int target)
{
    if (! proc.learnMode.load() || target < 0) return;
    const bool selected = proc.getLearnTarget() == target;
    const bool mapped = proc.describeMappingFor (target).isNotEmpty();
    g.setColour (selected ? learn : learn.withAlpha (0.3f));
    g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1.f), 4.f, selected ? 2.5f : 1.f);
    if (mapped) { g.setColour (learn); g.fillEllipse ((float) c.getWidth() - 8.f, 2.f, 6.f, 6.f); }
}
} // namespace

//==============================================================================
double Knob::snapValue (double v, DragMode)
{
    if (detents.empty() || ! (magnetOn && magnetOn()) || juce::ModifierKeys::currentModifiers.isShiftDown()) return v;
    const double p = valueToProportionOfLength (v);
    for (size_t i = 0; i < detents.size(); ++i)
    {
        const double dp = valueToProportionOfLength (detents[i]);
        double gap = 1.0;
        if (i > 0) gap = juce::jmin (gap, dp - valueToProportionOfLength (detents[i - 1]));
        if (i + 1 < detents.size()) gap = juce::jmin (gap, valueToProportionOfLength (detents[i + 1]) - dp);
        // major detents pull harder; the window never covers more than ~40% of the gap, so fine-tuning in between stays possible
        const double window = juce::jmin (majorDetent[i] ? 0.035 : 0.02, gap * (majorDetent[i] ? 0.4 : 0.28));
        if (std::abs (p - dp) < window) return detents[i];
    }
    return v;
}

void Knob::ValueTip::paint (juce::Graphics& g)
{
    // the name on top, the value big under it
    auto r = getLocalBounds().toFloat().reduced (3.f);
    g.setColour (juce::Colours::black.withAlpha (0.3f)); g.fillRoundedRectangle (r.translated (2.f * ck::sx(), 2.f), 4.f);
    g.setColour (ck::daylight ? juce::Colour (0xfffbf5e8) : juce::Colour (0xf20a0d12)); g.fillRoundedRectangle (r, 4.f);
    g.setColour (ck::daylight ? ck::inkC : ck::lime.withAlpha (0.85f)); g.drawRoundedRectangle (r, 4.f, 1.2f);
    auto in = r.reduced (6.f, 3.f);
    if (name.isNotEmpty())
    {
        g.setFont (ck::mono (10.5f));
        g.setColour (ck::daylight ? ck::inkC.withAlpha (0.8f) : ck::stencil);
        fitText (g, name, in.removeFromTop (13.f), juce::Justification::centred);
    }
    g.setFont (ck::mono (15.f));
    g.setColour (ck::daylight ? ck::inkC : ck::phos);
    fitText (g, text, in, juce::Justification::centred);
}

juce::String Knob::tipName() const
{
    if (popupName.isNotEmpty()) return popupName;
    return const_cast<Knob*> (this)->getTooltip().upToFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (":", false, false).toUpperCase();
}

void Knob::showTip()
{
    const auto nm = tipName(), val = getTextFromValue (getValue());
    // the status bar of the main window always has it
    knobReadout = (nm.isNotEmpty() ? nm + "   " : juce::String()) + val;
    knobReadoutUntil = juce::Time::getMillisecondCounter() + 2500;
    auto* top = getTopLevelComponent();
    if (top == nullptr || top == this) return;
    if (valueTipMode == 0) { if (tip != nullptr) tip->setVisible (false); return; }
    if (tip == nullptr) tip = std::make_unique<ValueTip>();
    if (tip->getParentComponent() != top) top->addChildComponent (*tip);
    // one value pop-up at a time: hide the one another knob left up (they stacked on top of each other)
    static juce::Component::SafePointer<juce::Component> shown;
    if (shown != nullptr && shown.getComponent() != tip.get()) shown->setVisible (false);
    shown = tip.get();
    tip->name = nm; tip->text = val;
    const int w = juce::jlimit (84, 340, 24 + (int) juce::jmax (ck::mono (10.5f).getStringWidthFloat (nm), ck::mono (15.f).getStringWidthFloat (val))),
              h = nm.isNotEmpty() ? 44 : 30;
    const auto kb = top->getLocalArea (this, getLocalBounds());
    // over the knob; under it when there is no room over it: never on the knob itself
    auto b = juce::Rectangle<int> (w, h).withCentre ({ kb.getCentreX(), kb.getY() - h / 2 - 2 });
    if (b.getY() < 0) b.setY (kb.getBottom() + 2);
    tip->setBounds (b.constrainedWithin (top->getLocalBounds()));
    tip->setVisible (true);
    tip->toFront (false);
    tip->repaint();
}

void Knob::flashValue()
{
    showTip();
    if (tip != nullptr && tip->isVisible() && ! turning) tip->hideSoon();
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double was = getValue();
    juce::Component::SafePointer<Knob> safe (this);
    juce::Slider::mouseWheelMove (e, w);
    if (safe != nullptr && getValue() != was) flashValue();
}

void Knob::valueChanged()
{
    juce::Slider::valueChanged();
    if (turning) showTip();
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    ++typeTicket;   // a second click (double-click reset) cancels the box the first click was about to open
    dragged = false;
    resetClick = e.mods.isAltDown();
    turning = true;
    // the hover help goes away while a knob turns (it covered the controls next to it)
    for (auto* c = getParentComponent(); c != nullptr; c = c->getParentComponent())
        for (auto* ch : c->getChildren())
            if (auto* tw = dynamic_cast<juce::TooltipWindow*> (ch)) tw->hideTip();
    showTip();
    if (tip != nullptr) tip->stayUp();
    if (resetClick) { setValue (defaultValue, juce::sendNotificationSync); return; }
    juce::Slider::mouseDown (e);
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (resetClick) return;
    if (e.getDistanceFromDragStart() > 2) dragged = true;
    juce::Slider::mouseDrag (e);
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    turning = false;
    if (tip != nullptr) tip->hideSoon();
    if (resetClick) { resetClick = false; return; }
    juce::Slider::mouseUp (e);
    if (dragged || (learnActive && learnActive()) || e.mods.isPopupMenu() || ! isEnabled()) return;
    if (onClickToType)
    {
        if (tip != nullptr) tip->setVisible (false);   // the typing box takes its place
        onClickToType();
        return;
    }
    if (e.getNumberOfClicks() > 1) return;   // a double-click resets (where the knob does that), no box
    if (! isDoubleClickReturnEnabled()) { startTyping(); return; }
    // wait out the double-click time, so a double-click still resets
    const int ticket = typeTicket;
    juce::Component::SafePointer<Knob> safe (this);
    juce::Timer::callAfterDelay (juce::MouseEvent::getDoubleClickTimeout() + 20, [safe, ticket]
    {
        if (safe != nullptr && safe->typeTicket == ticket && ! safe->isMouseButtonDown()) safe->startTyping();
    });
}

Knob::~Knob() { clickAway.reset(); typer.reset(); }

double Knob::valueFromTyped (const juce::String& raw)
{
    const auto t = raw.trim();
    if (t.isEmpty()) return getValue();
    if (valueFromTextFunction) return juce::jlimit (getMinimum(), getMaximum(), valueFromTextFunction (t));
    auto norm = [] (const juce::String& s) { return s.toUpperCase().removeCharacters (" \t"); };
    auto tagOf = [] (const juce::String& s) { return s.toUpperCase().removeCharacters (" \t0123456789.-+"); };
    auto numOf = [] (const juce::String& s)   // the first number in the text ("4/16" = 4, "HP 40%" = 40, "-3.5 dB" = -3.5)
    {
        const int i = s.indexOfAnyOf ("0123456789.-");
        if (i < 0) return 0.0;
        int j = i + 1;
        while (j < s.length() && juce::String ("0123456789.").containsChar (s[j])) ++j;
        return s.substring (i, j).getDoubleValue();
    };
    const bool hasNum = t.containsAnyOf ("0123456789");
    if (! textFromValueFunction) return juce::jlimit (getMinimum(), getMaximum(), numOf (t));
    // the knob shows its own words (1/16, 2 BARS, HP 40%, AS CUT ...): find the value whose text matches what was typed
    const auto nt = norm (t), tt = tagOf (t);
    const double tn = numOf (t);
    double best = getValue(), bestErr = 1.0e30;
    const int N = 4000;
    for (int i = 0; i <= N; ++i)
    {
        const double v = getMinimum() + (getMaximum() - getMinimum()) * i / N;
        const auto d = getTextFromValue (v);
        double err;
        if (norm (d) == nt) err = std::abs (v - getValue()) * 1.0e-9;            // the very text: take it
        else if (! hasNum) err = norm (d).startsWith (nt) ? 1.0 : 1.0e20;        // a word (OFF, STAB, AS CUT): its start is enough
        else if (tt.isNotEmpty() && tagOf (d) != tt) continue;                   // a typed unit / side must match (BAR, /16, HP, %)
        else err = 10.0 + std::abs (numOf (d) - tn);
        if (err < bestErr) { bestErr = err; best = v; }
    }
    return bestErr < 1.0e19 ? best : getValue();
}

void Knob::startTyping()
{
    auto* parent = getParentComponent();
    if (parent == nullptr || typer != nullptr) return;
    if (tip != nullptr) tip->setVisible (false);
    typer = std::make_unique<juce::TextEditor>();
    typer->setFont (bold (13.f));
    typer->setJustification (juce::Justification::centred);
    typer->setText (getTextFromValue (getValue()), false);
    typer->setSelectAllWhenFocused (true);
    auto kb = getBounds().withSizeKeepingCentre (juce::jmax (60, getWidth()), 22);
    kb = kb.constrainedWithin (parent->getLocalBounds());
    typer->setBounds (kb);
    typer->setAlwaysOnTop (true);
    parent->addAndMakeVisible (*typer);
    juce::Component::SafePointer<Knob> safe (this);
    typer->onReturnKey = [safe] { if (safe) safe->finishTyping (true); };
    typer->onEscapeKey = [safe] { if (safe) safe->finishTyping (false); };
    typer->onFocusLost = [safe] { if (safe) safe->finishTyping (true); };
    clickAway = std::make_unique<ClickAwayCloser> (*typer, [safe] { if (safe) safe->finishTyping (true); });
    typer->grabKeyboardFocus();
}

void Knob::finishTyping (bool commit)
{
    if (typer == nullptr || ! typer->isVisible()) return;
    typer->setVisible (false);
    if (commit && typer->getText().trim().isNotEmpty())
        setValue (valueFromTyped (typer->getText()), juce::sendNotificationSync);
    juce::Component::SafePointer<Knob> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe) { safe->clickAway.reset(); safe->typer.reset(); } });   // not inside its own callback
}

//==============================================================================
// Hover help for a knob: what it does (the knob shows its value; click the number to type one, Alt-click resets)
static juce::String describeParam (const juce::String& id, const juce::String& name)
{
    auto key = id;
    if (key.length() > 3 && key[0] == 'd' && juce::CharacterFunctions::isDigit (key[1]) && key[2] == '_') key = key.substring (3);
    static const std::pair<const char*, const char*> help[] {
        { "gain", "Deck volume." }, { "trim", "TRACK GAIN: -24 .. +24 dB before the deck volume, to bring a quiet or loud file (and its kit) to level." }, { "pan", "Left / right position of the deck." },
        { "pitch", "Pitch in semitones. With KEY on the tempo stays; with KEY off it also changes speed." },
        { "rate", "Playback speed when SYNC is off (greyed while synced)." },
        { "filter", "One-knob filter: left of centre cuts highs (low-pass), right cuts lows (high-pass), centre = off." },
        { "jumpQ", "Jump grid: the step that cues, clicks on the waveform and slices snap to (with QUANT on)." },
        { "loopLen", "Loop length: how much LOOP repeats from the grid point at the playhead." },
        { "repLen", "Repeat length: the slice REPEAT loops while the track runs on underneath." },
        { "chopRate", "Chop step: the size of each random chop." }, { "chopLen", "Chop length: how far back (or ahead) the chops are taken from." },
        { "chopPos", "Chop position: where the chop window sits (behind, around or ahead of the playhead)." },
        { "stutRate", "Stutter rate: the length of the slice that retriggers." }, { "stutRoll", "Stutter roll: speeds the retrigger up while held." },
        { "stutDecay", "Stutter decay: each retrigger is quieter than the last." },
        { "glitchAmt", "Glitch chance: how often a step glitches." }, { "glitchGrid", "Glitch step: the grid the glitches land on." },
        { "glitchLen", "Glitch length: how far from the playhead a glitch grabs sound." }, { "glitchPos", "Glitch position: where the glitch window sits." },
        { "glitchSize", "Glitch size: how long each glitch hit is." }, { "mash", "Data mash: smear, bit damage, byte swap, decimate." },
        { "tdDepth", "Time distort depth: how strong the tape stop / wobble / warp is." },
        { "loopVol", "Loop volume: the track's own level under the kit." }, { "kitVol", "Kit volume: the breakdown kit's level." },
        { "eqOut", "Track EQ output gain (after the 8 bands)." },
        { "loopFxM", "FX on the loop's MID (the centre, L + R). Off: the centre of the loop skips the deck FX." }, { "loopFxS", "FX on the loop's SIDE (the width, L - R). Off: the sides of the loop skip the deck FX." }, { "kitFxM", "FX on the kit's MID (the centre, L + R). Off: the centre of the kit skips the deck FX." }, { "kitFxS", "FX on the kit's SIDE (the width, L - R). Off: the sides of the kit skip the deck FX." }, { "lkDuckAmt", "Loop / kit duck depth: how far the ducked part dips (pick which part in the DUCK box)." },
        { "duck", "How hard this deck dips under the deck its cable goes into." },
        { "sliceRange", "Slice range: how far from cue 1 the slices are taken." }, { "sliceGrid", "Slice space: how far apart the slices are." },
        { "slices", "Track cuts: how many slices for Slice By: Track." }, { "seqFill", "Scatter fill: how many steps DICE fills." },
        { "bpm", "Master tempo. Drag, or click to type." }, { "mgain", "Master volume." }, { "inMon", "Input monitor: hear what you record." }, { "inGain", "REC GAIN: -24 .. +24 dB on what you record (and on the monitor and the input meter)." },
        { "pd_semi", "Pitch distort: pitch shift in semitones." }, { "pd_jit", "Pitch distort: random pitch wobble." }, { "pd_mix", "Pitch distort: wet / dry." },
        { "ds_drive", "Distort: drive." }, { "ds_crush", "Distort: bit / sample-rate crush." }, { "ds_mix", "Distort: wet / dry." },
        { "gt_depth", "Gate: how far the gate closes." }, { "ml_amt", "Melt: amount." }, { "ml_wob", "Melt: wobble." }, { "ml_mix", "Melt: wet / dry." },
        { "fz_size", "Freeze: grain size." }, { "fz_jit", "Freeze: grain jitter." }, { "fz_mix", "Freeze: wet / dry." },
        { "pp_fb", "Ping-pong delay: feedback (how many echoes)." }, { "pp_mix", "Ping-pong delay: wet / dry." },
        { "rv_size", "Reverb: room size." }, { "rv_damp", "Reverb: damping (darker tail)." }, { "rv_mix", "Reverb: wet / dry." },
        { "mb_amt", "Squash: compression amount." }, { "mb_low", "Squash: low band level." }, { "mb_mid", "Squash: mid band level." },
        { "mb_high", "Squash: high band level." }, { "mb_clip", "Squash: soft-clip drive." },
    };
    for (auto& [k, t] : help) if (key == k) return t;
    if (key.startsWith ("eq") || key.contains ("Eq")) return name + " (track EQ).";
    if (key.startsWith ("stemVol") || key.startsWith ("sv")) return name + ": this stem's volume.";
    return name + ".";
}

//==============================================================================
namespace ui::rclick
{
static std::map<int, std::function<void()>>& menus() { static std::map<int, std::function<void()>> m; return m; }
void setMenu (juce::Component& c, std::function<void()> fn)
{
    static int next = 1;
    int id = (int) c.getProperties().getWithDefault ("rmenu", 0);
    if (id == 0) { id = next++; c.getProperties().set ("rmenu", id); }
    menus()[id] = std::move (fn);
}
bool callMenu (juce::Component& c)
{
    const int id = (int) c.getProperties().getWithDefault ("rmenu", 0);
    if (id == 0) return false;
    auto it = menus().find (id);
    if (it == menus().end() || it->second == nullptr) return false;
    auto fn = it->second;   // (a copy: the menu may replace itself)
    fn();
    return true;
}
}

// the menu of a knob or a switch: type a value, back to default (switch on / off from the menu)
static void controlMenu (juce::Component& at)
{
    ParamControl* pc = nullptr;
    Knob* kn = nullptr;
    for (auto* x = &at; x != nullptr; x = x->getParentComponent())
    {
        if (kn == nullptr) kn = dynamic_cast<Knob*> (x);
        if ((pc = dynamic_cast<ParamControl*> (x)) != nullptr) break;
    }
    if (pc == nullptr && kn == nullptr) return;
    juce::PopupMenu m;
    juce::String name = pc != nullptr && pc->param != nullptr ? pc->param->getName (40) : (kn != nullptr ? kn->popupName : juce::String());
    if (name.isNotEmpty()) m.addSectionHeader (name.toUpperCase());
    if (kn != nullptr) m.addItem (1, "Type a value...");
    if (pc != nullptr && pc->isToggle() && pc->param != nullptr) m.addItem (3, pc->param->getValue() > 0.5f ? "Switch off" : "Switch on");
    m.addItem (2, "Back to default");
    juce::Component::SafePointer<juce::Component> sk (kn), sp (pc);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [sk, sp] (int res)
    {
        auto* k = dynamic_cast<Knob*> (sk.getComponent());
        auto* c = dynamic_cast<ParamControl*> (sp.getComponent());
        if (res == 1 && k != nullptr) k->startTyping();
        if (res == 2)
        {
            if (c != nullptr && c->param != nullptr) c->param->setValueNotifyingHost (c->param->getDefaultValue());
            else if (k != nullptr) k->setValue (k->defaultValue, juce::sendNotificationSync);
        }
        if (res == 3 && c != nullptr && c->param != nullptr) c->param->setValueNotifyingHost (c->param->getValue() > 0.5f ? 0.f : 1.f);
    });
}

RightClickGuard::RightClickGuard (juce::Component& r) : root (r)
{
    setAlwaysOnTop (true);
    setInterceptsMouseClicks (true, false);
}

juce::Component* RightClickGuard::targetAt (juce::Point<int> p)
{
    probing = true;
    auto* t = root.getComponentAt (p);
    probing = false;
    return t;
}

bool RightClickGuard::takes (juce::Point<int> p)
{
    auto* t = targetAt (p);
    return t != nullptr && ! t->getProperties().contains ("rclick");
}

bool RightClickGuard::hitTest (int x, int y)
{
    if (probing || resolving || ! juce::ModifierKeys::currentModifiers.isPopupMenu()) return false;
    return takes (juce::Point<int> (x, y) + getPosition());
}

void RightClickGuard::toParent (juce::Component& from, const juce::MouseEvent& e)
{
    for (auto* c = from.getParentComponent(); c != nullptr; c = c->getParentComponent())
        if (c->getProperties().contains ("rclick")) { c->mouseDown (e.getEventRelativeTo (c)); return; }
}

void RightClickGuard::mouseDown (const juce::MouseEvent& e)
{
    const auto p = root.getLocalPoint (this, e.getPosition());
    for (auto* c = targetAt (p); c != nullptr && c != &root; c = c->getParentComponent())
    {
        if (rclick::callMenu (*c)) return;
        if (dynamic_cast<Knob*> (c) != nullptr || dynamic_cast<ParamControl*> (c) != nullptr) { controlMenu (*c); return; }
        if (c->getProperties().contains ("rclick")) { c->mouseDown (e.getEventRelativeTo (c)); return; }
    }
}

void ui::rclick::open (juce::Component& top, juce::Point<int> p)
{
    const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier);
    const auto was = juce::ModifierKeys::currentModifiers;
    juce::ModifierKeys::currentModifiers = right;   // (a cable only takes the mouse for a right-click)
    RightClickGuard::resolving = true;
    auto* t = top.getComponentAt (p);
    RightClickGuard::resolving = false;
    juce::ModifierKeys::currentModifiers = was;
    if (t == nullptr || t->isCurrentlyBlockedByAnotherModalComponent()) return;
    for (auto* c = t; c != nullptr; c = c->getParentComponent())
    {
        if (callMenu (*c)) return;
        const bool text = dynamic_cast<juce::TextEditor*> (c) != nullptr;   // its own cut / copy / paste menu
        if (! text && (dynamic_cast<Knob*> (c) != nullptr || dynamic_cast<ParamControl*> (c) != nullptr)) { controlMenu (*c); return; }
        if (text || c->getProperties().contains ("rclick"))
        {
            // only the press, marked as a right-click: no drag, no release, no double-click ever follows
            const auto lp = c->getLocalPoint (&top, p).toFloat();
            const auto now = juce::Time::getCurrentTime();
            c->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), lp, right, 0.f, 0.f, 0.f, 0.f, 0.f, c, c, now, lp, now, 1, false));
            return;
        }
    }
}

// A pop-up window is not under the main window's guard: this wraps its content so a right-click there never acts
// either (a button does not click, a knob gives its menu)
namespace
{
struct GuardedPopup : public juce::Component
{
    explicit GuardedPopup (std::unique_ptr<juce::Component> c) : inner (std::move (c)), guard (*this)
    {
        addAndMakeVisible (*inner);
        addAndMakeVisible (guard);
        setSize (inner->getWidth(), inner->getHeight());
    }
    void resized() override { inner->setBounds (getLocalBounds()); guard.setBounds (getLocalBounds()); }
    void childBoundsChanged (juce::Component* c) override { if (c == inner.get() && inner->getBounds() != getLocalBounds()) setSize (inner->getWidth(), inner->getHeight()); }
    std::unique_ptr<juce::Component> inner;
    RightClickGuard guard;
};
}
std::unique_ptr<juce::Component> ui::guardedPopup (std::unique_ptr<juce::Component> c) { return std::make_unique<GuardedPopup> (std::move (c)); }

ParamControl::ParamControl (MeltdeckProcessor& p, const juce::String& id, const juce::String& text_, juce::Colour accent) : proc (p)
{
    target = proc.targetForParam (id);
    pid = id;
    param = proc.apvts.getParameter (id);
    getProperties().set ("lt", target);
    auto* prm = proc.apvts.getParameter (id);
    jassert (prm != nullptr);
    label.setText (text_.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (bold (9.f));
    label.setColour (juce::Label::textColourId, dim);
    label.setInterceptsMouseClicks (false, false);
    label.setMinimumHorizontalScale (0.5f);   // (squeeze, never cut, when TEXT SIZE is up)

    if (dynamic_cast<juce::AudioParameterBool*> (prm) != nullptr)
    {
        button = std::make_unique<juce::TextButton> (text_.toUpperCase());
        button->setClickingTogglesState (true);
        button->setColour (juce::TextButton::buttonOnColourId, accent);
        addAndMakeVisible (*button);
        ba = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *button);
    }
    else if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (prm))
    {
        combo = std::make_unique<juce::ComboBox>();
        combo->addItemList (ch->choices, 1);
        addAndMakeVisible (*combo);
        addAndMakeVisible (label);
        ca = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, *combo);
    }
    else
    {
        auto* fp = dynamic_cast<juce::RangedAudioParameter*> (prm);
        const auto fmt = formatFor (id, fp->getNormalisableRange());
        slider = std::make_unique<Knob>();
        slider->setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider->onClickToType = [this] { startTyping(); };
        slider->learnActive = [this] { return proc.learnMode.load(); };
        slider->magnetOn = [this] { return proc.magnet.load(); };
        // speed-sensitive drag: slow = fine, fast = big moves (hold Cmd for plain drag, Shift to ignore magnets)
        slider->setVelocityBasedMode (true);
        slider->setVelocityModeParameters (0.9, 1, 0.05, true);
        addAndMakeVisible (*slider);
        addAndMakeVisible (label);
        slider->getProperties().set ("pid", id);   // lets the skin pick an icon (Gonzo pills)
        sa = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *slider);
        // the attachment installs the parameter's own text functions, so ours go on afterwards
        slider->textFromValueFunction = [fmt] (double v) { return toText (fmt, v); };
        slider->valueFromTextFunction = [fmt] (const juce::String& t) { return fromText (fmt, t); };
        makeDetents (fmt, fp->getNormalisableRange().start, fp->getNormalisableRange().end, slider->detents, slider->majorDetent);
        slider->setTooltip (describeParam (id, prm->getName (64)));
        slider->popupName = text_.toUpperCase();
        slider->defaultValue = fp->convertFrom0to1 (fp->getDefaultValue());
    }
}

void ParamControl::startTyping()
{
    if (slider == nullptr || typer != nullptr) return;
    typer = std::make_unique<juce::TextEditor>();
    typer->setFont (bold (13.f));
    typer->setJustification (juce::Justification::centred);
    typer->setText (slider->getTextFromValue (slider->getValue()), false);
    typer->setSelectAllWhenFocused (true);
    auto kb = slider->getBounds();
    typer->setBounds (kb.withSizeKeepingCentre (juce::jmax (52, kb.getWidth()), 22));
    addAndMakeVisible (*typer);
    juce::Component::SafePointer<ParamControl> safe (this);
    typer->onReturnKey = [safe] { if (safe) safe->finishTyping (true); };
    typer->onEscapeKey = [safe] { if (safe) safe->finishTyping (false); };
    typer->onFocusLost = [safe] { if (safe) safe->finishTyping (true); };
    clickAway = std::make_unique<ClickAwayCloser> (*typer, [safe] { if (safe) safe->finishTyping (true); });
    typer->grabKeyboardFocus();
}

void ParamControl::finishTyping (bool commit)
{
    if (typer == nullptr) return;
    if (commit && typer->getText().trim().isNotEmpty())
        slider->setValue (slider->getValueFromText (typer->getText()), juce::sendNotificationSync);
    juce::Component::SafePointer<ParamControl> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe) { safe->clickAway.reset(); safe->typer.reset(); } }); // don't delete it inside its own callback
    typer->setVisible (false);
}

void ParamControl::resized()
{
    auto r = getLocalBounds();
    if (button) { button->setBounds (r); return; }
    if (label.isVisible()) label.setBounds (r.removeFromBottom (juce::roundToInt (labelPx + 1.f)));
    if (combo) combo->setBounds (r.withSizeKeepingCentre (r.getWidth(), juce::jmin (24, r.getHeight())));
    if (slider) slider->setBounds (r);
}

void ParamControl::paintOverChildren (juce::Graphics& g) { drawLearnOverlay (g, *this, proc, target); }
void ActionButton::paintOverChildren (juce::Graphics& g) { drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]); }

//==============================================================================
void Scope::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (ink.withAlpha (0.6f));
    g.fillRoundedRectangle (r, 4.f);
    g.setColour (col.withAlpha (0.12f));
    for (float x = r.getX() + 8; x < r.getRight(); x += 8.f) g.drawVerticalLine ((int) x, r.getY() + 2, r.getBottom() - 2);
    g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());

    const int N = ScopeBuffer::size, show = 512;
    const int w = buf.write.load();
    int start = (w - show - 1 + N) & (N - 1);
    for (int k = 0; k < N - show * 2; ++k)  // rising zero-crossing trigger keeps the trace still
    {
        const int i = (w - show - 2 - k + 2 * N) & (N - 1);
        if (buf.data[(size_t) i] <= 0.f && buf.data[(size_t) ((i + 1) & (N - 1))] > 0.f) { start = i; break; }
    }
    // about one point per pixel (a 512-point zigzag in a 100 px box cost CoreGraphics a lot and looked the same)
    juce::Path p;
    const int pts = juce::jlimit (2, show, (int) r.getWidth() + 1);
    p.preallocateSpace (pts * 3 + 4);
    for (int x = 0; x < pts; ++x)
    {
        const int i0 = x * (show - 1) / (pts - 1), i1 = juce::jmax (i0 + 1, (x + 1) * (show - 1) / (pts - 1));
        float v = 0.f;   // the sample with the largest swing in this pixel keeps the peaks
        for (int i = i0; i < i1 && i < show; ++i) { const float u = buf.data[(size_t) ((start + i) & (N - 1))]; if (std::abs (u) > std::abs (v)) v = u; }
        v = juce::jlimit (-1.f, 1.f, v);
        const float px = r.getX() + r.getWidth() * x / (pts - 1), py = r.getCentreY() - v * r.getHeight() * 0.44f;
        if (x == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    g.setColour (col.withAlpha (0.3f));
    g.strokePath (p, juce::PathStrokeType (3.f));
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (1.2f));
    g.setColour (juce::Colour (0xff3a3f4a));
    g.drawRoundedRectangle (r, 4.f, 1.f);
}

//==============================================================================
void ArtView::mouseDown (const juce::MouseEvent&) { dragging = false; }

void ArtView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || proc.getDeck (deck).getSampleForGui() == nullptr) return;
    if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragging = true;
        auto img = createComponentSnapshot (getLocalBounds()).rescaled (juce::jmax (1, getWidth() * 3 / 4), juce::jmax (1, getHeight() * 3 / 4));
        dc->startDragging ("deck:" + juce::String (deck), this, juce::ScaledImage (img), true);
    }
}

void ArtView::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging && getParentComponent() != nullptr) getParentComponent()->mouseDown (e.getEventRelativeTo (getParentComponent()));
    dragging = false;
}

void ArtView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
    auto s = proc.getDeck (deck).getSampleForGui();
    g.setColour (ck::daylight ? ck::shadowCol() : ink);
    g.fillRoundedRectangle (r.translated (2.5f * ck::sx(), 2.5f), 6.f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip;
        clip.addRoundedRectangle (r, 6.f);
        g.reduceClipRegion (clip);
        if (s != nullptr && s->info.artwork.isValid())
            g.drawImage (s->info.artwork, r, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
        else
        {
            g.setGradientFill (juce::ColourGradient (deckCol[deck].withAlpha (0.7f), r.getTopLeft(), plate2, r.getBottomRight(), false));
            g.fillRect (r);
            // manga speed lines
            g.setColour (juce::Colours::white.withAlpha (0.15f));
            auto c = r.getCentre();
            for (int k = 0; k < 24; ++k)
            {
                const float a = k * juce::MathConstants<float>::twoPi / 24.f;
                g.drawLine (c.x + std::cos (a) * r.getWidth() * 0.22f, c.y + std::sin (a) * r.getWidth() * 0.22f,
                            c.x + std::cos (a) * r.getWidth(), c.y + std::sin (a) * r.getWidth(), 1.f);
            }
            g.setColour (ink);
            g.setFont (bold (36.f));
            fitText (g, juce::String (deck + 1), r.translated (2.f * ck::sx(), 2.f), juce::Justification::centred);
            g.setColour (juce::Colours::white);
            fitText (g, juce::String (deck + 1), r, juce::Justification::centred);
        }
    }
    drawHolo (g, r, 6.f, skin, 2.2f, 31 + deck * 5); // trading-card foil, strongest on the art
    g.setColour (ink);
    g.drawRoundedRectangle (r, 6.f, 2.5f);
}

//==============================================================================
bool Waveform::getView (double& v0, double& v1) const
{
    auto s = proc.getDeck (deck).getSampleForGui();
    if (s == nullptr) return false;
    const double len = (double) s->length();
    if (zoom <= 0.0) { v0 = 0.0; v1 = len; return true; }
    const double spb = proc.getDeck (deck).gridFor (*s).spbAt (proc.getDeck (deck).uiPos.load());
    const double z = juce::jlimit (0.0, 5.0, zoom);
    const int a = juce::jmin (4, (int) z);
    const double wide = a == 0 ? len : juce::jmin (len, zoomBeats[a] * spb), near = juce::jmin (len, zoomBeats[a + 1] * spb);   // (never wider than the track)
    const double span = wide * std::pow (near / wide, z - a);   // smooth between two steps
    v0 = proc.getDeck (deck).uiPos.load() - span * 0.5;   // playhead stays centred while zoomed
    v0 *= juce::jlimit (0.0, 1.0, 2.0 * std::log2 (len / juce::jmax (1.0, span)));   // (from the whole track: the view glides to the playhead)
    v1 = v0 + span;
    return true;
}

void Waveform::zoomBy (double oct)
{
    auto s = proc.getDeck (deck).getSampleForGui();
    if (s == nullptr || ! std::isfinite (oct)) return;
    const double spb = proc.getDeck (deck).gridFor (*s).spbAt (proc.getDeck (deck).uiPos.load());
    double z = juce::jlimit (0.0, 5.0, zoom);
    for (int guard = 0; guard < 12 && std::abs (oct) > 1.0e-6; ++guard)
    {
        // each step of the knob is so many octaves wide: the picture follows the fingers at the same rate everywhere
        const int a = oct > 0 ? juce::jmin (4, (int) std::floor (z + 1.0e-9)) : juce::jmax (0, (int) std::ceil (z - 1.0e-9) - 1);
        const double len = (double) s->length(), wide = a == 0 ? len : juce::jmin (len, zoomBeats[a] * spb);
        const double width = std::log2 (wide / juce::jmax (1.0, juce::jmin (len, zoomBeats[a + 1] * spb)));
        if (width < 0.01) { z = oct > 0 ? a + 1 : a; if (z <= 0.0 || z >= 5.0) break; continue; }   // a short track: this step shows the same
        const double room = (oct > 0 ? (a + 1 - z) : (a - z)) * width;
        if (std::abs (oct) < std::abs (room)) { z += oct / width; break; }
        z = oct > 0 ? a + 1 : a;
        oct -= room;
        if (z <= 0.0 || z >= 5.0) break;
    }
    if (z < 0.02) z = 0.0;
    if (z == zoom) return;
    zoom = z;
    repaint();
    if (onZoom) onZoom();
}

void Waveform::mouseMagnify (const juce::MouseEvent&, float scale)
{
    if (scale > 0.f) zoomBy (1.4 * std::log2 ((double) scale));
}

void Waveform::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // up / down = zoom. Side to side does nothing (it must never move the track by accident)
    const auto now = juce::Time::getMillisecondCounter();
    if (now - wheelAt > 250) wheelAxis = 0;
    wheelAt = now;
    if (wheelAxis == 0) wheelAxis = std::abs (w.deltaX) > std::abs (w.deltaY) ? 1 : (std::abs (w.deltaY) > 1.0e-4f ? 2 : 0);
    if (wheelAxis != 2 || w.isInertial) return;   // (the glide after the fingers leave does not zoom on)
    juce::ignoreUnused (e);
    const double up = w.isReversed ? -w.deltaY : w.deltaY;   // fingers (or wheel) up = closer, with any scroll setting
    zoomBy (juce::jlimit (-0.6, 0.6, up * 5.0));
}

// KIT ON: a split scope. The kit's live sound is on the top half, the loop's on the bottom half. Each is cut along
// its centre line, so the two centres meet at the division (a red laser line). The sound scrolls right to left
// (now = right edge); each column is coloured by its low / mid / high energy (red = bass, green = mids,
// blue = highs). ZOOM sets the time span. When a part comes in (after silence), it fades in through a dither.
void Waveform::paintLive (juce::Graphics& g, juce::Rectangle<float> r)
{
    auto& dk = proc.getDeck (deck);
    static constexpr double spanBeats[] { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5 };
    const double bpm = juce::jmax (30.0, (double) proc.uiBpm.load());
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const float mid = r.getCentreY(), half = r.getHeight() * 0.47f;
    const int W = juce::jmax (1, (int) r.getWidth());
    // beat lines that scroll with the sound
    {
        const double rate = juce::jmax (8000.0, (double) dk.live.rate.load());
        const double spanSec = spanBeats[juce::jlimit (0, 5, liveZoom)] * 60.0 / bpm;
        const double chunks = juce::jlimit (8.0, (double) LiveScope::size - 2, spanSec * rate / LiveScope::chunk);
        const double chunksPerBeat = 60.0 / bpm * rate / LiveScope::chunk;
        const double frac = proc.uiBeat.load() - std::floor (proc.uiBeat.load());
        for (int k = 0; ; ++k)
        {
            const double back = (frac + k) * chunksPerBeat;
            if (back > chunks) break;
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.drawVerticalLine ((int) (r.getRight() - (float) (back / chunks) * r.getWidth()), r.getY(), r.getBottom());
        }
    }
    {
        // the kit's live sound, whole: peaks up, troughs down, centred on the laser line
        const int part = 0;
        const auto& lv = dk.liveKit;
        const double rate = juce::jmax (8000.0, (double) lv.rate.load());
        const double spanSec = spanBeats[juce::jlimit (0, 5, liveZoom)] * 60.0 / bpm;
        const int chunks = juce::jlimit (8, LiveScope::size - 2, (int) (spanSec * rate / LiveScope::chunk));
        const int w = lv.write.load();
        // did the kit just come in? (sound now, after at least 0.3 s of silence)
        {
            float recent = 0.f;
            for (int c = 1; c <= 6; ++c)
            {
                const size_t idx = (size_t) ((w - c + LiveScope::size) & (LiveScope::size - 1));
                recent = juce::jmax (recent, lv.mx[idx], -lv.mn[idx]);
            }
            if (recent < 1.0e-3f) { if (quietSince[part] < 0.0) quietSince[part] = nowMs; }
            else
            {
                if (quietSince[part] >= 0.0 && nowMs - quietSince[part] > 300.0) enterMs[part] = nowMs;
                quietSince[part] = -1.0;
            }
        }
        for (int px = 0; px < W; ++px)
        {
            const int c0 = (int) ((juce::int64) px * chunks / W), c1 = juce::jmax (c0 + 1, (int) ((juce::int64) (px + 1) * chunks / W));
            float mn = 0.f, mx = 0.f, l = 0.f, m = 0.f, h = 0.f;
            for (int c = c0; c < c1; ++c)
            {
                const size_t idx = (size_t) ((w - chunks + c + LiveScope::size * 2) & (LiveScope::size - 1));
                mn = juce::jmin (mn, lv.mn[idx]); mx = juce::jmax (mx, lv.mx[idx]);
                l = juce::jmax (l, lv.lo[idx]); m = juce::jmax (m, lv.md[idx]); h = juce::jmax (h, lv.hi[idx]);
            }
            if (juce::jmax (mx, -mn) < 1.0e-4f) continue;
            const float mxv = juce::jmax (1.0e-6f, l, m, h);
            const auto col = juce::Colour::fromFloatRGBA (0.15f + 0.85f * l / mxv, 0.15f + 0.85f * m / mxv, 0.2f + 0.8f * h / mxv, 1.f);
            const float age = (float) px / (float) W;   // older sound (left) fades a little
            g.setColour (col.withAlpha (0.45f + 0.55f * age));
            g.drawVerticalLine ((int) r.getX() + px, mid - juce::jmax (0.5f, juce::jmin (1.f, mx) * half), mid + juce::jmax (0.5f, juce::jmin (1.f, -mn) * half));
        }
        // dither: fades in when the kit comes in or its pattern starts again; covers the kit when it is ducked under the loop
        const int duckMode = (int) proc.apvts.getRawParameterValue (Params::d (deck, "lkDuck"))->load();
        ditherOver (g, r, (nowMs - enterMs[0]) / 700.0, duckMode == 2 ? juce::jlimit (0.f, 1.f, proc.uiLkDuck[deck].load()) : 0.f);
    }
    // (no divider line between the loop and kit waves: removed on request)
    g.setColour (deckCol[deck]);
    g.fillRect (r.getRight() - 2.f, r.getY(), 2.f, r.getHeight());
    g.setFont (bold (9.f));
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    const double sb = spanBeats[juce::jlimit (0, 5, liveZoom)];
    fitText (g, "KIT    LIVE  " + (sb >= 4.0 ? juce::String ((int) (sb / 4.0)) + (sb >= 8.0 ? " BARS" : " BAR") : juce::String (sb, 1) + " BEAT" + (sb == 1.0 ? "" : "S")),
                r.reduced (6.f, 3.f), juce::Justification::topLeft);
}

// an ordered (4 x 4 Bayer) dither of the background over r: t = 0..1 of a fade-in (clears from the right edge, where
// sound enters; outside 0..1 = no fade), duck = 0..1 (as dense as the duck is deep)
void Waveform::ditherOver (juce::Graphics& g, juce::Rectangle<float> r, double t, float duck)
{
    const bool fading = t >= 0.0 && t < 1.0;
    if (! fading && duck <= 0.02f) return;
    static constexpr int bayer[16] { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    const float cell = 3.f;
    g.setColour (ink);
    int cy = 0;
    for (float y = r.getY(); y < r.getBottom(); y += cell, ++cy)
    {
        int cx = 0;
        for (float x = r.getX(); x < r.getRight(); x += cell, ++cx)
        {
            const float fromRight = (r.getRight() - x) / r.getWidth();
            const float reveal = fading ? (float) t * 1.6f - fromRight * 0.6f : 1.f;
            const float cover = juce::jmax (1.f - reveal, duck * 0.8f);
            if ((float) bayer[(cy & 3) * 4 + (cx & 3)] / 16.f < cover) g.fillRect (x, y, cell, cell);
        }
    }
}

int Waveform::kitScreen() const
{
    // the loop (track) waveform is always on screen with the kit: 1 = split (waveform over the kit's scope), 2 = ghost (KIT tab
    // only: grey waveform behind the scope). An old session's 0 (kit scope only) is split now. LOOP / MORE tabs: always split
    if (! kitTab) return 1;
    return juce::jlimit (1, 2, (int) proc.apvts.state.getProperty ("kitScr" + juce::String (deck), 1));
}

void Waveform::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (ink);
    g.fillRoundedRectangle (r, 5.f);
    auto& d = proc.getDeck (deck);
    const bool kitNow = proc.apvts.getRawParameterValue (Params::d (deck, "kit"))->load() > 0.5f;
    if (kitNow && ! wasKit) enterMs[0] = juce::Time::getMillisecondCounterHiRes();   // the kit scope fades in
    if (kitNow && d.uiPlaying.load())
    {
        // a new cycle: the kit pattern goes back to step 1 (the loop's waveform stays in view when the loop starts over)
        const int st = proc.getKit (deck).uiStep.load();
        if (st == 0 && lastKitStep > 0) enterMs[0] = juce::Time::getMillisecondCounterHiRes();
        lastKitStep = st;
    }
    else lastKitStep = -1;
    wasKit = kitNow;
    if (kitNow)
    {
        const int mode = kitScreen();
        if (mode == 2)
        {
            if (r.getWidth() >= 2.f && r.getHeight() >= 2.f)
            {
                // GHOST: the track waveform in grey behind the kit's scope
                // made again 4 times a second (or on a resize), not on every frame: desaturate is per-pixel work
                const auto nowMs = juce::Time::getMillisecondCounter();
                if (! ghostImg.isValid() || ghostImg.getWidth() != (int) r.getWidth() || ghostImg.getHeight() != (int) r.getHeight()
                    || nowMs - ghostAt > 250)
                {
                    ghostImg = juce::Image (juce::Image::ARGB, (int) r.getWidth(), (int) r.getHeight(), true);
                    {
                        juce::Graphics ig (ghostImg);
                        paintTrack (ig, ghostImg.getBounds().toFloat());
                    }
                    ghostImg.desaturate();
                    ghostAt = nowMs;
                }
                const auto& img = ghostImg;
                g.setOpacity (0.38f);
                g.drawImageAt (img, (int) r.getX(), (int) r.getY());
                g.setOpacity (1.f);
            }
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (r.toNearestInt());
                paintLive (g, r);
            }
            g.setColour (juce::Colour (0xff3a3f4a));
            g.drawRoundedRectangle (r, 5.f, 1.f);
            return;
        }
        // SPLIT: the whole track on top (ZOOM zooms it, click to jump), the kit's live scope under it (close up)
        auto lr = r.withTrimmedTop (std::floor (r.getHeight() * trackShare()));
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (lr.toNearestInt());
            paintLive (g, lr);
        }
        g.setColour (juce::Colour (0xff3a3f4a));
        g.drawRoundedRectangle (r, 5.f, 1.f);
        g.drawHorizontalLine ((int) lr.getY(), r.getX(), r.getRight());
        auto tr = r.withBottom (lr.getY() - 1.f);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (tr.toNearestInt());
            paintTrack (g, tr);
            // a light dither while it is ducked under the kit (never so dense that it hides the waveform)
            const int duckMode = (int) proc.apvts.getRawParameterValue (Params::d (deck, "lkDuck"))->load();
            ditherOver (g, tr, -1.0, duckMode == 1 ? 0.35f * juce::jlimit (0.f, 1.f, proc.uiLkDuck[deck].load()) : 0.f);
        }
        return;
    }
    paintTrack (g, r);
}

void Waveform::paintTrack (juce::Graphics& g, juce::Rectangle<float> r)
{
    auto& d = proc.getDeck (deck);
    auto s = d.getSampleForGui();
    double v0 = 0, v1 = 1;
    if (s == nullptr || s->peaks.empty() || ! getView (v0, v1))
    {
        g.setColour (dim);
        g.setFont (bold (12.f));
        fitText (g, "DROP AUDIO HERE / LOAD / RECORD INTO THIS DECK", r, juce::Justification::centred);
        g.setColour (juce::Colour (0xff3a3f4a));
        g.drawRoundedRectangle (r, 5.f, 1.f);
        return;
    }
    juce::Graphics::ScopedSaveState clipState (g);
    g.reduceClipRegion (r.toNearestInt());
    const double len = (double) s->length();
    const double span = v1 - v0;
    auto xFor = [&] (double pos) { return r.getX() + (float) ((pos - v0) / span) * r.getWidth(); };
    const float base = r.getBottom() - 2.f, H = r.getHeight() - 5.f;
    const int bins = (int) s->peaks.size() / 2;
    const int W = juce::jmax (1, (int) r.getWidth());
    const bool rainbow = skin.skin == rainbro;
    const float t = (float) skin.time;
    // the deck's grid: every tracked beat of the track (beat map) or a straight grid; exactly what playback uses
    const auto grid = d.gridFor (*s);
    const double spb = grid.spbAt (0.5 * (v0 + v1));

    // ---- beat grid ----
    {
        const double pxPerBeat = r.getWidth() * spb / span;
        const int every = pxPerBeat >= 5.0 ? 1 : (pxPerBeat * 4.0 >= 5.0 ? 4 : (pxPerBeat * 16.0 >= 5.0 ? 16 : 64));
        const long long k0 = (long long) std::ceil (grid.beat (juce::jmax (0.0, v0)));
        const long long k1 = (long long) std::floor (grid.beat (juce::jmin (len, v1)));
        for (long long k = k0; k <= k1; ++k)
        {
            if (k % every != 0) continue;
            const bool bar = (k % 4) == 0;
            const float x = xFor (grid.pos ((double) k));
            g.setColour (bar ? juce::Colours::white.withAlpha (k % 16 == 0 ? 0.32f : 0.2f) : juce::Colours::white.withAlpha (0.07f));
            g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
            if (bar && pxPerBeat * 4.0 >= 34.0)
            {
                g.setFont (bold (8.5f));
                g.setColour (juce::Colours::white.withAlpha (0.35f));
                fitText (g, juce::String (k / 4 + 1), juce::Rectangle<float> (x + 2.f, r.getY() + 1.f, 30.f, 10.f), juce::Justification::left);
            }
        }
    }

    // ---- chop window / loop region ----
    const double cs = d.uiChopStart.load(), ce = d.uiChopEnd.load();
    if (cs > -1.0 && ce > cs)
    {
        auto cr = juce::Rectangle<float> (xFor (cs), r.getY(), juce::jmax (2.f, xFor (ce) - xFor (cs)), r.getHeight());
        g.setColour (deckCol[deck].withAlpha (0.13f));
        g.fillRect (cr);
        g.setColour (deckCol[deck].withAlpha (0.3f));
        for (float x = cr.getX() - cr.getHeight(); x < cr.getRight(); x += 7.f)   // manga hatch
            g.drawLine (juce::jmax (x, cr.getX()), juce::jmin (cr.getBottom(), cr.getBottom() - (cr.getX() - x)),
                        juce::jmin (x + cr.getHeight(), cr.getRight()), juce::jmax (cr.getY(), cr.getBottom() - (juce::jmin (x + cr.getHeight(), cr.getRight()) - x)), 1.f);
        g.setFont (bold (9.f));
        fitText (g, "CHOP", cr.reduced (3.f, 1.f), juce::Justification::topRight);
    }
    // glitch window: same idea, cross-hatched in cyan/magenta, labelled at the bottom
    const double gs = d.uiGlitchStart.load(), ge = d.uiGlitchEnd.load();
    if (gs > -1.0 && ge > gs)
    {
        auto gr = juce::Rectangle<float> (xFor (gs), r.getY(), juce::jmax (2.f, xFor (ge) - xFor (gs)), r.getHeight());
        const float mash = d.uiMash.load();
        g.setColour (juce::Colour (0xff00f0ff).withAlpha (0.08f + 0.2f * mash));
        g.fillRect (gr);
        g.setColour (juce::Colour (0xffff2e88).withAlpha (0.35f));
        g.drawRect (gr, 1.f);
        for (float x = gr.getX() + 3.f; x < gr.getRight(); x += 9.f)
            g.drawVerticalLine ((int) x, gr.getBottom() - 6.f, gr.getBottom());
        g.setFont (bold (9.f));
        fitText (g, mash > 0.01f ? "GLITCH  MASH" : "GLITCH", gr.reduced (3.f, 1.f), juce::Justification::bottomRight);
    }
    const double ls = d.uiLoopStart.load(), ll = d.uiLoopLen.load();
    if (ls >= 0.0 && ll > 0.0)
    {
        const auto lr = juce::Rectangle<float> (xFor (ls), r.getY(), juce::jmax (2.f, xFor (ls + ll) - xFor (ls)), r.getHeight());
        g.setColour (deckCol[deck].withAlpha (loopDrag ? 0.32f : 0.2f));
        g.fillRect (lr);
        if (proc.apvts.getRawParameterValue (Params::d (deck, "loop"))->load() > 0.5f)
        {
            // edges + a grip: drag the loop to slide it along the track (it moves in beats, its length stays)
            g.setColour (deckCol[deck].withAlpha (0.9f));
            g.fillRect (lr.withWidth (2.f));
            g.fillRect (lr.withX (lr.getRight() - 2.f).withWidth (2.f));
            if (lr.getWidth() > 26.f)
            {
                auto grip = juce::Rectangle<float> (lr.getCentreX() - 11.f, r.getY() + 2.f, 22.f, 9.f);
                g.fillRoundedRectangle (grip, 2.f);
                g.setColour (ink);
                for (int k = -1; k <= 1; ++k) g.drawVerticalLine ((int) (grip.getCentreX() + k * 4.f), grip.getY() + 2.f, grip.getBottom() - 2.f);
            }
        }
    }

    // ---- bars ----
    float stemGain[Params::numStems];
    for (int st = 0; st < Params::numStems; ++st)
        stemGain[st] = proc.apvts.getRawParameterValue (Params::d (deck, Params::stemMuteIDs[st]))->load() > 0.5f
                           ? 0.f : proc.apvts.getRawParameterValue (Params::d (deck, Params::stemVolIDs[st]))->load();
    const int order[] { 2, 1, 0, 3 };   // from the baseline up, in frequency order: bass, drums, vocals, music
    const double binsPerSample = bins / len;
    auto drawBars = [&] (juce::Graphics& gg)
    {
        for (int x = 0; x < W; ++x)
        {
            const double s0 = v0 + span * x / W, s1 = v0 + span * (x + 1) / W;
            if (s1 <= 0.0 || s0 >= len) continue;
            int b0 = juce::jlimit (0, bins - 1, (int) (juce::jmax (0.0, s0) * binsPerSample));
            int b1 = juce::jlimit (b0 + 1, bins, (int) (juce::jmin (len, s1) * binsPerSample));
            const int stride = juce::jmax (1, (b1 - b0) / 24);
            float amp = 0.f; int best = b0;
            float sp[Params::numStems] {};
            for (int b = b0; b < b1; b += stride)
            {
                const float a = juce::jmax (std::abs (s->peaks[(size_t) b * 2]), std::abs (s->peaks[(size_t) b * 2 + 1]));
                if (a > amp) { amp = a; best = b; }
                if (s->hasStems)
                    for (int st = 0; st < Params::numStems; ++st) sp[st] = juce::jmax (sp[st], s->stemPeaks[(size_t) b * Params::numStems + (size_t) st]);
            }
            const float px = r.getX() + (float) x;
            if (s->hasStems)
            {
                float y = base;
                for (int k = 0; k < Params::numStems; ++k)
                {
                    const int st = order[k];
                    const float hgt = sp[st] * H * 0.62f;
                    if (stemGain[st] <= 0.001f)   // muted: faint ghost so you can still see it
                    {
                        gg.setColour (stemCol[st].withAlpha (0.1f));
                        gg.drawVerticalLine ((int) px, juce::jmax (r.getY(), y - hgt), y);
                        continue;
                    }
                    const float h = juce::jmin (y - r.getY(), hgt * stemGain[st]);
                    auto c = rainbow ? juce::Colour::fromHSV (std::fmod (t * 0.12f + x / (float) W * 0.8f + k * 0.18f, 1.f), 0.85f, 1.f, 1.f) : stemCol[st];
                    gg.setColour (c.withAlpha (0.9f));
                    gg.drawVerticalLine ((int) px, y - h, y);
                    y -= h;
                }
                gg.setColour (juce::Colours::white.withAlpha (0.5f));
                gg.fillRect (px, y - 1.f, 1.f, 1.f);
            }
            else
            {
                juce::Colour c = s->binColours.empty() ? juce::Colours::white : s->binColours[(size_t) best];
                if (rainbow) c = juce::Colour::fromHSV (std::fmod (t * 0.12f + x / (float) W * 0.8f, 1.f), 0.85f, 1.f, 1.f);
                const float h = juce::jmin (1.f, amp) * H;
                gg.setColour (c.withAlpha (0.9f));
                gg.drawVerticalLine ((int) px, base - h, base);
                gg.setColour (c.brighter (0.6f));
                gg.fillRect (px, base - h, 1.f, 1.2f);
            }
        }
    };
    // the bars are about 5 fills per pixel column: keep them in an image and draw them again only when what they show changes
    // (the rainbow skin colours them by time, so it draws them live)
    if (rainbow) drawBars (g);
    else
    {
        juce::String key;
        key << juce::String::toHexString ((juce::pointer_sized_int) s.get()) << "|" << v0 << "|" << span << "|" << W << "|" << H << "|"
            << (int) s->hasStems << "|" << juce::roundToInt (s->stemProgress.load() * 200.f) << "|" << (int) s->binColours.size() << "|" << (int) ck::daylight;
        for (float sg : stemGain) key << "|" << juce::roundToInt (sg * 1000.f);
        const float sc = juce::jlimit (1.f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());   // the screen's real pixel size
        key << "|" << juce::roundToInt (sc * 1000.f);
        if (key != barsKey || ! barsImg.isValid())
        {
            barsKey = key;
            const int iw = juce::jmax (1, (int) std::ceil (r.getWidth() * sc)), ih = juce::jmax (1, (int) std::ceil (r.getHeight() * sc));
            if (barsImg.getWidth() == iw && barsImg.getHeight() == ih) barsImg.clear (barsImg.getBounds());
            else barsImg = juce::Image (juce::Image::ARGB, iw, ih, true);
            juce::Graphics ig (barsImg);
            ig.addTransform (juce::AffineTransform::translation (-r.getX(), -r.getY()).scaled (sc));
            drawBars (ig);
        }
        drawPixelAligned (g, *this, barsImg, sc, r.getTopLeft());   // made at screen pixel size: a straight copy
    }
    g.setColour (juce::Colours::white.withAlpha (0.2f));
    g.drawHorizontalLine ((int) base, r.getX(), r.getRight());

    // played-portion dim
    const float phX = xFor (d.uiPos.load());
    g.setColour (juce::Colours::black.withAlpha (0.3f));
    g.fillRect (juce::Rectangle<float> (r.getX(), r.getY(), juce::jmax (0.f, phX - r.getX()), r.getHeight()));

    // slices (Slice Pads on): numbered ticks along the bottom, the one being hit lit up
    if (d.slicePadsOn())
    {
        std::vector<double> sl;
        d.getSlicesForGui (sl);
        const int hit = d.uiHitSlice.load();
        const bool sounding = d.uiHitPos.load() >= 0.0;
        for (int k = 0; k < (int) sl.size(); ++k)
        {
            if (sl[(size_t) k] < 0.0) continue;
            const float x = xFor (sl[(size_t) k]);
            if (x < r.getX() - 1.f || x > r.getRight()) continue;
            const bool lit = sounding && hit >= 0 && hit % (int) sl.size() == k;
            g.setColour ((lit ? juce::Colours::white : deckCol[deck].withAlpha (0.55f)));
            g.drawVerticalLine ((int) x, r.getY() + r.getHeight() * 0.55f, r.getBottom());
            auto tag = juce::Rectangle<float> (x, r.getBottom() - 11.f, 13.f, 11.f);
            g.setColour (lit ? juce::Colours::white : ink.withAlpha (0.8f));
            g.fillRect (tag);
            g.setColour (lit ? ink : deckCol[deck]);
            g.setFont (bold (9.f));
            fitText (g, juce::String (k + 1), tag, juce::Justification::centred);
        }
    }

    // cues
    for (int cIdx = 0; cIdx < Params::numCues; ++cIdx)
    {
        const double cp = d.cues[cIdx].load();
        if (cp < 0) continue;
        const float x = xFor (cp);
        g.setColour (deckCol[deck]);
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        auto tag = juce::Rectangle<float> (x, r.getY(), 12.f, 12.f);
        g.fillRect (tag);
        g.setColour (ink);
        g.setFont (bold (10.f));
        fitText (g, juce::String (cIdx + 1), tag, juce::Justification::centred);
    }

    // START marker: a green flag (Alt-click the wave to move it)
    {
        const double sp = d.startPoint.load() >= 0.0 ? d.startPoint.load() : juce::jmax (0.0, (double) d.gridAnchor.load());
        if (sp >= v0 && sp <= v1)
        {
            const float x = xFor (sp);
            g.setColour (juce::Colour (0xff4affa0));
            g.fillRect (x - 1.f, r.getY(), 2.f, r.getHeight());
            juce::Path flag;
            flag.addTriangle (x + 1.f, r.getBottom() - 16.f, x + 13.f, r.getBottom() - 11.f, x + 1.f, r.getBottom() - 6.f);
            g.fillPath (flag);
            g.setFont (bold (9.f));
            fitText (g, "START", juce::Rectangle<float> (x + 14.f, r.getBottom() - 17.f, 40.f, 12.f), juce::Justification::centredLeft);
        }
    }

    // playhead
    g.setColour (ink);
    g.fillRect (phX - 2.f, r.getY(), 4.f, r.getHeight());
    g.setColour (juce::Colours::white);
    g.fillRect (phX - 1.f, r.getY(), 2.f, r.getHeight());
    // a finger-drum hit reading somewhere else: its own playhead in the deck colour
    if (const double hp = d.uiHitPos.load(); hp >= 0.0)
    {
        const float hx = xFor (hp);
        g.setColour (ink);
        g.fillRect (hx - 2.f, r.getY(), 4.f, r.getHeight());
        g.setColour (deckCol[deck].brighter (0.4f));
        g.fillRect (hx - 1.f, r.getY(), 2.f, r.getHeight());
    }
    if (! s->hasStems)
    {
        g.setColour (dim.withAlpha (0.55f));
        g.setFont (bold (9.f));
        fitText (g, "FREQ COLOUR", r.reduced (5.f, 2.f), juce::Justification::topRight);
    }
    g.setColour (juce::Colour (0xff3a3f4a));
    g.drawRoundedRectangle (r, 5.f, 1.f);
}

void Waveform::seekTo (float x, bool exact)
{
    double v0 = 0, v1 = 1;
    auto s = proc.getDeck (deck).getSampleForGui();
    if (proc.learnMode.load() || getWidth() <= 0 || s == nullptr || ! getView (v0, v1)) return;
    const double pos = v0 + (v1 - v0) * x / getWidth();
    proc.sendCommand (MeltdeckProcessor::CmdType::Seek, deck, exact ? 1 : 0, juce::jlimit (0.0, 1.0, pos / s->length()));
}
int Waveform::sliceLineAt (float x, float y) const
{
    auto& d = proc.getDeck (deck);
    double v0 = 0, v1 = 1;
    const float th = getHeight() * (kitOn() && kitScreen() == 1 ? trackShare() : 1.f);   // split: the lines are in the upper part
    if (! d.slicePadsOn() || y < th * 0.45f || y > th || ! getView (v0, v1) || getWidth() <= 0) return -1;
    std::vector<double> sl;
    d.getSlicesForGui (sl);
    int best = -1; float bd = 6.f;
    for (int k = 0; k < (int) sl.size(); ++k)
    {
        if (sl[(size_t) k] < 0.0) continue;
        const float sx = (float) ((sl[(size_t) k] - v0) / (v1 - v0) * getWidth());
        if (std::abs (sx - x) < bd || (x >= sx && x <= sx + 13.f && y > getHeight() - 12.f)) { bd = std::abs (sx - x); best = k; }
    }
    return best;
}

void Waveform::mouseMove (const juce::MouseEvent& e)
{
    const int k = proc.learnMode.load() ? -1 : sliceLineAt ((float) e.x, (float) e.y);
    setMouseCursor (k >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    setTooltip (k >= 0 ? "Slice " + juce::String (k + 1) + ": drag to move it (snaps to 1/16; Alt = exact). Shift-drag moves all slices. Right-click: slice menu."
                       : juce::String());
}

void Waveform::mouseDown (const juce::MouseEvent& e)
{
    sliceDrag = -1;
    ignoreClick = false;
    if (! proc.learnMode.load())
        if (const int k = sliceLineAt ((float) e.x, (float) e.y); k >= 0)
        {
            auto& d = proc.getDeck (deck);
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addSectionHeader ("SLICE " + juce::String (k + 1));
                m.addItem (1, "Move all slices to the playhead (SLICE HERE)");
                m.addItem (2, "Reset slices (back to Slice By)", d.sliceManual.load() > 0);
                juce::Component::SafePointer<Waveform> safe (this);
                m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe] (int res)
                {
                    if (safe == nullptr) return;
                    auto& dd = safe->proc.getDeck (safe->deck);
                    if (res == 1) dd.sliceHere (dd.uiPos.load());
                    if (res == 2) dd.resetSlices();
                    safe->repaint();
                });
                ignoreClick = true;
                return;
            }
            sliceDrag = k;
            sliceDragAll = e.mods.isShiftDown();
            double v0 = 0, v1 = 1;
            getView (v0, v1);
            sliceLast = v0 + (v1 - v0) * e.x / juce::jmax (1, getWidth());
            d.freezeSlices();
            return;
        }
    if (e.mods.isPopupMenu() && kitOn() && kitTab)
    {
        // right-click (KIT tab): what the screen shows
        const int cur = kitScreen();
        juce::PopupMenu m;
        m.addSectionHeader ("KIT SCREEN");
        m.addItem (2, "Split: track waveform over the kit scope", true, cur == 1);
        m.addItem (3, "Ghost: grey track waveform behind the kit scope", true, cur == 2);
        juce::Component::SafePointer<Waveform> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe] (int res)
        {
            if (safe == nullptr || res <= 0) return;
            safe->proc.apvts.state.setProperty ("kitScr" + juce::String (safe->deck), res - 1, nullptr);
            safe->repaint();
        });
        ignoreClick = true;
        return;
    }
    if (e.mods.isPopupMenu()) { ignoreClick = true; RightClickGuard::toParent (*this, e); return; }   // right-click never seeks
    // KIT ON: the scope is not for seeking (split: the lower part)
    const int mode = kitOn() ? kitScreen() : -1;
    ignoreClick = (mode == 1 && e.y > getHeight() * trackShare());
    if (ignoreClick) return;
    scrubFrom = proc.getDeck (deck).uiPos.load();
    // a press inside a running loop grabs the loop (drag slides it); a click without dragging still seeks
    loopDrag = false; loopMoved = 0.0;
    auto& d = proc.getDeck (deck);
    double v0 = 0, v1 = 1;
    const double ls = d.uiLoopStart.load(), ll = d.uiLoopLen.load();
    if (! proc.learnMode.load() && ll > 0.0 && proc.apvts.getRawParameterValue (Params::d (deck, "loop"))->load() > 0.5f && getView (v0, v1))
    {
        const double pos = v0 + (v1 - v0) * e.x / juce::jmax (1, getWidth());
        if (pos >= ls && pos <= ls + ll) { loopDrag = true; dragBeat0 = d.gridBeatAt (pos); repaint(); return; }
    }
    if (e.mods.isAltDown() && ! proc.learnMode.load() && getView (v0, v1))
    {
        // Alt-click: the START marker (PLAY / pause / the master transport start here); snapped to the nearest beat, Shift = exact
        double pos = v0 + (v1 - v0) * e.x / juce::jmax (1, getWidth());
        if (! e.mods.isShiftDown()) pos = d.gridPosAt (std::round (d.gridBeatAt (pos)));
        if (auto s = d.getSampleForGui()) d.startPoint.store (juce::jlimit (0.0, (double) s->length() - 1.0, pos));
        repaint();
        return;
    }
    seekTo ((float) e.x, e.mods.isShiftDown());   // Shift-click: exactly there (no jump-grid snap)
}
void Waveform::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoreClick) return;
    if (sliceDrag >= 0)
    {
        auto& d = proc.getDeck (deck);
        double v0 = 0, v1 = 1;
        if (! getView (v0, v1)) return;
        double pos = v0 + (v1 - v0) * e.x / juce::jmax (1, getWidth());
        if (! e.mods.isAltDown()) pos = d.gridPosAt (std::round (d.gridBeatAt (pos) * 4.0) / 4.0);   // 1/16 steps
        if (sliceDragAll)
        {
            const double cur = d.sliceAt[sliceDrag].load();
            d.shiftSlices (pos - cur);
        }
        else d.moveSlice (sliceDrag, pos);
        repaint();
        return;
    }
    if (loopDrag)
    {
        auto& d = proc.getDeck (deck);
        double v0 = 0, v1 = 1;
        if (! getView (v0, v1)) return;
        const double pos0 = v0 + (v1 - v0) * e.getMouseDownX() / juce::jmax (1, getWidth());
        const double posNow = pos0 + (v1 - v0) * e.getDistanceFromDragStartX() / juce::jmax (1, getWidth());
        // move in steps of one beat (or the loop length, for loops shorter than a beat)
        const double q = juce::jmin (1.0, (double) proc.apvts.getRawParameterValue (Params::d (deck, "loopLen"))->load());
        const double want = std::round ((d.gridBeatAt (posNow) - dragBeat0) / q) * q;
        if (std::abs (want - loopMoved) > 1.0e-6)
        {
            proc.sendCommand (MeltdeckProcessor::CmdType::MoveLoop, deck, 0, want - loopMoved);
            loopMoved = want;
        }
        return;
    }
    if (zoom <= 0.0) { seekTo ((float) e.x, true); return; }   // whole track: drag to scrub to the mouse
    // zoomed in: grab the track and drag it under the playhead (like moving a record), exact, no grid snap
    double v0 = 0, v1 = 1;
    auto s = proc.getDeck (deck).getSampleForGui();
    if (s == nullptr || ! getView (v0, v1) || getWidth() <= 0) return;
    const double pos = scrubFrom - (v1 - v0) * e.getDistanceFromDragStartX() / getWidth();
    proc.sendCommand (MeltdeckProcessor::CmdType::Seek, deck, 1, juce::jlimit (0.0, 1.0, pos / s->length()));
}
void Waveform::mouseUp (const juce::MouseEvent& e)
{
    if (ignoreClick) { ignoreClick = false; return; }
    if (sliceDrag >= 0) { sliceDrag = -1; repaint(); return; }
    if (loopDrag && ! e.mouseWasDraggedSinceMouseDown()) seekTo ((float) e.x, e.mods.isShiftDown());
    loopDrag = false;
    repaint();
}

//==============================================================================
BigBpm::BigBpm (MeltdeckProcessor& p, int d, juce::Colour c) : proc (p), deck (d), accent (c)
{
    rclick::flag (*this);
    getProperties().set ("lt", proc.targetForParam (deck < 0 ? "bpm" : Params::d (deck, "sbpm")));
    setTooltip (deck < 0 ? "Master tempo: drag, or click to type. Right-click: x2 / half."
                         : "SYNC on: shows (and drags) the master tempo; the track's own BPM is underneath. SYNC off: the track's BPM (sets its grid). Click to type, right-click for x2 / half.");
}

bool BigBpm::showsMaster() const
{
    return deck < 0 || proc.apvts.getRawParameterValue (Params::d (deck, "sync"))->load() > 0.5f;
}

// while a deck is synced its display IS the master tempo (dragging it changes the master);
// with SYNC off it shows and edits the track's own BPM
juce::RangedAudioParameter* BigBpm::param() const
{
    return proc.apvts.getParameter (showsMaster() ? juce::String ("bpm") : Params::d (deck, "sbpm"));
}

juce::Rectangle<float> BigBpm::lampArea() const
{
    return deck < 0 ? juce::Rectangle<float>() : getLocalBounds().toFloat().removeFromTop (16.f).removeFromRight (40.f).reduced (2.f, 2.f);
}

void BigBpm::setBpm (double v)
{
    auto* p = param();
    if (proc.magnet.load())   // magnet: cling to whole BPMs
    {
        const double rv = std::round (v);
        if (std::abs (v - rv) < 0.12) v = rv;
    }
    p->setValueNotifyingHost (p->convertTo0to1 ((float) v));
    // setting the master tempo by hand takes over from the host's tempo, so the change is actually heard
    if (showsMaster())
        if (auto* hs = proc.apvts.getParameter ("hostSync"); hs != nullptr && hs->getValue() > 0.5f)
            hs->setValueNotifyingHost (0.f);
}

void BigBpm::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
    g.setColour (ck::daylight ? ck::shadowCol() : ink);
    g.fillRoundedRectangle (r.translated (2.f * ck::sx(), 2.f), 5.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0b1210), r.getX(), r.getY(), juce::Colour (0xff050807), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.f);
    // LCD scanlines
    g.setColour (juce::Colours::white.withAlpha (0.025f));
    for (float y = r.getY() + 1; y < r.getBottom(); y += 2.f) g.drawHorizontalLine ((int) y, r.getX() + 2, r.getRight() - 2);

    const float master = (float) proc.uiBpm.load();
    const float v = param()->convertFrom0to1 (param()->getValue());
    if (deck >= 0 && getHeight() < 50)
    {
        // on a small card: the tempo, and the SYNC lamp beside it
        const bool syn = proc.apvts.getRawParameterValue (Params::d (deck, "sync"))->load() > 0.5f, has = proc.getDeck (deck).getSampleForGui() != nullptr;
        auto lamp = lampArea();
        g.setColour (syn ? stemCol[0] : panel2); g.fillRoundedRectangle (lamp, 3.f);
        g.setFont (bold (8.5f)); g.setColour (syn ? ink : dim);
        fitText (g, "SYNC", lamp, juce::Justification::centred);
        g.setFont (bold (juce::jmin (17.f, r.getHeight() - 14.f))); g.setColour (! has ? dim : syn ? stemCol[0] : juce::Colour (0xffffb22e));
        fitText (g, juce::String (showsMaster() ? master : v, 1), r.withTop (lamp.getBottom()).reduced (4.f, 0.f), juce::Justification::centred);
        g.setColour (accent.withAlpha (0.6f)); g.drawRoundedRectangle (r, 5.f, 1.4f);
        drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
        return;
    }
    juce::Colour numCol = learn;
    juce::String sub;
    bool synced = false;
    if (deck >= 0)
    {
        synced = proc.apvts.getRawParameterValue (Params::d (deck, "sync"))->load() > 0.5f;
        const float own = proc.apvts.getRawParameterValue (Params::d (deck, "sbpm"))->load();
        const float plays = synced ? master : own * proc.apvts.getRawParameterValue (Params::d (deck, "rate"))->load();
        const bool match = std::abs (plays - master) < 0.05f;
        numCol = match ? stemCol[0] : juce::Colour (0xffffb22e);
        sub = synced ? "TRACK " + juce::String (own, 1) + (proc.getDeck (deck).beatMapActive() ? " MAP" : "")
                     : juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6 ")) + juce::String (plays, 1) + (match ? "  ON GRID" : "  OFF GRID");
        if (proc.getDeck (deck).getSampleForGui() == nullptr) { numCol = dim; sub = "NO SAMPLE"; }
    }
    else sub = proc.apvts.getRawParameterValue ("hostSync")->load() > 0.5f ? "MASTER / HOST" : "MASTER";

    g.setFont (bold (9.f));
    g.setColour (dim);
    fitText (g, deck < 0 ? "BPM" : (synced ? "MASTER" : "TRACK BPM"), r.reduced (5.f, 2.f).removeFromTop (12.f), juce::Justification::left);
    const float shown = showsMaster() ? master : v;
    g.setColour (numCol.withAlpha (0.25f));
    g.setFont (bold (juce::jmin (30.f, r.getHeight() * 0.52f)));
    auto numArea = r.reduced (4.f, 0.f).withTrimmedTop (r.getHeight() * 0.18f).withTrimmedBottom (r.getHeight() * 0.24f);
    // under the number, in dark grey: the track's own (native) BPM; empty deck or master: ghost segments
    const bool native = deck >= 0 && proc.getDeck (deck).getSampleForGui() != nullptr;
    if (native) g.setColour (juce::Colour (0xff59605e).withAlpha (0.55f));
    fitText (g, native ? juce::String (proc.apvts.getRawParameterValue (Params::d (deck, "sbpm"))->load(), 1) : juce::String ("888.8"),
                numArea.translated (2.f * ck::sx(), 3.f), juce::Justification::centred);
    g.setColour (numCol);
    fitText (g, juce::String (shown, 1), numArea, juce::Justification::centred);
    g.setFont (bold (8.5f));
    g.setColour (deck >= 0 && sub.contains ("ON GRID") ? stemCol[0].withAlpha (0.85f) : dim);
    if (deck >= 0 && synced) g.setColour (dim.brighter (0.3f));
    fitText (g, sub, r.reduced (4.f, 2.f).removeFromBottom (11.f), juce::Justification::centred);

    if (deck >= 0)
    {
        auto lamp = lampArea();
        g.setColour (synced ? stemCol[0] : panel2);
        g.fillRoundedRectangle (lamp, 3.f);
        g.setColour (ink);
        g.drawRoundedRectangle (lamp, 3.f, 1.2f);
        g.setFont (bold (8.5f));
        g.setColour (synced ? ink : dim);
        fitText (g, "SYNC", lamp, juce::Justification::centred);
    }
    g.setColour (accent.withAlpha (0.6f));
    g.drawRoundedRectangle (r, 5.f, 1.4f);
    drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
}

void BigBpm::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    if (proc.learnMode.load()) return;
    if (deck >= 0 && lampArea().contains (e.position) && ! e.mods.isPopupMenu())
    {
        auto* s = proc.apvts.getParameter (Params::d (deck, "sync"));
        s->setValueNotifyingHost (s->getValue() > 0.5f ? 0.f : 1.f);
        repaint();
        return;
    }
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, "x2 (double time)");
        m.addItem (2, "/2 (half time)");
        juce::Component::SafePointer<BigBpm> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int res)
        {
            if (safe == nullptr || res == 0) return;
            auto* p = safe->param();
            const double v = p->convertFrom0to1 (p->getValue());
            safe->setBpm (res == 1 ? v * 2.0 : v * 0.5);
        });
        return;
    }
    dragStartValue = param()->convertFrom0to1 (param()->getValue());
    param()->beginChangeGesture();
    gesture = true;
}

void BigBpm::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    if (std::abs (e.getDistanceFromDragStartY()) > 2) dragged = true;
    if (! dragged) return;
    const double per = e.mods.isShiftDown() ? 0.01 : 0.1;   // 0.1 BPM per pixel, shift = fine
    setBpm (dragStartValue - e.getDistanceFromDragStartY() * per);
}

void BigBpm::mouseUp (const juce::MouseEvent&)
{
    if (gesture) { param()->endChangeGesture(); gesture = false; }
    else return;
    if (! dragged) startTyping();
}

void BigBpm::startTyping()
{
    typer = std::make_unique<juce::TextEditor>();
    typer->setFont (bold (16.f));
    typer->setJustification (juce::Justification::centred);
    typer->setText (juce::String (param()->convertFrom0to1 (param()->getValue()), 2), false);
    typer->setSelectAllWhenFocused (true);
    typer->setBounds (getLocalBounds().reduced (3, getHeight() / 4));
    addAndMakeVisible (*typer);
    juce::Component::SafePointer<BigBpm> safe (this);
    auto finish = [safe] (bool commit)
    {
        if (safe == nullptr || safe->typer == nullptr || ! safe->typer->isVisible()) return;
        const double v = safe->typer->getText().retainCharacters ("0123456789.").getDoubleValue();
        if (commit && v > 0.0) { auto* p = safe->param(); p->setValueNotifyingHost (p->convertTo0to1 ((float) v)); }
        safe->typer->setVisible (false);
        juce::MessageManager::callAsync ([safe] { if (safe) { safe->clickAway.reset(); safe->typer.reset(); } });
    };
    typer->onReturnKey = [finish] { finish (true); };
    typer->onEscapeKey = [finish] { finish (false); };
    typer->onFocusLost = [finish] { finish (true); };
    clickAway = std::make_unique<ClickAwayCloser> (*typer, [finish] { finish (true); });
    typer->grabKeyboardFocus();
}

//==============================================================================
void InputMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    const float lvl = proc.uiInLevel.load();
    const float db = juce::Decibels::gainToDecibels (lvl, -90.f);
    const int src = (int) proc.apvts.getRawParameterValue ("recSource")->load();
    g.setColour (ink);
    g.fillRoundedRectangle (r, 3.f);
    auto bar = r.reduced (2.f).removeFromTop (r.getHeight() * 0.42f);
    const float frac = juce::jlimit (0.f, 1.f, (db + 60.f) / 60.f);
    g.setGradientFill (juce::ColourGradient (stemCol[0], bar.getX(), 0, rec, bar.getRight(), 0, false));
    g.fillRect (bar.withWidth (bar.getWidth() * frac));
    g.setColour (juce::Colours::white.withAlpha (0.15f));
    g.drawRect (bar, 1.f);
    g.setFont (bold (9.f));
    const bool silent = db < -70.f;
    g.setColour (silent ? rec : dim);
    const juce::String srcName = src == 0 ? "INPUT" : (src == 1 ? "EXT IN" : "MASTER");
    fitText (g, srcName + (silent ? "  NO SIGNAL" : "  " + juce::String (juce::roundToInt (db)) + " dB"), r.reduced (3.f, 0.f).removeFromBottom (r.getHeight() * 0.55f),
                juce::Justification::centredLeft);
}

//==============================================================================
CuePad::CuePad (MeltdeckProcessor& p, int d, int c) : proc (p), deck (d), cue (c)
{
    rclick::flag (*this);
    getProperties().set ("lt", proc.targetForCue (d, c));
}

// letter of the laptop key that plays this pad (KEYS on), else empty
static juce::String padKeyLabel (MeltdeckProcessor& proc, int deck, int pad)
{
    if (! (bool) proc.apvts.state.getProperty ("keys", false)) return {};
    for (int side = 0; side < 2; ++side)
        if ((int) proc.apvts.getRawParameterValue (side == 0 ? "keysLeft" : "keysRight")->load() == deck)
            return juce::String::charToString ((juce::juce_wchar) (side == 0 ? Params::keyLeft : Params::keyRight)[pad]).toUpperCase();
    return {};
}

void CuePad::paintOverChildren (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
    auto& d = proc.getDeck (deck);
    if (d.slicePadsOn())
    {
        // slice pads: a small "S" badge, and the pad flashes while its slice sounds
        const bool sounding = d.uiHitPos.load() >= 0.0 && d.uiHitSlice.load() == cue;
        if (sounding)
        {
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.fillRoundedRectangle (r, 4.f);
        }
        g.setColour (ink.withAlpha (0.75f));
        g.fillRoundedRectangle (r.getX() + 2.f, r.getY() + 2.f, 11.f, 10.f, 2.f);
        g.setColour (deckCol[deck].brighter (0.5f));
        g.setFont (bold (8.f));
        fitText (g, "S", juce::Rectangle<float> (r.getX() + 2.f, r.getY() + 2.f, 11.f, 10.f), juce::Justification::centred);
    }
    const auto key = padKeyLabel (proc, deck, cue);
    if (key.isNotEmpty())
    {
        auto kb = juce::Rectangle<float> (r.getRight() - 13.f, r.getY() + 2.f, 11.f, 10.f);
        g.setColour (ink.withAlpha (0.75f));
        g.fillRoundedRectangle (kb, 2.f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (bold (8.f));
        fitText (g, key, kb, juce::Justification::centred);
    }
}

void CuePad::tick()
{
    // repaint only when the pad's look changes (24+ pads repainting every frame was most of the paint calls);
    // the gonzo / forest skins animate their pads, and a slow refresh catches learn-map changes
    int skinId = -1;
    if (auto* lf = dynamic_cast<LookAndFeel*> (&getLookAndFeel()); lf != nullptr && lf->skinPtr != nullptr) skinId = lf->skinPtr->skin;
    const bool set = proc.getDeck (deck).slicePadsOn() ? true : proc.getDeck (deck).cues[cue].load() >= 0.0;
    const int sig = (set ? 1 : 0) | (down ? 2 : 0) | (proc.learnMode.load() ? 4 : 0) | (isMouseOver() ? 8 : 0) | ((skinId + 1) << 4) | (ck::daylight ? 1024 : 0);
    const auto now = juce::Time::getMillisecondCounter();
    if (skinId == gonzo || skinId == forest || sig != lastSig || now - lastPaintMs > 500)
    {
        lastSig = sig; lastPaintMs = now;
        repaint();
    }
}

void CuePad::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
    const bool set = proc.getDeck (deck).slicePadsOn() ? true : proc.getDeck (deck).cues[cue].load() >= 0.0;
    if (auto* lf = dynamic_cast<LookAndFeel*> (&getLookAndFeel()); lf != nullptr && lf->skinPtr != nullptr)
    {
        const auto& sk = *lf->skinPtr;
        if (sk.skin == gonzo)
        {
            const float e = sk.deck[deck].energy();
            drawMushroomPad (g, r, set, down, deckCol[deck], cue + 1, std::sin ((float) sk.time * 7.f + cue) * 1.5f * juce::jmin (1.f, e));
            drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
            return;
        }
        if (sk.skin == cockpit)
        {
            const auto c = set ? (down ? deckCol[deck].brighter (0.5f) : deckCol[deck]) : ck::key;
            drawCockpitKey (g, r, c, set, isMouseOver(), down);
            g.setColour (set ? ink : ck::stencil);
            g.setFont (ck::mono (13.f));
            fitText (g, juce::String (cue + 1), r.translated (down ? 1.f : 0.f, down ? 1.f : 0.f), juce::Justification::centred);
            drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
            return;
        }
        if (sk.skin == forest)
        {
            drawOpalPad (g, r, set, down, deckCol[deck], cue + 1, (float) sk.time, deck * 8 + cue);
            drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
            return;
        }
    }
    g.setColour (ck::daylight ? ck::shadowCol() : ink);
    g.fillRoundedRectangle (r.translated ((down ? 1.f : 2.5f) * ck::sx(), down ? 1.f : 2.5f), 4.f);
    if (down) r.translate (1.5f * ck::sx(), 1.5f);
    auto c = set ? deckCol[deck] : panel2;
    if (down) c = c.brighter (0.5f);
    g.setGradientFill (juce::ColourGradient (c.brighter (0.2f), r.getX(), r.getY(), c.darker (0.3f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 4.f);
    g.setColour (ink);
    g.drawRoundedRectangle (r, 4.f, 1.8f);
    g.setColour (set ? ink : dim);
    g.setFont (bold (13.f));
    fitText (g, juce::String (cue + 1), r, juce::Justification::centred);
    drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
}

void CuePad::mouseDown (const juce::MouseEvent& e)
{
    if (proc.learnMode.load()) return; // editor handles learn selection
    if (e.mods.isPopupMenu())
    {
        // right-click: the cue's menu (it does not play or clear the cue by itself)
        juce::PopupMenu m;
        m.addSectionHeader ("HOT CUE " + juce::String (cue + 1));
        m.addItem (1, "Clear this cue (or Shift-click)");
        juce::Component::SafePointer<CuePad> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int res)
        {
            if (safe != nullptr && res == 1) safe->proc.sendCommand (MeltdeckProcessor::CmdType::CueClear, safe->deck, safe->cue);
        });
        return;
    }
    if (e.mods.isShiftDown()) { proc.sendCommand (MeltdeckProcessor::CmdType::CueClear, deck, cue); return; }
    down = true;
    proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, deck, cue);
    repaint();
}

void CuePad::mouseUp (const juce::MouseEvent&)
{
    if (! down) return;
    down = false;
    proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, deck, cue);
    repaint();
}

//==============================================================================
//==============================================================================
void DragOut::paint (juce::Graphics& g)
{
    const bool ok = ready == nullptr || ready();
    auto b = getLocalBounds().toFloat().reduced (1.f);
    const bool hot = isMouseOver() || juce::Time::getMillisecondCounter() < flashUntil;
    auto c = ok ? col : ck::stencil.withAlpha (0.35f);
    g.setColour (ck::inkC);
    g.fillRoundedRectangle (b, 3.f);
    if (ok && hot) ck::glowRect (g, b.reduced (1.f), c, 0.6f);
    g.setColour (c.withAlpha (hot ? 1.f : 0.75f));
    g.drawRoundedRectangle (b.reduced (0.5f), 3.f, 1.f);
    // "save as a file": an arrow down into a tray (not a play arrow)
    auto ic = (label.isEmpty() ? b : b.removeFromLeft (b.getHeight())).reduced (b.getHeight() * 0.22f);
    juce::Path a;
    const float cx = ic.getCentreX(), aw = ic.getWidth() * 0.3f;
    a.startNewSubPath (cx, ic.getY());
    a.lineTo (cx, ic.getBottom() - ic.getHeight() * 0.3f);
    a.startNewSubPath (cx - aw, ic.getBottom() - ic.getHeight() * 0.3f - aw);
    a.lineTo (cx, ic.getBottom() - ic.getHeight() * 0.3f);
    a.lineTo (cx + aw, ic.getBottom() - ic.getHeight() * 0.3f - aw);
    a.startNewSubPath (ic.getX(), ic.getBottom() - ic.getHeight() * 0.22f);   // the tray
    a.lineTo (ic.getX(), ic.getBottom());
    a.lineTo (ic.getRight(), ic.getBottom());
    a.lineTo (ic.getRight(), ic.getBottom() - ic.getHeight() * 0.22f);
    g.strokePath (a, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (label.isNotEmpty())
    {
        g.setFont (ck::mono (9.5f));
        fitText (g, label, b.withTrimmedRight (3.f), juce::Justification::centredLeft, false);
    }
}

void DragOut::mouseDrag (const juce::MouseEvent& e)
{
    if (started || e.getDistanceFromDragStart() < 5 || (makeFile == nullptr && makeFiles == nullptr)) return;
    if (ready != nullptr && ! ready()) return;
    started = true;
    juce::StringArray files;
    if (makeFiles != nullptr) files = makeFiles();
    else if (auto f = makeFile(); f.existsAsFile()) files.add (f.getFullPathName());
    if (files.isEmpty()) return;
    flashUntil = juce::Time::getMillisecondCounter() + 600;
    repaint();
    juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
}

//==============================================================================
void RouteJack::paint (juce::Graphics& g)
{
    const float d = socketD();
    const auto c = socketCentre();
    const bool hot = isMouseOver() || wiring;
    g.setColour (ck::inkC); g.fillEllipse (c.x - d * 0.5f - 1.f, c.y - d * 0.5f, d + 2.f, d + 2.f);
    g.setColour (ck::slateHi); g.fillEllipse (c.x - d * 0.5f, c.y - d * 0.5f - 1.f, d, d);
    g.setColour (ck::slateLo); g.fillEllipse (c.x - d * 0.36f, c.y - d * 0.36f, d * 0.72f, d * 0.72f);
    g.setColour (ck::screen); g.fillEllipse (c.x - d * 0.22f, c.y - d * 0.22f, d * 0.44f, d * 0.44f);
    if (plugged || hot) ck::glowDot (g, c, d * 0.2f, col, plugged ? 1.f : 0.6f);
    if (getWidth() > (int) d + 8)
    {
        g.setColour (plugged ? col : (hot ? ck::paper : ck::stencil));
        g.setFont (ck::mono (9.5f));
        fitText (g, label, juce::Rectangle<float> (d + 5.f, 0.f, getWidth() - d - 5.f, (float) getHeight()), juce::Justification::centredLeft, false);
    }
}

//==============================================================================
namespace
{
// the rank colours (the user's own, see UiProfile.h): kitRowCol[rank]
struct RowColours { juce::Colour operator[] (int r) const { return ui::prefs().rowCol[juce::jlimit (0, bd::numRows - 1, r)]; } } kitRowCol;
const char* kitKnobNames[] { "VOLUME", "ROW PITCH", "ATTACK", "SUSTAIN", "LOW", "MID", "HIGH" };
const char* kitFxNames[] { "REVERB", "SIZE", "DELAY", "TIME", "DRIVE", "CRUSH", "FILTER", "CHOP", "GLITCH" };
juce::String signedNum (int v) { return (v > 0 ? "+" : "") + juce::String (v); }
// a rank knob that shows percent: "80", "80%" and "0.8" all mean 80%
void percentKnob (Knob& k, bool plus)
{
    k.textFromValueFunction = [plus] (double v) { const int p = juce::roundToInt (v * 100.0); return (plus ? signedNum (p) : juce::String (p)) + "%"; };
    const double top = k.getMaximum();
    k.valueFromTextFunction = [top] (const juce::String& s)
    {
        const double v = s.retainCharacters ("0123456789.-").getDoubleValue();
        return std::abs (v) > top || s.containsChar ('%') ? v / 100.0 : v;
    };
}
void unitKnob (Knob& k, const juce::String& unit, int places)
{
    k.textFromValueFunction = [unit, places] (double v) { const auto t = places == 0 ? juce::String (juce::roundToInt (v)) : juce::String (std::abs (v) < 0.05 ? 0.0 : v, places); return (v >= 0.05 ? "+" : "") + t + " " + unit; };
    k.valueFromTextFunction = [] (const juce::String& s) { return s.retainCharacters ("0123456789.-").getDoubleValue(); };
}
constexpr int numFxKnobs = 9;
constexpr float knobBankW = 9 * 23.f;   // the row knob bank: 9 FX knobs, or 7 TONE knobs spread over the same width
juce::String midiNoteText (int key)
{
    if (key < 0) return "--";
    return juce::MidiMessage::getMidiNoteName (key % 128, true, true, 3) + " ch" + juce::String (key / 128 + 1);
}
}

KitPage::Clip KitPage::clip;

KitOutPanel::KitOutPanel (MeltdeckProcessor& p, int d, juce::Colour c) : proc (p), deck (d), col (c)
{
    for (int k = 0; k < 3; ++k)
    {
        addAndMakeVisible (patB[k]);
        patB[k].setClickingTogglesState (true);
        patB[k].setRadioGroupId (7100 + d);
        patB[k].onClick = [this] { apply(); };
    }
    patB[0].setTooltip ("Only the pattern on screen (a clean loop)");
    patB[1].setTooltip ("Every pattern with notes, one after another in one file, as if queued A -> D. Cue markers mark where each pattern starts");
    patB[2].setTooltip ("Every pattern with notes, each as its own file, all in one drag. Each file is stamped with its place on the A -> D timeline");
    for (auto* b : { &wetB, &dryB })
    {
        addAndMakeVisible (b);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (7200 + d);
        b->onClick = [this] { apply(); };
    }
    for (int k = 0; k < 3; ++k)
    {
        addAndMakeVisible (wholeB[k]);
        wholeB[k].setClickingTogglesState (true);
        wholeB[k].setRadioGroupId (7300 + d);
        wholeB[k].onClick = [this] { apply(); };
    }
    wholeB[0].setTooltip ("The kit loop (or the patterns, as set above)");
    wholeB[1].setTooltip ("The whole track as it is in the file (not looped), with the kit looped over all of it, in one file. "
                          "The kit's bar 1 sits on the track's first downbeat, at the track's own tempo. LOOP VOL / KIT VOL set the balance");
    wholeB[2].setTooltip ("The same, as two files that line up sample for sample: the whole track, and the kit looped over its length");
    wetB.setTooltip ("With each rank's FX (reverb, delay, drive, crush, filter, chop, glitch)");
    dryB.setTooltip ("No rank FX: the slices with their tone settings only (volume, pitch, attack, sustain, EQ)");
    for (auto* b : { &tailB, &trimB })
    {
        addAndMakeVisible (b);
        b->onClick = [this] { apply(); };
        b->setColour (juce::ToggleButton::tickColourId, c);
        b->setColour (juce::ToggleButton::textColourId, ck::phos);
    }
    tailB.setTooltip ("WET only: the reverb and delay ring on past the end of the loop until they are silent (up to 12 s), not cut off");
    trimB.setTooltip ("Cut the silence at the start and end. The time stamp moves with it, so the sound still lands in its place in your DAW");
    addAndMakeVisible (note);
    note.setFont (ck::mono (10.f));
    note.setColour (juce::Label::textColourId, ck::stencil);
    note.setJustificationType (juce::Justification::topLeft);
    note.setText (juce::CharPointer_UTF8 ("Every WAV carries a time stamp (Broadcast WAV) of where it starts on the A\xe2\x86\x92" "D timeline. "
                  "In your DAW use \"move to original position\" (Logic, Pro Tools, Reaper, Cubase) to rebuild the sequence."),
                  juce::dontSendNotification);
    sync();
    setSize (380, 272);
}

void KitOutPanel::sync()
{
    const auto o = proc.kitOutOptions (deck);
    for (int k = 0; k < 3; ++k) patB[k].setToggleState (o.pats == k, juce::dontSendNotification);
    for (int k = 0; k < 3; ++k) wholeB[k].setToggleState (o.whole == k, juce::dontSendNotification);
    patB[2].setEnabled (o.whole == 0);   // whole track: the patterns loop over it (THIS or A->D)
    trimB.setEnabled (o.whole == 0);
    wetB.setToggleState (o.wet, juce::dontSendNotification);
    dryB.setToggleState (! o.wet, juce::dontSendNotification);
    tailB.setToggleState (o.tail, juce::dontSendNotification);
    tailB.setEnabled (o.wet);
    trimB.setToggleState (o.trim, juce::dontSendNotification);
}

void KitOutPanel::apply()
{
    MeltdeckProcessor::KitOut o;
    for (int k = 0; k < 3; ++k) if (patB[k].getToggleState()) o.pats = k;
    for (int k = 0; k < 3; ++k) if (wholeB[k].getToggleState()) o.whole = k;
    if (o.whole > 0 && o.pats == 2) o.pats = 0;
    o.wet = wetB.getToggleState();
    o.tail = tailB.getToggleState();
    o.trim = trimB.getToggleState();
    proc.setKitOutOptions (deck, o);
    sync();
}

void KitOutPanel::paint (juce::Graphics& g)
{
    g.setColour (ck::phos);
    g.setFont (ck::mono (11.f));
    g.drawText ("DRAG OUT", 10, 6, getWidth() - 20, 16, juce::Justification::centredLeft);
}

void KitOutPanel::resized()
{
    auto r = getLocalBounds().reduced (10).withTrimmedTop (18);
    auto row = r.removeFromTop (28);
    const int w = row.getWidth() / 3;
    for (auto& b : patB) b.setBounds (row.removeFromLeft (w).reduced (2, 1));
    r.removeFromTop (6);
    row = r.removeFromTop (28);
    for (auto& b : wholeB) b.setBounds (row.removeFromLeft (w).reduced (2, 1));
    r.removeFromTop (6);
    row = r.removeFromTop (28);
    wetB.setBounds (row.removeFromLeft (w).reduced (2, 1));
    dryB.setBounds (row.removeFromLeft (w).reduced (2, 1));
    r.removeFromTop (4);
    tailB.setBounds (r.removeFromTop (24));
    trimB.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    note.setBounds (r);
}

void KitPage::refreshDragOptsTip()
{
    const auto o = proc.kitOutOptions (deck);
    const char* pats[] { "this pattern", "A-D in one file", "A-D as separate files" };
    const char* whole[] { "", "whole track + kit in one file, ", "whole track and kit as two files, " };
    dragOpts.setTooltip (juce::String ("DRAG OUT options. Now: ") + whole[o.whole] + pats[o.pats] + ", " + (o.wet ? (o.tail ? "wet + FX tail" : "wet") : "dry")
                         + (o.trim ? ", silence trimmed" : "") + ". These also apply to each rank's WAV handle");
}

KitPage::KitPage (MeltdeckProcessor& p, int d, juce::Colour c, const SkinState& s)
    : proc (p), deck (d), col (c), skin (s), dragAll (c, "DRAG OUT")
{
    rclick::flag (*this);
    setWantsKeyboardFocus (true);
    onBtn = std::make_unique<ParamControl> (p, Params::d (d, "kit"), "Kit On", c);
    trackBtn = std::make_unique<ParamControl> (p, Params::d (d, "loopAud"), "Loop", c);
    onBtn->getButton()->setTooltip ("Play the breakdown kit in place of the track (it follows this deck's play / pause)");
    trackBtn->getButton()->setTooltip ("LOOP: the track (loop) audio on / off, as KIT ON is for the kit. LOOP VOL stays where it is");
    for (auto* ctl : std::initializer_list<juce::Component*> { onBtn.get(), trackBtn.get(), &lenCombo, &cueCombo, &chainBtn, &stepsBtn, &padsBtn, &audBtn,
                                                             &velBtn, &hitBtn, &pitchBtn, &selBtn, &grooveBtn, &diceAllBtn, &clearBtn, &scanBtn,
                                                             &copyBtn, &pasteBtn, &dupBtn, &prevBtn, &nextBtn, &status, &dragAll, &dragOpts })
        addAndMakeVisible (ctl);
    refreshDragOptsTip();
    dragOpts.onClick = [this]
    {
        juce::CallOutBox::launchAsynchronously (guardedPopup (std::make_unique<KitOutPanel> (proc, deck, col)), dragOpts.getScreenBounds(), nullptr);
    };
    for (auto* ctl : std::initializer_list<juce::Component*> { &recBtn, &nrBtn, &nrCombo, &fullBtn, &eraseBtn, &learnBtn })
        addChildComponent (ctl);
    status.setFont (ck::mono (10.f));
    status.setColour (juce::Label::textColourId, ck::phos);
    status.setJustificationType (juce::Justification::centredLeft);
    status.setMinimumHorizontalScale (0.6f);
    auto& kit = proc.getKit (d);
    auto toggle = [this] (juce::TextButton& b, juce::Colour on)
    {
        b.setClickingTogglesState (true);
        b.setColour (juce::TextButton::buttonOnColourId, on);
        b.setColour (juce::TextButton::textColourOnId, ink);
    };

    // pattern length (of the pattern being edited)
    for (int i = 0; i < 6; ++i) lenCombo.addItem (juce::String (bd::lenBars[i]) + (bd::lenBars[i] == 1 ? " Bar" : " Bars"), i + 1);
    lenCombo.setTooltip ("Length of the pattern you are editing");
    lenCombo.onChange = [this]
    {
        auto& k = proc.getKit (deck);
        k.lenIdx[k.editPat.load()].store (juce::jlimit (0, 5, lenCombo.getSelectedId() - 1));
        repaint();
    };
    {
        const char* qn[] { "CUE: END", "CUE: 1 BAR", "CUE: 1/2", "CUE: 1/4", "CUE: 1/8", "CUE: 1/16", "CUE: NOW" };
        for (int q = 0; q < bd::KitPlayer::numCueQ; ++q) cueCombo.addItem (qn[q], q + 1);
    }
    cueCombo.setTooltip ("CUE: when the pattern you pick (A B C D) takes over while the kit plays. END = when the playing pattern ends. "
                         "1 BAR .. 1/16 = on the next bar, half bar, beat, 1/8 or 1/16 of the master clock (it starts from its top). "
                         "NOW = at once (the next 1/16), going on from the same place in the bar");
    cueCombo.onChange = [this] { proc.getKit (deck).cueQ.store (juce::jlimit (0, bd::KitPlayer::numCueQ - 1, cueCombo.getSelectedId() - 1)); };
    toggle (chainBtn, ck::lime);
    chainBtn.setTooltip ("CHAIN: play the patterns in order (A, B, C, D), each for its repeat count. Right-click a pattern to set its count "
                         "(0 = skip it). Click a pattern while it plays to jump to it at the end of the current one.");
    chainBtn.onClick = [this] { proc.getKit (deck).chain.store (chainBtn.getToggleState()); repaint(); };
    for (auto* b : { &stepsBtn, &padsBtn }) { toggle (*b, col); b->setRadioGroupId (100 + deck); }
    stepsBtn.setToggleState (true, juce::dontSendNotification);
    stepsBtn.setTooltip ("Step view: the drum-machine grid");
    padsBtn.setTooltip ("Pad view: 9 pads to play the rows by hand or from a MIDI controller");
    stepsBtn.onClick = [this] { setView (false); };
    padsBtn.onClick = [this] { setView (true); };
    toggle (audBtn, ck::phos);
    audBtn.setToggleState (true, juce::dontSendNotification);
    audBtn.setTooltip ("AUDITION: hear a hit when you place it or change it (while the kit is stopped)");
    addAndMakeVisible (trackAudBtn);
    toggle (trackAudBtn, ck::orange);
    trackAudBtn.setTooltip ("AUDITION NOTE: on = when you move a TONE or FX knob, the note it changes plays (with its effects), like the NOTE PITCH knob. Off = the sound stops at once");
    trackAudBtn.onClick = [this] { if (! trackAudBtn.getToggleState()) proc.getKit (deck).cutNow(); };
    audHook.f = [this] { auditionPoke(); };
    for (auto* b : { &velBtn, &hitBtn, &pitchBtn }) { toggle (*b, ck::sky); b->setRadioGroupId (200 + deck); b->onClick = [this] { repaint(); }; }
    pitchBtn.setTooltip ("PITCH: drag a lit step up / down (or scroll on it) to change its pitch in semitones; its length stays. The number on each step is its pitch. "
                         "With a SELECT box, the whole box moves. In any mode: Alt-scroll or the up / down arrow keys (Shift = an octave). Cmd + drag sideways: choose its slice.");
    velBtn.setToggleState (true, juce::dontSendNotification);   // up / down = VOLUME by default
    velBtn.setTooltip ("VEL (default): drag a lit step up / down to set its volume (velocity). Drag sideways: move it. Cmd + drag sideways: another slice");
    hitBtn.setTooltip ("Drag a lit step up / down (or scroll on it) to choose which hit of the row it plays (Cmd + drag sideways does it in any mode). "
                       "With a SELECT box, scroll or the row's < > arrows change every lit step in the box.");
    toggle (selBtn, ck::orange);
    selBtn.setTooltip ("SELECT: drag a box over the steps (or shift-drag at any time). Then COPY / PASTE / DUP, or Delete to clear.");

    grooveBtn.setTooltip ("Put the track's own groove in this pattern");
    grooveBtn.onClick = [this] { proc.backup ("before groove"); proc.getKit (deck).loadGroove(); repaint(); };
    diceAllBtn.setTooltip ("Roll a new part on every row of this pattern (from the track's groove and its hits)");
    diceAllBtn.onClick = [this] { proc.backup ("before dice all"); for (int r = 0; r < bd::numRows; ++r) proc.getKit (deck).randomizeRow (r, totalSteps(), rnd); repaint(); };
    clearBtn.setTooltip ("Clear every row of this pattern");
    clearBtn.onClick = [this] { proc.backup ("before clear pattern"); proc.getKit (deck).clearPattern(); hasSel = false; repaint(); };
    scanBtn.setTooltip ("RESCAN: break the track down again (keeps your patterns). Pick a stem to cut every rank from that stem only (e.g. chop the vocals into the pads), or Full mix.");
    scanBtn.onClick = [this]
    {
        // RESCAN: cut the kit again, from the same source or from one stem (reslice your own sample by stem)
        auto& k = proc.getKit (deck);
        auto smp = proc.getDeck (deck).getSampleForGui();
        const bool stemsReady = smp != nullptr && smp->hasStems && smp->stemProgress.load() >= 0.999f;
        juce::PopupMenu m;
        m.addItem ("Rescan (" + juce::String (bd::sliceSourceNames[juce::jlimit (0, 5, k.sliceSrc.load() + 1)]) + ")", smp != nullptr, false, [this] { proc.breakDown (deck); });
        {
            // one rank only: the other ranks, the patterns and the other slice edits stay
            const bool can = smp != nullptr && k.getKitForGui() != nullptr && proc.rankScanBusy.load() < 0;
            m.addItem ("Rescan MELODY only (16 chops of a phrase)", can, false, [this] { proc.rescanRank (deck, bd::notes); });
            juce::PopupMenu one;
            for (int r = 0; r < bd::numRows; ++r) one.addItem (bd::rowNames[r], can, false, [this, r] { proc.rescanRank (deck, r); });
            m.addSubMenu ("Rescan one rank only (the others stay)", one, can);
        }
        m.addSeparator();
        m.addSectionHeader ("Slice every rank from:");
        for (int src = -1; src <= 4; ++src)
        {
            const bool needsStems = src >= 0 && src <= 3;
            m.addItem (bd::sliceSourceNames[src + 1], smp != nullptr && (! needsStems || stemsReady), k.sliceSrc.load() == src, [this, src]
            {
                proc.backup ("before rescan", true);
                proc.getKit (deck).sliceSrc.store (src);
                proc.breakDown (deck);
            });
        }
        if (smp != nullptr && ! stemsReady)
            m.addItem ("Separate stems first (then pick a stem)", [this] { proc.requestStems (deck); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scanBtn));
    };
    copyBtn.setTooltip ("Copy the selected steps (Cmd+C)");
    copyBtn.onClick = [this] { copySel(); };
    pasteBtn.setTooltip ("Paste at the last step you clicked (Cmd+V). One copied row pastes into the clicked row.");
    pasteBtn.onClick = [this] { pasteAt (cursorSt, cursorR); };
    dupBtn.setTooltip ("Duplicate: paste the selection right after itself and select the copy (Cmd+D)");
    dupBtn.onClick = [this] { duplicateSel(); };
    prevBtn.onClick = [this] { pageBy (-1); };
    nextBtn.onClick = [this] { pageBy (1); };
    prevBtn.setTooltip ("Back half a view: 2 bars when 4 are on screen (hotkey: [ ). Or swipe side to side / Shift + wheel over the steps");
    nextBtn.setTooltip ("On half a view: 2 bars when 4 are on screen (hotkey: ] ). Or swipe side to side / Shift + wheel over the steps");
    addAndMakeVisible (followBtn);
    addAndMakeVisible (zoomBtn);
    rowTop = juce::jlimit (0, bd::numRows - 1, (int) proc.apvts.state.getProperty ("kitRowTop" + juce::String (d), 0));
    toggle (followBtn, ck::phos);
    followBtn.setTooltip ("FOLLOW: the view moves with the playhead. Off: the view stays where you put it (use < > or [ ]). Hotkey: F");
    followBtn.onClick = [this] { setFollow (followBtn.getToggleState()); };
    zoomBtn.setTooltip ("Zoom: show 1, 2, 4, 8 or 16 (default) bars. A shorter pattern fills the width. The view moves by half of it. Hotkeys: - and =");
    zoomBtn.onClick = [this]
    {
        juce::PopupMenu m;
        for (int b : { 1, 2, 4, 8, 16 }) m.addItem (juce::String (b) + (b == 1 ? " bar" : " bars") + " on screen", true, zoomBars == b, [this, b] { setZoom (b * bd::stepsPerBar); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&zoomBtn));
    };
    follow = (bool) proc.apvts.state.getProperty ("kitFollow" + juce::String (d), true);
    followBtn.setToggleState (follow, juce::dontSendNotification);
    setZoom ((int) proc.apvts.state.getProperty ("kitZoom5_" + juce::String (d), ui::prefs().zoomBars * bd::stepsPerBar));   // 16 bars on screen
    // what DRAG OUT hands over: the kit loop (WAV / MP3 / MIDI / one WAV per row) or the track itself (a loop of the
    // pattern's length from the playhead's bar, WAV / MP3 / stems). Loops are exactly the pattern's length.
    addAndMakeVisible (exportBox);
    for (int k = 0; k < (int) MeltdeckProcessor::ExportKind::numKinds; ++k) exportBox.addItem (juce::CharPointer_UTF8 (MeltdeckProcessor::exportNames[k]), k + 1);
    exportBox.setSelectedId ((int) proc.apvts.state.getProperty ("kitExport" + juce::String (d), 1), juce::dontSendNotification);
    exportBox.onChange = [this] { proc.apvts.state.setProperty ("kitExport" + juce::String (deck), exportBox.getSelectedId(), nullptr); };
    exportBox.setTooltip ("What DRAG OUT gives you. Kit loop / rows: the pattern at the master tempo. Track loop / stems: the track's own "
                          "audio, the pattern's length in bars from the bar the playhead is in. MIDI: one track per row.");
    dragAll.setTooltip ("Drag into your DAW or Finder: the format picked on the left (loops are the pattern's length)");
    dragAll.ready = [this]
    {
        const int k = exportBox.getSelectedId() - 1;
        return k >= (int) MeltdeckProcessor::ExportKind::trackWav ? proc.getDeck (deck).getSampleForGui() != nullptr
                                                                    : proc.getKit (deck).getKitForGui() != nullptr;
    };
    dragAll.makeFiles = [this] { return proc.exportDeck (deck, (MeltdeckProcessor::ExportKind) juce::jlimit (0, 7, exportBox.getSelectedId() - 1)); };

    // pad view controls
    toggle (recBtn, rec);
    recBtn.setTooltip ("REC > STEPS: what you drum on the pads (mouse, keys or MIDI) is written into the pattern, on each pad's rank, "
                       "at the nearest 1/16 (overdub). Turning it on starts the kit and the deck if they are off.");
    recBtn.onClick = [this]
    {
        const bool on = recBtn.getToggleState();
        proc.getKit (deck).padRec.store (on);
        if (! on) return;
        if (auto* kp = proc.apvts.getParameter (Params::d (deck, "kit")); kp != nullptr && kp->getValue() < 0.5f) kp->setValueNotifyingHost (1.f);
        if (! proc.getDeck (deck).uiPlaying.load() && ! proc.getDeck (deck).uiPending.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, deck);
    };
    // NOTE REPEAT is now SLICE LEN: how long each pad hit plays
    nrBtn.setEnabled (false);
    nrBtn.setTooltip ("SLICE LEN: how long each pad hit plays (pick on the right)");
    for (int i = 0; i < bd::numPadLens; ++i) nrCombo.addItem (i == 0 ? juce::String ("Full slice") : juce::String (bd::padLenNames[i]), i + 1);
    nrCombo.setSelectedId (kit.padLen.load() + 1, juce::dontSendNotification);
    nrCombo.setTooltip ("SLICE LEN: Full = the slice as cut (and the rank's SUS). 1 Bar .. 1/32 = each pad hit plays exactly that long.");
    nrCombo.onChange = [this] { proc.getKit (deck).padLen.store (juce::jlimit (0, bd::numPadLens - 1, nrCombo.getSelectedId() - 1)); };
    kit.noteRepeat.store (false);
    toggle (padKeysBtn, ck::lime);
    padKeysBtn.setToggleState (padKeysOn (proc), juce::dontSendNotification);
    padKeysBtn.setTooltip ("KEYS > PADS: in pad view the laptop keys T Y U / G H J / B N M play the pads and 5 6 7 8 pick the bank. "
                           "Turn it off when a MIDI pad controller is plugged in (or to type freely).");
    padKeysBtn.onClick = [this] { proc.apvts.state.setProperty ("padKeys", padKeysBtn.getToggleState(), nullptr); repaint(); };
    for (int i = 0; i < bd::numPadBanks; ++i)
    {
        auto& bb = bankBtns[i];
        bb.setButtonText (bankLabel (i));
        rclick::setMenu (bb, [this, b = i]
        {
            juce::PopupMenu m;
            m.addItem (1, "Rename this bank...");
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, b] (int res) { if (res == 1) renameBank (b); });
        });   // right-click: its menu (rename)
        bb.setClickingTogglesState (true);
        bb.setRadioGroupId (500 + d);
        bb.setColour (juce::TextButton::buttonOnColourId, ck::orange);
        bb.setColour (juce::TextButton::textColourOnId, ink);
        bb.setTooltip ("Pad bank " + juce::String (i + 1) + " (key " + juce::String (5 + i) + "): its own 9 pads. Right-click to rename it. "
                       + (i == 0 ? "Starts as one rank per pad." : (i == 1 ? "Starts with percussion ranks." : (i == 2 ? "Starts with the melody rank's slices 1-9." : "Starts with the bassline's slices 1-9."))));
        bb.onClick = [this, i] { setPadBank (i); };
        addChildComponent (bb);
    }
    addChildComponent (padKeysBtn);
    // CLICK (metronome on the master tempo) and the time signature, for drumming on the pads
    metroBtn.setClickingTogglesState (true);
    metroBtn.setColour (juce::TextButton::buttonOnColourId, ck::orange);
    metroBtn.setColour (juce::TextButton::textColourOnId, ink);
    metroBtn.setTooltip ("CLICK: a metronome on the master tempo (accent on the first beat of the bar). Only in your speakers: not recorded, not sent to virtual out.");
    metroAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "metro", metroBtn);
    sigBox.addItemList (Params::timeSigNames, 1);
    sigBox.setTooltip ("Time signature (whole app): the click, kit bars and pattern lengths, and the launch grid's 1 Bar. 6/8, 7/8 and 12/8 click on eighths.");
    sigAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "timeSig", sigBox);
    addChildComponent (metroBtn);
    addChildComponent (sigBox);
    bankBtns[juce::jlimit (0, bd::numPadBanks - 1, kit.padBank.load())].setToggleState (true, juce::dontSendNotification);
    toggle (fullBtn, ck::lime);
    fullBtn.setTooltip ("FULL LEVEL: every pad hit plays at full velocity");
    fullBtn.onClick = [this] { proc.getKit (deck).fullLevel.store (fullBtn.getToggleState()); };
    toggle (eraseBtn, rec);
    eraseBtn.setTooltip ("ERASE: hold a pad while the pattern plays to remove its row's steps as they go by");
    eraseBtn.onClick = [this] { proc.getKit (deck).erase.store (eraseBtn.getToggleState()); };
    toggle (learnBtn, learn);
    learnBtn.setTooltip ("LEARN MIDI: then hit a pad on your controller; it plays the selected pad from now on");
    learnBtn.onClick = [this] { proc.getKit (deck).padLearn.store (learnBtn.getToggleState() ? padSel : -1); };

    // NOTE PITCH: the picked note only (the rank's ROW PITCH moves them all)
    addAndMakeVisible (noteK);
    noteK.setRange (-(double) bd::KitPlayer::maxStepSemis, (double) bd::KitPlayer::maxStepSemis, 1.0);
    noteK.defaultValue = 0.0;
    noteK.setDoubleClickReturnValue (true, 0.0);
    unitKnob (noteK, "st", 0);
    noteK.popupName = "NOTE PITCH";
    noteK.setColour (juce::Slider::rotarySliderFillColourId, ck::orange);
    noteK.setTooltip ("NOTE PITCH: the pitch of ONE note, the one with the ring (the last note you placed, clicked or pitched). "
                      "Other notes of the rank stay. ROW PITCH moves the whole rank. Double-click = 0");
    noteK.onValueChange = [this]
    {
        if (! noteValid()) return;
        auto& kt = proc.getKit (deck);
        const int p = kt.editPat.load(), v = (int) noteK.getValue();
        if (kt.semisAt (p, noteR, noteSt) == v) return;
        kt.setSemis (p, noteR, noteSt, v);
        audition (noteR, kt.hitAt (p, noteR, noteSt) - 1, v);
        cellR = noteR; cellSt = noteSt;
        repaint();
    };
    for (int r = 0; r < bd::numRows; ++r)
    {
        auto rc = kitRowCol[r];
        auto& q = kit.rs[r];
        std::atomic<float>* vals[] { &q.vol, &q.pitch, &q.attack, &q.sustain, &q.low, &q.mid, &q.high };
        const double lo[] { 0.0, -24.0, -1.0, 0.0, -15.0, -15.0, -15.0 }, hi[] { 1.5, 24.0, 1.0, 1.0, 15.0, 15.0, 15.0 };
        const double def[] { 1.0, 0.0, 0.0, (double) bd::susNatural, 0.0, 0.0, 0.0 };
        for (int k = 0; k < 7; ++k)
        {
            auto* kn = knobs.add (new Knob());
            addAndMakeVisible (kn);
            kn->setRange (lo[k], hi[k], k == 1 ? 1.0 : 0.0);
            kn->defaultValue = def[k];
            kn->setDoubleClickReturnValue (true, def[k]);
            kn->setColour (juce::Slider::rotarySliderFillColourId, rc);
            if (k == 3)
            {
                kn->textFromValueFunction = [] (double v) { return bd::susText ((float) v); };
                kn->setMouseDragSensitivity (220);
                kn->detents.push_back (bd::susNatural); kn->majorDetent.push_back (true);   // a soft stop at "as cut"
            }
            if (k == 0 || k == 2) percentKnob (*kn, k == 2);
            else if (k != 3) unitKnob (*kn, k == 1 ? "st" : "dB", k == 1 ? 0 : 1);
            kn->setValue (vals[k]->load(), juce::dontSendNotification);
            {
                const char* sn[] { "VOL", "ROW PITCH", "ATTACK", "SUSTAIN", "LOW", "MID", "HIGH" };
                kn->popupName = juce::String (bd::rowNames[r]) + " " + sn[k];
            }
            auto* target = vals[k];
            kn->onValueChange = [kn, target] { target->store ((float) kn->getValue()); };
            const char* full[] { "Volume", "Row pitch: moves EVERY note of this rank (semitones). For one note, use NOTE PITCH (left)", "Attack: left fades the hit in (up to 300 ms), right punches the transient (up to +12 dB)",
                                 "Sustain (tail): left shortens the tail with a fade, down to a sharp STAB at 0; centre plays the slice AS CUT; right holds the note from 1/16 up to 4 BARS",
                                 "Low EQ (dB)", "Mid EQ (dB)", "High EQ (dB)" };
            kn->setTooltip (juce::String (bd::rowNames[r]) + " " + full[k] + ". Double-click resets.");
        }
        {
            std::atomic<float>* fv[] { &q.rev, &q.revSize, &q.dly, &q.dlyTime, &q.drive, &q.crush, &q.filt, &q.chop, &q.glitch };
            const double flo[] { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0 }, fhi[] { 1.0, 1.0, 1.0, (double) bd::numDlyTimes - 1, 1.0, 1.0, 1.0, 1.0, 1.0 };
            const double fdef[] { 0.0, 0.5, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
            const char* ftip[] { "Reverb: how much of this row goes into its own reverb",
                                 "Reverb size: small room (left) to big hall (right), for this row only",
                                 "Delay: tempo echo amount (more = more repeats). The repeats bounce left / right.",
                                 "Delay time: 1/16, 1/8, 3/16, 1/4, 3/8 or 1/2 note",
                                 "Drive: saturation, from warm to crushed",
                                 "Crush: fewer bits and a lower sample rate (lo-fi)",
                                 "Filter: left = low-pass (darker), right = high-pass (thinner), centre = off",
                                 "Chop: a tempo gate on this row. Left third = 1/8, middle = 1/16, right = 1/32. 0 = off",
                                 "Glitch: on random 1/16 steps a tiny piece of this row repeats (sometimes backwards). More = more often, and shorter pieces. 0 = off" };
            for (int k = 0; k < numFxKnobs; ++k)
            {
                auto* kn = fxKnobs.add (new Knob());
                addChildComponent (kn);
                kn->setRange (flo[k], fhi[k], k == 3 ? 1.0 : 0.0);
                kn->defaultValue = fdef[k];
                kn->setDoubleClickReturnValue (true, fdef[k]);
                kn->setColour (juce::Slider::rotarySliderFillColourId, rc);
                if (k < 3 || k == 4 || k == 5) percentKnob (*kn, false);
                if (k == 3) kn->textFromValueFunction = [] (double v) { return juce::String (bd::dlyNames[juce::jlimit (0, bd::numDlyTimes - 1, (int) std::round (v))]); };
                if (k == 6) kn->textFromValueFunction = [] (double v) { return std::abs (v) < 0.02 ? juce::String ("OFF") : (v < 0 ? "LP " : "HP ") + juce::String ((int) std::round (std::abs (v) * 100)) + "%"; };
                if (k == 6)
                {
                    kn->detents.push_back (0.0); kn->majorDetent.push_back (true);
                    // typed: "LP 40" / "-40" = low-pass 40%, "HP 40" / "40" = high-pass 40%, "off" / 0 = off
                    kn->valueFromTextFunction = [] (const juce::String& s)
                    {
                        const auto u = s.toUpperCase();
                        if (u.contains ("OFF")) return 0.0;
                        double v = std::abs (u.retainCharacters ("0123456789.").getDoubleValue());
                        if (v > 1.0 || u.contains ("%")) v /= 100.0;
                        return (u.contains ("LP") || u.contains ("-")) ? -v : v;
                    };
                }
                if (k == 7) kn->textFromValueFunction = [] (double v) { return v < 0.001 ? juce::String ("OFF") : juce::String (v < 0.34 ? "1/8" : (v < 0.67 ? "1/16" : "1/32")); };
                if (k == 8) kn->textFromValueFunction = [] (double v) { return v < 0.001 ? juce::String ("OFF") : juce::String ((int) std::round (v * 100)) + "%"; };
                kn->setValue (fv[k]->load(), juce::dontSendNotification);
                {
                    const char* fn[] { "REVERB", "REV SIZE", "DELAY", "DELAY TIME", "DRIVE", "CRUSH", "FILTER", "CHOP", "GLITCH" };
                    kn->popupName = juce::String (bd::rowNames[r]) + " " + fn[k];
                }
                auto* target = fv[k];
                kn->onValueChange = [kn, target] { target->store ((float) kn->getValue()); };
                kn->setTooltip (juce::String (bd::rowNames[r]) + " " + ftip[k] + ". Double-click resets.");
            }
        }
        auto mk = [&] (juce::OwnedArray<juce::TextButton>& arr, const char* t, juce::Colour on)
        {
            auto* b = arr.add (new juce::TextButton (t));
            addAndMakeVisible (b);
            b->setClickingTogglesState (true);
            b->setColour (juce::TextButton::buttonOnColourId, on);
            b->setColour (juce::TextButton::textColourOnId, ink);
            return b;
        };
        auto* pl = playB.add (new juce::TextButton (juce::CharPointer_UTF8 ("\xe2\x99\xaa")));   // a note: hear the slice (not play the pattern)
        addAndMakeVisible (pl);
        pl->setTriggeredOnMouseDown (true);
        pl->setTooltip ("HEAR: plays the " + juce::String (bd::rowNames[r]).toLowerCase() + " rank's chosen slice once, so you can pick a slice with < >. It does not start the pattern (hotkey: P or Return with the mouse on the rank)");
        pl->onClick = [this, r] { playRow (r); };
        auto* m = mk (muteB, "M", rec);
        m->setTooltip ("Mute this row (hotkey: M with the mouse on the row)");
        m->setToggleState (q.mute.load(), juce::dontSendNotification);
        m->onClick = [this, r, m] { proc.getKit (deck).rs[r].mute.store (m->getToggleState()); };
        auto* so = mk (soloB, "S", learn);
        so->setTooltip ("Solo this row (hotkey: S with the mouse on the row)");
        so->setToggleState (q.solo.load(), juce::dontSendNotification);
        so->onClick = [this, r, so] { proc.getKit (deck).rs[r].solo.store (so->getToggleState()); };
        auto* rv = mk (revB, "\xe2\x97\x80", ck::lime);
        rv->setButtonText (juce::CharPointer_UTF8 ("\xe2\x97\x80"));
        rv->setToggleState (q.backward.load(), juce::dontSendNotification);
        rv->setTooltip ("Reverse: the " + juce::String (bd::rowNames[r]).toLowerCase() + " row's slices play backwards. Alt-click a lit step to reverse only that step.");
        rv->onClick = [this, r, rv] { proc.getKit (deck).rs[r].backward.store (rv->getToggleState()); repaint(); };
        auto* sw = mk (swB, "SW", ck::lime);
        sw->setToggleState (q.swing.load(), juce::dontSendNotification);
        sw->setTooltip ("Swing: the " + juce::String (bd::rowNames[r]).toLowerCase() + " rank's off-beat 1/16 steps (files 2, 4, 6 ...) play late by the kit's SWING amount. "
                        "Turn it on for some ranks only (hats, perc) for a loose groove over a straight kick.");
        sw->onClick = [this, r, sw] { proc.getKit (deck).rs[r].swing.store (sw->getToggleState()); repaint(); };
        auto* dc = diceB.add (new juce::TextButton ("?"));
        addAndMakeVisible (dc);
        dc->setTooltip ("Dice: roll a new " + juce::String (bd::rowNames[r]).toLowerCase() + " part");
        dc->onClick = [this, r] { proc.backup ("before dice row", true); proc.getKit (deck).randomizeRow (r, totalSteps(), rnd); repaint(); };
        auto* cl = clrB.add (new juce::TextButton (juce::CharPointer_UTF8 ("\xc3\x97")));
        addAndMakeVisible (cl);
        cl->setTooltip ("Clear the " + juce::String (bd::rowNames[r]).toLowerCase() + " row (this pattern)");
        cl->onClick = [this, r] { proc.backup ("before clear row", true); proc.getKit (deck).clearRow (r); repaint(); };
        auto* dg = drags.add (new DragOut (rc));
        addAndMakeVisible (dg);
        dg->setTooltip ("WAV out (not play): drag this rank (master tempo) into your DAW or Finder as WAV. The DRAG OUT options (the arrow by DRAG OUT) apply: pattern(s), wet / dry, tail, trim");
        dg->ready = [this, r] { return proc.getKit (deck).rowHasHits (r); };
        dg->makeFiles = [this, r] { return proc.renderKitFiles (deck, 1 << r, juce::String (bd::rowNames[r])); };
    }
    for (auto* b : { &toneBtn, &fxBtn })
    {
        addAndMakeVisible (b);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (300 + d);
        b->setColour (juce::TextButton::buttonOnColourId, ck::lime);
        b->setColour (juce::TextButton::textColourOnId, ink);
    }
    toneBtn.setTooltip ("Row knobs: volume, pitch, attack, sustain, EQ");
    fxBtn.setTooltip ("Row knobs: each row's own reverb, delay, drive, crush and filter");
    addAndMakeVisible (swingBox);
    {
        const int pcts[] { 50, 54, 58, 62, 66, 70, 75 };
        // id = percent (1/16 swing) or 100 + percent (1/8 swing)
        swingBox.addSectionHeading ("1/16 SWING (moves the 2nd 1/16 of each 1/8)");
        for (int k = 0; k < 7; ++k) swingBox.addItem (k == 0 ? juce::String ("SW 50 (straight)") : "SW " + juce::String (pcts[k]) + "%", pcts[k]);
        swingBox.addSectionHeading ("1/8 SWING (moves the \"and\" of each beat)");
        for (int k = 1; k < 7; ++k) swingBox.addItem ("SW8 " + juce::String (pcts[k]) + "%", 100 + pcts[k]);
        auto& kk = proc.getKit (d);
        swingBox.setSelectedId (juce::roundToInt (kk.swing.load() * 100.f) + (kk.swingGrid.load() == 1 ? 100 : 0), juce::dontSendNotification);
        if (swingBox.getSelectedId() == 0) swingBox.setSelectedId (62, juce::dontSendNotification);
        swingBox.setTooltip ("SWING for every rank with SW lit. SW (1/16): the 2nd 1/16 of each 1/8 comes late (hats in 1/16s). "
                             "SW8 (1/8): the \"and\" of each beat comes late (hats or chords in 1/8s). 50% = straight, 58-62% = light, 66% = triplet feel, 75% = hard");
        swingBox.onChange = [this]
        {
            const int id = swingBox.getSelectedId();
            auto& k = proc.getKit (deck);
            k.swingGrid.store (id >= 100 ? 1 : 0);
            k.swing.store ((id % 100) / 100.f);
        };
    }
    addAndMakeVisible (bandsBtn);
    bandsBtn.setClickingTogglesState (true);
    bandsBtn.setColour (juce::TextButton::buttonOnColourId, ck::lime);
    bandsBtn.setColour (juce::TextButton::textColourOnId, ink);
    bandsBtn.setToggleState (proc.getKit (d).bands.load(), juce::dontSendNotification);
    bandsBtn.setTooltip ("BANDS: each row plays only its own frequency band (SUB under 80 Hz, MID BASS 60 Hz-4 kHz, HAT over 5 kHz ...). "
                         "Off: every slice plays full range. Right-click a rank name > BAND RANGE to make one rank's band wider (clearer) or tighter.");
    bandsBtn.onClick = [this] { proc.getKit (deck).bands.store (bandsBtn.getToggleState()); };
    for (auto* b : { &inspPrev, &inspNext })
    {
        addAndMakeVisible (b);
        b->setTooltip (b == &inspPrev ? "The rank's slice before this one" : "The rank's next slice");
        b->onClick = [this, b] { setSel (insp, proc.getKit (deck).rs[insp].sel.load() + (b == &inspPrev ? -1 : 1), true); };
    }
    // AUDITION NOTE listens to every rank knob (TONE, FX); the NOTE PITCH knob plays its note already
    for (auto* kn : knobs) kn->addMouseListener (&audHook, false);
    for (auto* kn : fxKnobs) kn->addMouseListener (&audHook, false);
    toneBtn.onClick = [this] { setBank (false); };
    fxBtn.onClick = [this] { setBank (true); };
    setView ((bool) proc.apvts.state.getProperty ("kitPads" + juce::String (d), false));
    setBank ((bool) proc.apvts.state.getProperty ("kitFx" + juce::String (d), false));
    insp = juce::jlimit (0, bd::numRows - 1, (int) proc.apvts.state.getProperty ("kitInsp" + juce::String (d), (int) bd::kick));
}

void KitPage::setBank (bool fx)
{
    fxBank = fx;
    proc.apvts.state.setProperty ("kitFx" + juce::String (deck), fx, nullptr);
    for (auto* k : knobs) k->setVisible (! fx);
    for (auto* k : fxKnobs) k->setVisible (fx);
    toneBtn.setToggleState (! fx, juce::dontSendNotification);
    fxBtn.setToggleState (fx, juce::dontSendNotification);
    repaint();
}

KitPage::Cols KitPage::cols() const
{
    Cols c {};
    const float W = (float) getWidth();
    // on each rank: grip (drag = its place in the list), name, < slice >, M, S, DK. Then the steps, all the way to the right.
    // The rest of a rank's controls are in the strip under the list, for the rank you picked
    c.play = 0.f; c.grip = 7.f; c.name = c.grip + 12.f; c.hitL = c.name + 62.f; c.hitName = c.hitL + 14.f; c.hitR = c.hitName + 84.f;
    c.m = c.hitR + 15.f; c.s = c.m + 21.f; c.dk = c.s + 21.f;
    c.grid = c.dk + 25.f;
    c.gridW = W - 4.f - c.grid;
    return c;
}

juce::Rectangle<float> KitPage::cellRect (int r, int kk) const
{
    auto c = cols();
    const float cw = c.gridW / (float) vis();
    return juce::Rectangle<float> (c.grid + kk * cw, rowRect (r).getY(), cw, (float) rowH).reduced (cw > 14.f ? 1.5f : (cw > 4.f ? 1.f : 0.f), 2.5f);
}

juce::Rectangle<float> KitPage::padRect (int pad) const
{
    auto c = cols();
    const float h = juce::jlimit (150.f, 420.f, (float) (getHeight() - headH - inspH)) - 8.f, gap = 8.f;
    const float sz = juce::jmin ((h - 2 * gap) / 3.f, (c.gridW * 0.6f - 2 * gap) / 3.f);
    const int cx = pad % 3, cy = 2 - pad / 3;   // pad 1 bottom left, as on an MPC
    return { c.grid + 6.f + cx * (sz + gap), (float) headH + 4.f + cy * (sz + gap), sz, sz };
}

void KitPage::resized()
{
    auto c = cols();
    // row 1: KIT ON, TRACK | A B C D, CHAIN, length | STEPS / PADS, AUDITION, VEL / HIT, SELECT | DRAG KIT OUT
    auto h = getLocalBounds().removeFromTop (24);
    onBtn->setBounds (h.removeFromLeft (64).reduced (1, 0));
    trackBtn->setBounds (h.removeFromLeft (58).reduced (1, 0));
    h.removeFromLeft (10);
    patX = (float) h.getX();
    h.removeFromLeft (4 * 28 + 4);
    chainBtn.setBounds (h.removeFromLeft (58).reduced (1, 0));
    lenCombo.setBounds (h.removeFromLeft (84).reduced (1, 0));
    cueCombo.setBounds (h.removeFromLeft (92).reduced (1, 0));
    h.removeFromLeft (12);
    stepsBtn.setBounds (h.removeFromLeft (52).reduced (1, 0));
    padsBtn.setBounds (h.removeFromLeft (48).reduced (1, 0));
    h.removeFromLeft (8);
    audBtn.setBounds (h.removeFromLeft (76).reduced (1, 0));
    h.removeFromLeft (8);
    velBtn.setBounds (h.removeFromLeft (40).reduced (1, 0));
    hitBtn.setBounds (h.removeFromLeft (40).reduced (1, 0));
    pitchBtn.setBounds (h.removeFromLeft (54).reduced (1, 0));
    h.removeFromLeft (8);
    selBtn.setBounds (h.removeFromLeft (62).reduced (1, 0));
    h.removeFromLeft (10);
    dragOpts.setBounds (h.removeFromRight (22).withTrimmedRight (2));
    dragAll.setBounds (h.removeFromRight (juce::jmin (104, h.getWidth() / 2)).withTrimmedRight (2));
    exportBox.setBounds (h.withTrimmedRight (4));
    // row 2, over the grid: < status ... GROOVE DICE ALL CLEAR RESCAN  COPY PASTE DUP >
    const int y2 = 28;
    prevBtn.setBounds ((int) c.grid, y2, 22, 22);
    nextBtn.setBounds ((int) (c.grid + c.gridW) - 22, y2, 22, 22);
    followBtn.setBounds ((int) c.grid + 24, y2, 56, 22);
    zoomBtn.setBounds ((int) c.grid + 82, y2, 54, 22);
    {
        // the edit buttons share what is left of the line (they shrink a little on a narrow window)
        auto rb = juce::Rectangle<int> ((int) c.grid + 140, y2, (int) c.gridW - 166, 22);
        juce::Component* bs[] { &grooveBtn, &diceAllBtn, &clearBtn, &scanBtn, &copyBtn, &pasteBtn, &dupBtn };
        const int want[] { 58, 66, 48, 58, 46, 50, 40 };
        int sum = 6;
        for (int w : want) sum += w;
        const float f = juce::jmin (1.f, rb.getWidth() / (float) sum);
        for (int i = 0; i < 7; ++i)
        {
            if (i == 4) rb.removeFromLeft ((int) (6 * f));
            bs[i]->setBounds (rb.removeFromLeft ((int) (want[i] * f)).reduced (1, 0));
        }
    }
    {
        // left of the grid: PLAYING / EDIT / NEXT (one rank list now: no DRUMS / MUSIC page keys)
        status.setBounds (4, y2, juce::jmax (0, (int) c.grid - 34), 22);
    }
    const int body = juce::jmax (minRowH(), getHeight() - headH - inspH);
    nVis = juce::jlimit<int> (1, bd::numRows, body / minRowH());
    rowTop = juce::jlimit (0, bd::numRows - nVis, rowTop);
    rowH = juce::jlimit (minRowH(), 44, body / nVis);
    // the strip for the picked rank: name, < slice >, dice, clear, swing, reverse | TONE / FX and their knobs | the kit's BANDS, SWING
    {
        auto st = getLocalBounds().removeFromBottom (inspH).withTrimmedTop (4);
        const int bh = 26, by = st.getCentreY() - bh / 2;
        int x = 130;
        auto put = [&] (juce::Component& q, int w) { q.setBounds (x, by, w, bh); x += w + 2; };
        put (inspPrev, 22); x += 118; put (inspNext, 22); x += 8;
        for (int r = 0; r < bd::numRows; ++r)
            for (auto* b : { diceB[r], clrB[r], swB[r], revB[r] })
            {
                const int k = b == diceB[r] ? 0 : b == clrB[r] ? 1 : b == swB[r] ? 2 : 3;
                b->setBounds (r == insp ? juce::Rectangle<int> (x + k * 30, by, 28, bh) : juce::Rectangle<int>());
            }
        x += 4 * 30 + 10;
        put (toneBtn, 52); put (fxBtn, 40); x += 8;
        {
            const int kh = st.getHeight() - 6;
            noteK.setBounds (padView ? juce::Rectangle<int>() : juce::Rectangle<int> (x, st.getY() + 3, kh, kh));
            noteArea = juce::Rectangle<int> (x, st.getY(), padView ? 0 : 150, st.getHeight());
            if (! padView) x += 150 + 6;
        }
        auto right = st.removeFromRight (186 + 120).withY (by).withHeight (bh);
        trackAudBtn.setBounds (right.removeFromLeft (118).reduced (1, 0));
        bandsBtn.setBounds (right.removeFromLeft (62).reduced (1, 0));
        swingBox.setBounds (right.reduced (1, 0));
        inspKnobs = juce::Rectangle<int> (x, st.getY(), juce::jmax (9, juce::jmin (9 * 78, st.getRight() - 8 - x)), st.getHeight());
    }
    for (int r = 0; r < bd::numRows; ++r)
    {
        const float tw = inspKnobs.getWidth() / 7.f, fw = inspKnobs.getWidth() / (float) numFxKnobs;
        const int ky = inspKnobs.getY() + 3, kh = inspKnobs.getHeight() - 6;   // the knob at the left of its place, its name and value beside it
        const int tk = juce::jmin (kh, (int) (tw * 0.46f)), fk = juce::jmin (kh, (int) (fw * 0.46f));
        // (zero size folds a knob away and keeps the TONE / FX bank's visibility as it is)
        for (int k = 0; k < 7; ++k) knobs[r * 7 + k]->setBounds (r == insp ? juce::Rectangle<int> (inspKnobs.getX() + (int) (k * tw), ky, tk, kh) : juce::Rectangle<int>());
        for (int k = 0; k < numFxKnobs; ++k) fxKnobs[r * numFxKnobs + k]->setBounds (r == insp ? juce::Rectangle<int> (inspKnobs.getX() + (int) (k * fw), ky, fk, kh) : juce::Rectangle<int>());
        playB[r]->setVisible (false); drags[r]->setVisible (false);
        auto rr = rowRect (r);
        const bool onp = onPage (r);
        muteB[r]->setBounds (onp ? juce::Rectangle<int> ((int) c.m, (int) rr.getY() + 2, 20, rowH - 4) : juce::Rectangle<int>());
        soloB[r]->setBounds (onp ? juce::Rectangle<int> ((int) c.s, (int) rr.getY() + 2, 20, rowH - 4) : juce::Rectangle<int>());
    }
    // pad view: the controls sit right of the 3 x 3 pads
    auto pr = padRect (2);
    auto side = juce::Rectangle<int> ((int) pr.getRight() + 24, headH + 30, (int) (c.grid + c.gridW - pr.getRight() - 28), 26);
    const int bw = juce::jmin (120, side.getWidth() / 2);
    auto r1 = side; recBtn.setBounds (r1.removeFromLeft (bw).reduced (2, 0)); learnBtn.setBounds (r1.removeFromLeft (bw).reduced (2, 0));
    auto r2 = side.translated (0, 32); nrBtn.setBounds (r2.removeFromLeft (bw).reduced (2, 0)); nrCombo.setBounds (r2.removeFromLeft (bw).reduced (2, 0));
    { auto r4 = side.translated (0, 96); padKeysBtn.setBounds (r4.removeFromLeft (bw).reduced (2, 0)); }
    { auto r5 = side.translated (0, 128); metroBtn.setBounds (r5.removeFromLeft (bw).reduced (2, 0)); sigBox.setBounds (r5.removeFromLeft (bw).reduced (2, 0)); }
    {
        // pad view: the bank tabs on the second line, over the pads
        auto tb = juce::Rectangle<int> ((int) c.grid, y2, juce::jmin ((int) c.gridW, 4 * 92), 22);
        const int w = tb.getWidth() / bd::numPadBanks;
        for (auto& bb : bankBtns) bb.setBounds (tb.removeFromLeft (w).reduced (1, 0));
    }
    auto r3 = side.translated (0, 64); fullBtn.setBounds (r3.removeFromLeft (bw).reduced (2, 0)); eraseBtn.setBounds (r3.removeFromLeft (bw).reduced (2, 0));
}

void KitPage::setView (bool pads)
{
    padView = pads;
    proc.apvts.state.setProperty ("kitPads" + juce::String (deck), pads, nullptr);
    for (auto* ctl : std::initializer_list<juce::Component*> { &recBtn, &nrBtn, &nrCombo, &fullBtn, &eraseBtn, &learnBtn, &padKeysBtn, &metroBtn, &sigBox }) ctl->setVisible (pads);
    for (auto& bb : bankBtns) bb.setVisible (pads);
    for (auto* ctl : std::initializer_list<juce::Component*> { &velBtn, &hitBtn, &pitchBtn, &selBtn, &copyBtn, &pasteBtn, &dupBtn, &prevBtn, &nextBtn, &followBtn, &zoomBtn })
        ctl->setVisible (! pads);
    stepsBtn.setToggleState (! pads, juce::dontSendNotification);
    padsBtn.setToggleState (pads, juce::dontSendNotification);
    repaint();
}

int KitPage::pageFirst() const
{
    // the view moves by HALF of itself (4 bars on screen: 2 bars at a time), never a whole page
    const int total = totalSteps();
    const int vs = vis(), half = juce::jmax (1, vs / 2);
    const int maxFirst = juce::jmax (0, ((total - vs + half - 1) / half) * half);
    auto& kit = proc.getKit (deck);
    const int g = rowPage();
    const int ps = kit.uiStepG[g].load();
    if (follow && ps >= 0 && kit.uiPatG[g].load() == kit.editPat.load() && juce::Time::getMillisecondCounter() > manualUntil && drag == Drag::none)
        return juce::jlimit (0, maxFirst, (ps / half) * half);
    return juce::jlimit (0, maxFirst, page * half);
}

int KitPage::stepAt (float x) const
{
    auto c = cols();
    return pageFirst() + (int) std::floor ((x - c.grid) / (c.gridW / (float) vis()));
}

void KitPage::setZoom (int steps)
{
    const int first = pageFirst();
    // steps = the 4/4 count (16 per bar), as saved: 1, 2, 4, 8 or 16 bars of the time signature on screen
    zoomBars = 1;
    while (zoomBars * bd::stepsPerBar < steps && zoomBars < 16) zoomBars *= 2;
    page = first / juce::jmax (1, vis() / 2);
    proc.apvts.state.setProperty ("kitZoom5_" + juce::String (deck), zoomBars * bd::stepsPerBar, nullptr);
    if (isShowing() && ui::prefs().zoomBars != zoomBars) { ui::prefs().zoomBars = zoomBars; ui::prefs().keep(); }
    const int bars = zoomBars;
    zoomBtn.setButtonText (juce::String (bars) + (bars == 1 ? " BAR" : " BARS"));
    repaint();
}

void KitPage::zoomAround (int bars, float x)
{
    bars = juce::jlimit (1, 16, bars);
    if (bars == zoomBars || padView) return;
    auto c = cols();
    const float fx = juce::jlimit (0.f, 1.f, (x - c.grid) / juce::jmax (1.f, c.gridW));
    const int under = juce::jlimit (0, juce::jmax (0, totalSteps() - 1), pageFirst() + (int) (fx * vis()));
    setZoom (bars * bd::stepsPerBar);
    // the step under the fingers stays on screen (the view still moves by halves of itself)
    const int vs = vis(), half = juce::jmax (1, vs / 2);
    const int maxFirst = juce::jmax (0, ((totalSteps() - vs + half - 1) / half) * half);
    page = juce::jlimit (0, maxFirst / half, (int) std::floor ((under - fx * vs) / (float) half + 0.5f));
    manualUntil = juce::Time::getMillisecondCounter() + 4000;
    repaint();
}

void KitPage::mouseMagnify (const juce::MouseEvent& ev, float scale)
{
    // trackpad pinch over the steps: fingers apart = zoom in (fewer bars, wider steps), together = zoom out
    if (padView || scale <= 0.f) return;
    const auto e = ev.getEventRelativeTo (this);
    if (e.position.y < headH) return;
    const auto now = juce::Time::getMillisecondCounter();
    if (now - pinchAt > 400) pinchAcc = 1.f;   // a new gesture
    pinchAt = now;
    pinchAcc *= scale;
    if (pinchAcc > 1.3f) { zoomAround (zoomBars / 2, e.position.x); pinchAcc = 1.f; }
    else if (pinchAcc < 0.77f) { zoomAround (zoomBars * 2, e.position.x); pinchAcc = 1.f; }
}

void KitPage::setFollow (bool on)
{
    page = pageFirst() / juce::jmax (1, vis() / 2);   // the view stays where it is
    follow = on;
    proc.apvts.state.setProperty ("kitFollow" + juce::String (deck), on, nullptr);
    followBtn.setToggleState (on, juce::dontSendNotification);
    repaint();
}

juce::Rectangle<float> KitPage::posStrip() const
{
    auto c = cols();
    return { c.grid, 49.f, c.gridW, 12.f };
}

void KitPage::stripJump (float x)
{
    // the place clicked in the strip goes to the middle of the view
    auto s = posStrip();
    const int total = totalSteps(), vs = vis(), half = juce::jmax (1, vs / 2);
    const int at = (int) (juce::jlimit (0.f, 1.f, (x - s.getX()) / juce::jmax (1.f, s.getWidth())) * total);
    const int maxFirst = juce::jmax (0, ((total - vs + half - 1) / half) * half);
    page = juce::jlimit (0, maxFirst / half, (int) std::round ((at - vs * 0.5) / half));
    manualUntil = juce::Time::getMillisecondCounter() + 4000;
    repaint();
}

void KitPage::pageBy (int delta)
{
    // delta = halves of the view (2 bars when 4 are on screen)
    const int vs = vis(), half = juce::jmax (1, vs / 2);
    const int maxFirst = juce::jmax (0, ((totalSteps() - vs + half - 1) / half) * half);
    page = juce::jlimit (0, maxFirst / half, pageFirst() / half + delta);
    manualUntil = juce::Time::getMillisecondCounter() + 4000;
    repaint();
}

void KitPage::setInsp (int r)
{
    r = juce::jlimit (0, bd::numRows - 1, r);
    if (r == insp) return;
    insp = r;
    proc.apvts.state.setProperty ("kitInsp" + juce::String (deck), r, nullptr);
    resized();
    repaint();
}

// the user's colours or rank order changed (here, on another deck, or a profile was loaded)
void KitPage::prefsChanged()
{
    prefsGen = ui::prefs().gen;
    for (int r = 0; r < bd::numRows; ++r)
    {
        for (int k = 0; k < 7; ++k) knobs[r * 7 + k]->setColour (juce::Slider::rotarySliderFillColourId, kitRowCol[r]);
        for (int k = 0; k < numFxKnobs; ++k) fxKnobs[r * numFxKnobs + k]->setColour (juce::Slider::rotarySliderFillColourId, kitRowCol[r]);
    }
    hasSel = false;
    resized();
    repaint();
}

void KitPage::scrollRowsTo (int top)
{
    top = juce::jlimit (0, bd::numRows - nVis, top);
    if (top == rowTop) return;
    rowTop = top;
    proc.apvts.state.setProperty ("kitRowTop" + juce::String (deck), top, nullptr);
    resized();
    repaint();
}

juce::Rectangle<float> KitPage::rowBar() const
{
    return { 0.f, (float) headH + 2.f, 4.f, (float) (nVis * rowH) - 4.f };
}

int KitPage::rowAt (float y) const
{
    if (y < headH) return -1;
    const int q = pageR0() + (int) std::floor ((y - headH) / (float) rowH);
    return q < pageR1() ? ui::prefs().order[q] : -1;
}

int KitPage::hoverRow() const
{
    const auto p = getMouseXYRelative();
    if (! isMouseOver (true) || p.y < headH) return -1;
    return rowAt ((float) p.y);
}

void KitPage::playRow (int r)
{
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    if (k == nullptr || k->rows[r].empty()) return;
    proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, r * 256 + juce::jlimit (0, (int) k->rows[r].size() - 1, kit.rs[r].sel.load()));
}

void KitPage::audition (int row, int hit, int semis)
{
    if (auditionOn() && proc.getKit (deck).uiStep.load() < 0) proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, row * 256 + hit, (double) semis);
}

juce::String KitPage::semisInfo (int r, int st) const
{
    auto& kit = proc.getKit (deck);
    const int p = kit.editPat.load(), v = kit.semisAt (p, r, st), h = kit.hitAt (p, r, st);
    juce::String t = "PITCH " + signedNum (v);
    if (auto k = kit.getKitForGui(); k != nullptr && h > 0 && bd::isTonalRow (r) && ! k->rows[r].empty())   // the note you hear
        if (const float hz = k->rows[r][(size_t) (h - 1) % k->rows[r].size()].hz; hz > 0.f)
            t << " = " << bd::noteName (hz * std::pow (2.f, (v + kit.rs[r].pitch.load()) / 12.f));
    return t;
}

bool KitPage::noteValid() const
{
    auto& kt = proc.getKit (deck);
    return noteR >= 0 && noteR < bd::numRows && noteSt >= 0 && noteSt < totalSteps() && notePat == kt.editPat.load()
           && kt.hitAt (notePat, noteR, noteSt) > 0;
}

void KitPage::setNote (int r, int st)
{
    auto& kt = proc.getKit (deck);
    noteR = r; noteSt = st; notePat = kt.editPat.load();
    noteK.setValue (noteValid() ? kt.semisAt (notePat, r, st) : 0, juce::dontSendNotification);
    noteK.setEnabled (noteValid());
    repaint();
}

void KitPage::nudgeSemis (int r, int st, int delta)
{
    auto& kit = proc.getKit (deck);
    const int p = kit.editPat.load();
    if (inBox (r, st))
    {
        for (int q = selR0; q <= selR1; ++q)
            for (int s2 = selS0; s2 <= selS1; ++s2)
                if (kit.hitAt (p, rankAt (q), s2) > 0) kit.setSemis (p, rankAt (q), s2, kit.semisAt (p, rankAt (q), s2) + delta);
    }
    else if (kit.hitAt (p, r, st) > 0) kit.setSemis (p, r, st, kit.semisAt (p, r, st) + delta);
    if (const int h = kit.hitAt (p, r, st); h > 0)
    {
        cellR = r; cellSt = st;
        dragInfo = semisInfo (r, st);
        audition (r, h - 1, kit.semisAt (p, r, st));
        setNote (r, st);
    }
    repaint();
}

void KitPage::setSemisFor (int r, int st, int semis)
{
    auto& kit = proc.getKit (deck);
    const int p = kit.editPat.load();
    if (inBox (r, st))
    {
        for (int q = selR0; q <= selR1; ++q)
            for (int s2 = selS0; s2 <= selS1; ++s2) if (kit.hitAt (p, rankAt (q), s2) > 0) kit.setSemis (p, rankAt (q), s2, semis);
    }
    else if (kit.hitAt (p, r, st) > 0) kit.setSemis (p, r, st, semis);
    if (const int h = kit.hitAt (p, r, st); h > 0) { audition (r, h - 1, semis); setNote (r, st); }
    repaint();
}

bool KitPage::litUnderMouse (int& r, int& st) const
{
    const auto m = getMouseXYRelative().toFloat();
    const auto c = cols();
    r = hoverRow();
    if (r < 0 || m.x < c.grid || m.x >= c.grid + c.gridW) return false;
    st = stepAt (m.x);
    return st >= 0 && st < totalSteps() && proc.getKit (deck).hitAt (proc.getKit (deck).editPat.load(), r, st) > 0;
}

void KitPage::setSel (int row, int sel, bool doAudition)
{
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    if (k == nullptr || k->rows[row].empty()) return;
    const int n = (int) k->rows[row].size();
    sel = ((sel % n) + n) % n;
    kit.rs[row].sel.store (sel);
    setInsp (row);
    if (doAudition) proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, row * 256 + sel);
    repaint();
}

// arrows / scroll with a selection: every lit step of this row inside the box moves to the next / previous hit
void KitPage::nudgeHits (int row, int delta)
{
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    if (k == nullptr || k->rows[row].empty()) return;
    const int nh = (int) k->rows[row].size(), p = kit.editPat.load();
    int first = -1, firstSemis = 0;
    for (int st = selS0; st <= selS1; ++st)
        if (const int h = kit.hitAt (p, row, st); h > 0)
        {
            const int nhit = (((h - 1 + delta) % nh) + nh) % nh;
            kit.setStep (p, row, st, nhit + 1, kit.rawAt (p, row, st));
            if (first < 0) { first = nhit; firstSemis = kit.semisAt (p, row, st); }
        }
    if (first >= 0) audition (row, first, firstSemis);
    repaint();
}

void KitPage::padKey (int pad, bool down)
{
    if (down) { padSel = pad; proc.sendCommand (MeltdeckProcessor::CmdType::KitPad, deck, slotOf (pad) * 256 + bd::defVel); }
    else proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, deck, slotOf (pad));
}

juce::String KitPage::bankLabel (int b) const
{
    const auto& n = proc.getKit (deck).bankName[juce::jlimit (0, bd::numPadBanks - 1, b)];
    return n.isEmpty() ? juce::String (b + 1) : n;
}

void KitPage::renameBank (int b)
{
    auto* w = new juce::AlertWindow ("Rename pad bank " + juce::String (b + 1), "A short name for this tab (empty = " + juce::String (b + 1) + ").", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.getKit (deck).bankName[b], {});
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<KitPage> (this), w, b] (int r)
    {
        if (safe != nullptr && r == 1)
        {
            safe->proc.getKit (safe->deck).bankName[b] = w->getTextEditorContents ("name").trim().removeCharacters ("|").substring (0, 14);
            safe->bankBtns[b].setButtonText (safe->bankLabel (b));
            safe->repaint();
        }
    }), true);
}

void KitPage::setPadBank (int b)
{
    b = juce::jlimit (0, bd::numPadBanks - 1, b);
    proc.getKit (deck).padBank.store (b);
    for (int i = 0; i < bd::numPadBanks; ++i) bankBtns[i].setToggleState (i == b, juce::dontSendNotification);
    repaint();
}

// a slice dropped on a pad: the pad plays that rank's slice from now on
void KitPage::itemDropped (const SourceDetails& d)
{
    dropHover = false;
    juce::StringArray f; f.addTokens (d.description.toString(), ":", {});
    if (f.size() < 3 || ! padView) { repaint(); return; }
    for (int pd = 0; pd < bd::numPads; ++pd)
        if (padRect (pd).contains (d.localPosition.toFloat()))
        {
            auto& kit = proc.getKit (deck);
            kit.padRow[slotOf (pd)].store (juce::jlimit (0, bd::numRows - 1, f[1].getIntValue()));
            kit.padHit[slotOf (pd)].store (juce::jmax (0, f[2].getIntValue()));
            padSel = pd;
            proc.sendCommand (MeltdeckProcessor::CmdType::KitPad, deck, slotOf (pd) * 256 + bd::defVel);   // hear it
            proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, deck, slotOf (pd));
            break;
        }
    repaint();
}

// right-click a step: split it into two 1/32 notes (tighter rolls), or split every lit step of the rank
void KitPage::stepMenu (int r, int st)
{
    auto& kit = proc.getKit (deck);
    const int ep = kit.editPat.load();
    const bool lit = kit.hitAt (ep, r, st) > 0, split = kit.splitAt (ep, r, st);
    int lits = 0, splits = 0;
    for (int s = 0; s < totalSteps(); ++s) if (kit.hitAt (ep, r, s) > 0) { ++lits; if (kit.splitAt (ep, r, s)) ++splits; }
    juce::PopupMenu m;
    const juce::String rn = juce::String (bd::rowNames[r]);
    m.addSectionHeader (rn + "  step " + juce::String (st + 1));
    m.addItem (1, split ? "Join this step (one 1/16)" : (lit ? "Split this step into 2 x 1/32" : "Add a split step here (2 x 1/32)"), true);
    m.addItem (2, "Split the whole " + rn.toLowerCase() + " rank (every lit step: 2 x 1/32)", lits > splits);
    m.addItem (3, "Join the whole " + rn.toLowerCase() + " rank (back to 1/16)", splits > 0);
    if (lit)
    {
        // pitch: this step, or the whole box when the step is in it
        const int cur = kit.semisAt (ep, r, st);
        juce::PopupMenu pm;
        for (int v : { 24, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, -1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12, -24 })
            pm.addItem (200 + v, v == 0 ? juce::String ("0  (as cut)") : signedNum (v) + (std::abs (v) == 12 ? "  (octave)" : std::abs (v) == 7 ? "  (fifth)" : ""), true, v == cur);
        m.addSeparator();
        m.addSubMenu (juce::String (inBox (r, st) ? "Pitch of the steps in the box" : "Pitch of this step") + " (" + signedNum (cur) + ")", pm);
        m.addItem (5, "Give every step that plays slice " + juce::String (kit.hitAt (ep, r, st)) + " this pitch (" + signedNum (cur) + ")");
        // SLICE EDIT for the slice this note plays
        if (auto kd = kit.getKitForGui(); kd != nullptr)
            if (const int h = kit.hitAt (ep, r, st) - 1; h >= 0 && h < (int) kd->rows[r].size())
            {
                m.addSeparator();
                m.addItem (7, "Edit slice " + juce::String (h + 1) + " " + kd->rows[r][(size_t) h].name + " (start, length, frequencies)...");
            }
    }
    int pitched = 0;
    for (int s = 0; s < totalSteps(); ++s) pitched += kit.hitAt (ep, r, s) > 0 && kit.semisAt (ep, r, s) != 0 ? 1 : 0;
    if (pitched > 0) m.addItem (6, "All " + rn.toLowerCase() + " steps back to pitch 0");
    m.addSeparator();
    if (lit) m.addItem (4, "Clear this step");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cellRect (r, st - pageFirst()).toNearestInt())),
                     [safe = juce::Component::SafePointer<KitPage> (this), r, st] (int res)
                     {
                         if (safe == nullptr || res <= 0) return;
                         auto& k = safe->proc.getKit (safe->deck);
                         const int p = k.editPat.load();
                         if (res == 7)
                         {
                             // the note's slice in SLICE EDIT (as the slice name's menu opens it), by the note
                             const int h = k.hitAt (p, r, st) - 1;
                             auto kd = k.getKitForGui();
                             if (h < 0 || kd == nullptr || h >= (int) kd->rows[r].size()) return;
                             auto* kp = safe.getComponent();
                             const int d = kp->deck;
                             auto panel = std::make_unique<SliceStartPanel> (kp->proc, d, r, h, kitRowCol[r],
                                 [kp, d, r, h] { if (kp != nullptr) kp->proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, d, r * 256 + h); });
                             auto area = kp->localAreaToGlobal (kp->cellRect (r, st - kp->pageFirst()).toNearestInt());
                             juce::CallOutBox::launchAsynchronously (std::move (panel), area, nullptr);
                             return;
                         }
                         if (res == 1)
                         {
                             if (k.hitAt (p, r, st) <= 0) k.setStep (p, r, st, k.rs[r].sel.load() + 1, bd::defVel);
                             k.setSplit (p, r, st, ! k.splitAt (p, r, st));
                         }
                         else if (res == 2 || res == 3)
                             for (int s2 = 0; s2 < safe->totalSteps(); ++s2) { if (k.hitAt (p, r, s2) > 0) k.setSplit (p, r, s2, res == 2); }
                         else if (res == 4) k.setStep (p, r, st, 0);
                         else if (res == 5)
                         {
                             const int h = k.hitAt (p, r, st), v = k.semisAt (p, r, st);
                             for (int s2 = 0; s2 < safe->totalSteps(); ++s2) if (h > 0 && k.hitAt (p, r, s2) == h) k.setSemis (p, r, s2, v);
                         }
                         else if (res == 6) for (int s2 = 0; s2 < safe->totalSteps(); ++s2) k.setSemis (p, r, s2, 0);
                         else if (res >= 200 - 24 && res <= 200 + 24) safe->setSemisFor (r, st, res - 200);
                         safe->repaint();
                     });
}

void KitPage::patternMenu (int p)
{
    auto& kit = proc.getKit (deck);
    const juce::String nm = juce::String::charToString ((juce::juce_wchar) ('A' + p));
    juce::PopupMenu m, copyTo, reps;
    m.addSectionHeader ("PATTERN " + nm);
    for (int q = 0; q < bd::numPats; ++q)
        if (q != p) copyTo.addItem (10 + q, juce::String::charToString ((juce::juce_wchar) ('A' + q)));
    m.addSubMenu ("Copy " + nm + " to", copyTo);
    m.addItem (2, "Clear " + nm);
    m.addSeparator();
    m.addItem (3, "Cue " + nm + " for DRUMS only (SUB BASS - CYMBAL)");
    m.addItem (4, "Cue " + nm + " for MUSIC only (MELODY - BREAK)");
    for (int n = 0; n <= 8; ++n) reps.addItem (100 + n, n == 0 ? juce::String ("Skip (0)") : juce::String::charToString (0xd7) + juce::String (n), true, kit.reps[p].load() == n);
    reps.addItem (116, juce::String::charToString (0xd7) + "16", true, kit.reps[p].load() == 16);
    m.addSubMenu ("Chain: plays " + nm, reps);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (patRect (p).toNearestInt())),
                     [safe = juce::Component::SafePointer<KitPage> (this), p] (int res)
                     {
                         if (safe == nullptr || res <= 0) return;
                         auto& k = safe->proc.getKit (safe->deck);
                         if ((res >= 10 && res < 10 + bd::numPats) || res == 2) safe->proc.backup (res == 2 ? "before clear pattern" : "before copy pattern");
                         if (res >= 10 && res < 10 + bd::numPats) k.copyPattern (p, res - 10);
                         else if (res == 2) k.clearPattern (p);
                         else if (res == 3 || res == 4)
                             k.selectPatternFor (res - 3, p, k.uiStepG[0].load() >= 0 || k.uiStepG[1].load() >= 0);
                         else if (res >= 100) k.reps[p].store (res - 100);
                         safe->repaint();
                     });
}

juce::Path KitPage::whipPath (juce::Point<float> a, juce::Point<float> b)
{
    juce::Path p;
    const float bulge = juce::jlimit (6.f, 11.f, std::abs (b.y - a.y) * 0.12f + 5.f);
    p.startNewSubPath (a);
    p.cubicTo (a.x - bulge, a.y, b.x - bulge, b.y, b.x, b.y);
    return p;
}

int KitPage::whipAt (juce::Point<float> pt) const
{
    // the ducked rank whose whip runs within a few pixels of pt (-1 = none)
    auto& kit = proc.getKit (deck);
    for (int r = 0; r < bd::numRows; ++r)
        if (const int ds = kit.rs[r].duckSrc.load(); ds >= 0 && ds < bd::numRows && ds != r)
        {
            juce::Point<float> near;
            whipPath (whipEnd (r), whipEnd (ds)).getNearestPoint (pt, near);
            if (near.getDistanceFrom (pt) < 5.f && pt.getDistanceFrom (whipEnd (r)) > 6.f) return r;
        }
    return -1;
}

juce::Point<float> KitPage::whipEnd (int r) const
{
    auto c = cols();
    auto rr = rowRect (r);
    return { c.dk + 10.f, rr.getCentreY() };
}

void KitPage::duckMenu (int r)
{
    auto& q = proc.getKit (deck).rs[r];
    const int ds = q.duckSrc.load();
    juce::PopupMenu m;
    m.addSectionHeader ("DUCK  " + juce::String (bd::rowNames[r]) + (ds >= 0 ? juce::String (" UNDER ") + bd::rowNames[ds] : juce::String (": OFF")));
    // both pages: a MUSIC rank can duck under a DRUMS rank (and back) without seeing it
    juce::PopupMenu src, allMusic, allDrums;
    for (int g = 0; g < bd::numGroups; ++g)
    {
        src.addSectionHeader (g == 0 ? "DRUMS" : "MUSIC");
        for (int s = 0; s < bd::numRows; ++s)
            if (bd::groupOf (s) == g && s != r) src.addItem (100 + s, bd::rowNames[s], true, ds == s);
    }
    for (int s = 0; s < bd::numRows; ++s)
        (bd::groupOf (s) == 0 ? allMusic : allDrums).addItem ((bd::groupOf (s) == 0 ? 200 : 300) + s, bd::rowNames[s]);
    m.addSubMenu ("Duck under", src);
    m.addItem (1, "Off (no duck)", ds >= 0, false);
    m.addSeparator();
    m.addSubMenu ("Every MUSIC rank ducks under", allMusic);
    m.addSubMenu ("Every DRUMS rank ducks under", allDrums);
    m.addItem (3, "Off for every rank");
    m.addSeparator();
    m.addItem (2, "Shape: depth, attack, hold, release, knee...");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [safe = juce::Component::SafePointer<KitPage> (this), r] (int id)
                     {
                         if (safe == nullptr) return;
                         auto& qq = safe->proc.getKit (safe->deck).rs[r];
                         auto& rs = safe->proc.getKit (safe->deck).rs;
                         if (id == 1) qq.duckSrc.store (-1);
                         else if (id == 2) { safe->showDuckShape (r); return; }
                         else if (id == 3) { for (auto& x : rs) x.duckSrc.store (-1); }
                         else if (id >= 200 && id < 400)
                         {
                             // every rank of one page ducks under one rank of the other page
                             const int s = id % 100, grp = id >= 300 ? 0 : 1;
                             for (int t = 0; t < bd::numRows; ++t) if (bd::groupOf (t) == grp && t != s) rs[t].duckSrc.store (s);
                         }
                         else if (id >= 100) qq.duckSrc.store (id - 100);
                         safe->repaint();
                     });
}

void KitPage::auditionPoke()
{
    if (! trackAudBtn.getToggleState()) return;
    auto& kt = proc.getKit (deck);
    if (kt.uiStep.load() >= 0) return;   // the kit is playing: you hear the change already
    const auto now = juce::Time::getMillisecondCounter();
    if (now - audLast < 140) return;     // while you drag: again every 140 ms
    audLast = now;
    auto k = kt.getKitForGui();
    if (k == nullptr || insp < 0 || insp >= bd::numRows || k->rows[insp].empty()) return;
    // the note you picked (on this rank), else the rank's own slice
    const int p = kt.editPat.load();
    int hit = juce::jlimit (0, (int) k->rows[insp].size() - 1, kt.rs[insp].sel.load()), semis = 0;
    if (noteValid() && noteR == insp && kt.hitAt (p, noteR, noteSt) > 0) { hit = kt.hitAt (p, noteR, noteSt) - 1; semis = kt.semisAt (p, noteR, noteSt); }
    proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, insp * 256 + hit, (double) semis);
}

void KitPage::showDuckShape (int r)
{
    auto& q = proc.getKit (deck).rs[r];
    auto row = [] (const char* name, std::atomic<float>& a, std::function<juce::String (float)> fmt) -> DuckPanel::Row
    { return { name, [&a] { return a.load(); }, [&a] (float v) { a.store (v); }, [&a, fmt] { return fmt (a.load()); } }; };
    auto ms = [] (double v) { return juce::String (v, v < 10.0 ? 1 : 0) + " ms"; };
    std::vector<DuckPanel::Row> rows {
        row ("DEPTH", q.duckAmt, [] (float v) { return juce::String (juce::roundToInt (v * 100.f)) + "%"; }),
        row ("ATTACK", q.duckAtk, [ms] (float v) { return ms (bd::duckAtkMs (v)); }),
        row ("HOLD", q.duckHold, [ms] (float v) { return ms (bd::duckHoldMs (v)); }),
        row ("RELEASE", q.duckRel, [ms] (float v) { return ms (bd::duckRelMs (v)); }),
        row ("KNEE", q.duckKnee, [] (float v) { return v < 0.02f ? juce::String ("HARD") : juce::String (juce::roundToInt (v * 100.f)) + "% SOFT"; }) };
    auto shape = [&q] { return DuckPanel::Shape { q.duckAmt.load(), (float) bd::duckAtkMs (q.duckAtk.load()), (float) bd::duckHoldMs (q.duckHold.load()),
                                                  (float) bd::duckRelMs (q.duckRel.load()), q.duckKnee.load() }; };
    const int ds = q.duckSrc.load();
    auto panel = std::make_unique<DuckPanel> (juce::String ("DUCK  ") + bd::rowNames[r] + (ds >= 0 ? juce::String (" UNDER ") + bd::rowNames[ds] : juce::String (" (OFF)")),
                                              std::move (rows), shape, kitRowCol[r]);
    auto area = localAreaToGlobal (juce::Rectangle<float> (cols().dk - 4.f, rowRect (r).getY(), 28.f, (float) rowH).toNearestInt());
    juce::CallOutBox::launchAsynchronously (guardedPopup (std::move (panel)), area, nullptr);
}

//==============================================================================
SliceStartPanel::SliceStartPanel (MeltdeckProcessor& p, int d, int r, int h, juce::Colour c, std::function<void()> hr)
    : proc (p), deck (d), row (r), hit (h), col (c), hear (std::move (hr))
{
    setSize (860, 392);
    // HEAR plays the slice shown now (the editor can move to other slices)
    hear = [this] { proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, row * 256 + hit); };
    for (auto* b : { &b10L, &b1L, &b1R, &b10R, &snapBtn, &hearBtn, &resetBtn, &bandOffBtn, &setStartBtn, &setEndBtn }) addAndMakeVisible (b);
    // the title's arrows: the slice before / after in this rank, the rank above / below (ranks with slices only)
    prevSliceBtn.setButtonText (juce::CharPointer_UTF8 ("\xe2\x97\x80"));
    nextSliceBtn.setButtonText (juce::CharPointer_UTF8 ("\xe2\x96\xb6"));
    prevRankBtn.setButtonText (juce::CharPointer_UTF8 ("\xe2\x96\xb2"));
    nextRankBtn.setButtonText (juce::CharPointer_UTF8 ("\xe2\x96\xbc"));
    prevSliceBtn.setTooltip ("The slice before, in this rank (left arrow key)");
    nextSliceBtn.setTooltip ("The slice after, in this rank (right arrow key)");
    prevRankBtn.setTooltip ("The rank above (up arrow key)");
    nextRankBtn.setTooltip ("The rank below (down arrow key)");
    prevSliceBtn.onClick = [this] { stepSlice (-1); };
    nextSliceBtn.onClick = [this] { stepSlice (1); };
    prevRankBtn.onClick = [this] { stepRank (-1); };
    nextRankBtn.onClick = [this] { stepRank (1); };
    for (auto* b : { &prevSliceBtn, &nextSliceBtn, &prevRankBtn, &nextRankBtn }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    setWantsKeyboardFocus (true);
    auto sr = [this] { auto k = proc.getKit (deck).getKitForGui(); return k != nullptr ? k->src->sampleRate : 44100.0; };
    // the nudges move the START (the end stays), or the END with SET END lit
    auto ms = [this, sr] (double m)
    {
        if (auto* x = hitNow())
        {
            const double end = x->start + x->len, d = m * 0.001 * sr();
            if (setMode == 2) apply (x->start, x->len + d, true);
            else apply (x->start + d, end - (x->start + d), true);
        }
    };
    // SET START / SET END: lit = the next clicks in the view put that marker there (click it again: off)
    setStartBtn.setClickingTogglesState (true);
    setEndBtn.setClickingTogglesState (true);
    setStartBtn.setColour (juce::TextButton::buttonOnColourId, ck::lime);
    setStartBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setEndBtn.setColour (juce::TextButton::buttonOnColourId, ck::orange);
    setEndBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setStartBtn.setTooltip ("SET START: lit = click in the view to put the START (green) there; the nudges move the start. Click again: off");
    setEndBtn.setTooltip ("SET END: lit = click in the view to put the END (orange) there; the nudges move the end. Click again: off");
    setStartBtn.onClick = [this] { setMode = setStartBtn.getToggleState() ? 1 : 0; setEndBtn.setToggleState (false, juce::dontSendNotification); repaint(); };
    setEndBtn.onClick = [this] { setMode = setEndBtn.getToggleState() ? 2 : 0; setStartBtn.setToggleState (false, juce::dontSendNotification); repaint(); };
    // with QUANTIZE on, the two outer nudges move by one grid step
    auto step = [this, ms] (int dir)
    {
        auto* x = hitNow();
        if (x == nullptr) return;
        if (proc.sliceQuant() == 0) { ms (10.0 * dir); return; }
        const double end = x->start + x->len;
        if (setMode == 2) { const double e = onGrid (end, false, dir); if (e > x->start + 64.0) apply (x->start, e - x->start, true); }
        else { const double a = onGrid (x->start, false, dir); if (a >= 0.0 && a < end - 64.0) apply (a, end - a, true); }
    };
    b10L.onClick = [step] { step (-1); };
    b1L.onClick = [ms] { ms (-1.0); };
    b1R.onClick = [ms] { ms (1.0); };
    b10R.onClick = [step] { step (1); };
    for (auto* b : { &quantBtn, &toGridBtn }) addAndMakeVisible (b);
    quantBtn.setClickingTogglesState (true);
    quantBtn.setColour (juce::TextButton::buttonOnColourId, ck::phos);
    quantBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    quantBtn.setTooltip ("QUANTIZE: lit = the START, the END and the LENGTH snap to the track's beat grid, so slices stay on the beat. Hold Alt while you drag = free. Right-click: the step (1/4 to 1/32), and put a whole rank on the grid");
    quantBtn.onClick = [this] { proc.apvts.state.setProperty ("sliceQOn", quantBtn.getToggleState(), nullptr); syncQuant(); };
    rclick::setMenu (quantBtn, [this] { quantMenu(); });
    toGridBtn.setTooltip ("Put this slice on the beat grid now: its START and END move to the nearest grid lines. BACK TO CUT undoes it");
    toGridBtn.onClick = [this] { if (proc.sliceToGrid (deck, row, hit)) { syncKnobs(); if (hear) hear(); repaint(); } };
    syncQuant();
    hearBtn.onClick = [this] { if (hear) hear(); };
    resetBtn.setTooltip ("Start and length back to the cut (the band stays)");
    resetBtn.onClick = [this] { if (auto* x = hitNow()) { proc.setSliceEdit (deck, row, hit, -1.0, -1.0, x->bandC, x->bandW); syncKnobs(); centre(); if (hear) hear(); repaint(); } };
    bandOffBtn.setTooltip ("The slice plays through its rank's band again (no band of its own)");
    bandOffBtn.onClick = [this] { if (auto* x = hitNow()) { proc.setSliceEdit (deck, row, hit, x->start, x->len, 0.f, x->bandW); syncKnobs(); refilterDue = juce::Time::getMillisecondCounter() + 60; repaint(); } };
    snapBtn.setTooltip ("Move the start to the nearest hit (attack) in the track; the end stays");
    snapBtn.onClick = [this]
    {
        auto k = proc.getKit (deck).getKitForGui();
        if (auto* x = hitNow(); x != nullptr && k != nullptr)
            if (const double o = k->src->nearestOnset (x->start); o > -1.0e17) { const double end = x->start + x->len; apply (o, end - o, true); }
    };
    // wheels (each one takes a typed value too)
    auto setup = [this] (Knob& k, const juce::String& name, const juce::String& tip)
    {
        addAndMakeVisible (k);
        k.popupName = name;
        k.setTooltip (tip);
        k.setColour (juce::Slider::rotarySliderFillColourId, col);
        k.setVelocityBasedMode (false);
    };
    setup (zoomK, "ZOOM", "ZOOM: how much of the track the view shows (10 ms .. the whole track). The mouse wheel over the view zooms too");
    zoomK.setRange (0.0, 1.0);
    zoomK.textFromValueFunction = [sr, this] (double v) { auto* x = hitNow(); juce::ignoreUnused (x); const double s = 0.01 * std::pow (3000.0, v); return s < 1.0 ? juce::String (juce::roundToInt (s * 1000.0)) + " ms" : juce::String (s, 1) + " s"; };
    zoomK.valueFromTextFunction = [] (const juce::String& t)   // "250 ms", "4.5 s", "4.5" (seconds)
    {
        const auto u = t.toUpperCase();
        double s = u.retainCharacters ("0123456789.").getDoubleValue();
        if (u.contains ("MS")) s *= 0.001;
        return std::log (juce::jlimit (0.01, 30.0, s) / 0.01) / std::log (3000.0);
    };
    zoomK.onValueChange = [this, sr]
    {
        if (syncing) return;
        auto* x = hitNow();
        if (x == nullptr) return;
        const double nl = 0.01 * std::pow (3000.0, zoomK.getValue()) * sr(), mid = x->start + juce::jmin (x->len, nl) * 0.4;
        vLen = nl; v0 = mid - vLen * 0.4;
        repaint();
    };
    setup (centreK, "CENTRE", "CENTRE: the middle of the frequencies this slice plays (like a wavetable position). The view shows the sound there");
    centreK.setRange (30.0, 16000.0);
    centreK.setSkewFactorFromMidPoint (700.0);
    centreK.textFromValueFunction = [] (double v) { return v >= 1000.0 ? juce::String (v / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; };
    centreK.valueFromTextFunction = [] (const juce::String& t) { const auto u = t.toUpperCase(); double v = u.retainCharacters ("0123456789.").getDoubleValue(); if (u.contains ("K")) v *= 1000.0; return v; };
    centreK.onValueChange = [this] { if (! syncing) applyBand(); };
    setup (radiusK, "RADIUS", "RADIUS: how far above and below the centre the slice reaches, in octaves (wider = more of the sound). RANK BAND = no band of its own");
    radiusK.setRange (0.1, 6.0);
    radiusK.setSkewFactorFromMidPoint (1.5);
    radiusK.textFromValueFunction = [] (double v) { return juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (v, 2) + " oct"; };
    radiusK.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("0123456789.").getDoubleValue(); };
    radiusK.onValueChange = [this] { if (! syncing) applyBand(); };
    setup (lenK, "LENGTH", "LENGTH: how long the slice is (the start stays). Drag the orange end line in the view too");
    lenK.setRange (5.0, 8000.0);
    lenK.setSkewFactorFromMidPoint (300.0);
    lenK.textFromValueFunction = [] (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0, 2) + " s"; };
    lenK.valueFromTextFunction = [] (const juce::String& t) { const auto u = t.toUpperCase(); double v = u.retainCharacters ("0123456789.").getDoubleValue(); if (u.contains ("S") && ! u.contains ("MS")) v *= 1000.0; return v; };
    lenK.onValueChange = [this, sr] { if (syncing) return; if (auto* x = hitNow()) { double e = onGrid (x->start + lenK.getValue() * 0.001 * sr(), false); if (e <= x->start + 64.0) e = onGrid (x->start + 64.0, false, 1); apply (x->start, proc.sliceQuant() > 0 ? e - x->start : lenK.getValue() * 0.001 * sr(), false); } };
    static const char* stemNames[4] { "VOCALS", "DRUMS", "BASS", "MUSIC" };
    static const char* stemTips[4] { "VOCALS stem in this slice", "DRUMS stem in this slice",
                                     "BASS stem in this slice (the full-range bass: sub, body, growl and pluck)", "MUSIC stem in this slice (everything that is not vocals, drums or bass)" };
    for (int i = 0; i < 4; ++i)
    {
        auto& kn = stemK[i];
        setup (kn, stemNames[i], juce::String (stemTips[i]) + ". 0% = none, 100% = as in the track, up to 200%. The band (CENTRE / RADIUS) filters the mix. Double-click: back to where it started");
        kn.setRange (0.0, 2.0);
        kn.setSkewFactorFromMidPoint (0.6);
        kn.textFromValueFunction = [] (double v) { return v < 0.005 ? juce::String ("OFF") : juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        kn.valueFromTextFunction = [] (const juce::String& t) { const auto u = t.toUpperCase(); return u.contains ("OFF") ? 0.0 : u.retainCharacters ("0123456789.").getDoubleValue() / 100.0; };
        kn.onValueChange = [this] { if (! syncing) applyStems(); };
    }
    addAndMakeVisible (stemsOffBtn);
    addAndMakeVisible (takesBtn);
    takesBtn.setTooltip ("TAKE LANES: build this slice from takes of the track, stem by stem (needs stems)");
    takesBtn.onClick = [this]
    {
        auto panel = std::make_unique<TakeLanesPanel> (proc, deck, row, hit, col);
        juce::CallOutBox::launchAsynchronously (std::move (panel), takesBtn.getScreenBounds(), nullptr);
    };
    addChildComponent (stemsGetBtn);
    stemsGetBtn.setTooltip ("This track has no stems yet, so the STEMS knobs are off. Click to separate it into vocals, drums, bass and music. "
                            "Your slices stay where they are; when the stems are ready the knobs come on");
    stemsGetBtn.onClick = [this] { proc.requestStems (deck); stemsGetBtn.setEnabled (false); };
    stemsOffBtn.setTooltip ("The slice plays from its rank's own stem again (no stem mix of its own)");
    stemsOffBtn.onClick = [this] { proc.setSliceStems (deck, row, hit, nullptr); syncKnobs(); filtKeyHp = -9.f; refilterDue = juce::Time::getMillisecondCounter() + 60; if (hear) hear(); repaint(); };
    syncKnobs();
    centre();
    refilter();
    rclick::flag (*this);   // a right-click on the window itself comes to mouseDown (the title: the slice menu)
    rcGuard = std::make_unique<RightClickGuard> (*this);
    addAndMakeVisible (*rcGuard);
    startTimerHz (30);   // the playhead, and the filtered view after a band change
}

SliceStartPanel::~SliceStartPanel() { stopTimer(); }

double SliceStartPanel::playPos() const
{
    auto& kt = proc.getKit (deck);
    if (kt.uiRowHit[row].load() != hit) return -1.0;
    const double p = kt.uiRowPos[row].load();
    auto* x = hitNow();
    if (x == nullptr || p < 0.0) return -1.0;
    return p >= x->start - 64.0 && p <= x->start + x->len + 64.0 ? p : -1.0;   // inside this slice (a moved start shows at once)
}

const bd::Hit* SliceStartPanel::hitNow() const
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr || hit >= (int) k->rows[row].size()) return nullptr;
    return &k->rows[row][(size_t) hit];   // (the kit is kept alive by the player while this panel is open)
}

bd::RowBand SliceStartPanel::shownBand() const
{
    // what the slice plays through: its own band, else its rank's (with BANDS on), else everything
    auto* x = hitNow();
    if (x != nullptr && x->bandC > 0.f) return x->ownBand();
    auto& kit = proc.getKit (deck);
    if (kit.bands.load()) return bd::bandFor (row, kit.rs[row].bandRange.load());
    return { 0.f, 0.f };
}

void SliceStartPanel::syncKnobs()
{
    auto* x = hitNow();
    auto k = proc.getKit (deck).getKitForGui();
    if (x == nullptr || k == nullptr) return;
    syncing = true;
    const double sr = k->src->sampleRate;
    lenK.setValue (x->len / sr * 1000.0, juce::dontSendNotification);
    if (x->bandC > 0.f) { centreK.setValue (x->bandC, juce::dontSendNotification); radiusK.setValue (x->bandW, juce::dontSendNotification); }
    else
    {
        // no band of its own yet: the wheels start from the rank's band (its middle, and half its width)
        const auto b = shownBand();
        const double lo = b.hp > 0.f ? b.hp : 30.0, hi = b.lp > 0.f ? b.lp : 16000.0;
        centreK.setValue (std::sqrt (lo * hi), juce::dontSendNotification);
        radiusK.setValue (juce::jlimit (0.1, 6.0, 0.5 * std::log2 (hi / lo)), juce::dontSendNotification);
    }
    bandOffBtn.setEnabled (x->bandC > 0.f);
    {
        float g[4];
        if (x->mixed()) for (int i = 0; i < 4; ++i) g[i] = x->stemMix[i];
        else k->defaultMix (row, g);
        float d[4]; k->defaultMix (row, d);
        const bool can = k->canMix();
        for (int i = 0; i < 4; ++i)
        {
            stemK[i].setValue (g[i], juce::dontSendNotification);
            stemK[i].setDoubleClickReturnValue (true, d[i]);
            stemK[i].defaultValue = d[i];
            stemK[i].setEnabled (can);
            stemK[i].setAlpha (can ? 1.f : 0.3f);   // off: they look off
        }
        shownCan = can ? 1 : 0;
        stemsGetBtn.setVisible (! can);
        stemsOffBtn.setVisible (can);
        takesBtn.setVisible (can && (row == bd::fill || row == bd::brk || x->takes.on()));   // drum breaks (a slice that has takes keeps its button)
        stemsOffBtn.setEnabled (x->mixed());
        takesBtn.setEnabled (can);
        takesBtn.setButtonText (x->takes.on() ? "TAKES (" + juce::String ((int) x->takes.starts.size()) + ")" : juce::String ("TAKE LANES"));
    }
    syncing = false;
}

void SliceStartPanel::applyStems()
{
    float g[4];
    for (int i = 0; i < 4; ++i) g[i] = (float) stemK[i].getValue();
    if (! proc.setSliceStems (deck, row, hit, g)) return;
    stemsOffBtn.setEnabled (true);
    filtKeyHp = -9.f;   // the view shows the new mix
    refilterDue = juce::Time::getMillisecondCounter() + 120;
    repaint();
}

void SliceStartPanel::centre()
{
    auto k = proc.getKit (deck).getKitForGui();
    auto* x = hitNow();
    if (k == nullptr || x == nullptr) return;
    const double sr = k->src->sampleRate;
    vLen = juce::jlimit (0.06 * sr, 8.0 * sr, juce::jmax (0.25 * sr, x->len * 1.6));
    v0 = x->start - vLen * 0.2;
    syncing = true;
    zoomK.setValue (std::log (vLen / sr / 0.01) / std::log (3000.0), juce::dontSendNotification);
    syncing = false;
}

double SliceStartPanel::xToPos (float x) const { auto v = view(); return v0 + (x - v.getX()) / v.getWidth() * vLen; }
float SliceStartPanel::posToX (double p) const { auto v = view(); return v.getX() + (float) ((p - v0) / vLen) * v.getWidth(); }

void SliceStartPanel::apply (double start, double len, bool hearIt)
{
    auto* x = hitNow();
    if (x == nullptr) return;
    proc.setSliceEdit (deck, row, hit, juce::jmax (0.0, start), len, x->bandC, x->bandW);
    syncKnobs();
    if (hearIt && hear) hear();
    repaint();
}

double SliceStartPanel::onGrid (double pos, bool free, int dir) const
{
    const int q = proc.sliceQuant();
    auto& d = proc.getDeck (deck);
    auto k = proc.getKit (deck).getKitForGui();
    if (q == 0 || free || k == nullptr || d.getSampleForGui() != k->src) return pos;
    const double b = d.gridBeatAt (pos) * q;
    const double n = dir == 0 ? std::round (b) : dir > 0 ? std::floor (b + 1.0e-3) + 1.0 : std::ceil (b - 1.0e-3) - 1.0;
    return juce::jlimit (0.0, (double) k->src->length(), d.gridPosAt (n / q));
}

void SliceStartPanel::syncQuant()
{
    const bool on = proc.sliceQuant() > 0;
    const juce::String st = "1/" + juce::String (4 * proc.sliceQuantStep());
    quantBtn.setToggleState (on, juce::dontSendNotification);
    quantBtn.setButtonText ("QUANTIZE " + st);
    b10L.setButtonText (on ? "< " + st : juce::String ("< 10ms"));
    b10R.setButtonText (on ? st + " >" : juce::String ("10ms >"));
    repaint();
}

void SliceStartPanel::quantMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("SLICE QUANTIZE");
    for (int q : { 1, 2, 4, 8 }) m.addItem (q, "Step 1/" + juce::String (4 * q), true, proc.sliceQuantStep() == q);
    m.addSeparator();
    m.addItem (20, "Put this slice on the grid now");
    m.addItem (21, juce::String ("Put every ") + bd::rowNames[row] + " slice on the grid now (a backup is made first)");
    juce::Component::SafePointer<SliceStartPanel> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe] (int res)
    {
        if (safe == nullptr || res <= 0) return;
        auto& p = *safe;
        if (res < 20) { p.proc.apvts.state.setProperty ("sliceQ", res, nullptr); p.proc.apvts.state.setProperty ("sliceQOn", true, nullptr); p.syncQuant(); return; }
        if (res == 20) { p.toGridBtn.onClick(); return; }
        auto k = p.proc.getKit (p.deck).getKitForGui();
        if (k == nullptr) return;
        p.proc.backup ("before quantize " + juce::String (bd::rowNames[p.row]));
        for (int i = 0; i < (int) k->rows[p.row].size(); ++i) p.proc.sliceToGrid (p.deck, p.row, i);
        p.syncKnobs(); p.repaint();
    });
}

void SliceStartPanel::applyBand()
{
    auto* x = hitNow();
    if (x == nullptr) return;
    proc.setSliceEdit (deck, row, hit, x->start, x->len, (float) centreK.getValue(), (float) radiusK.getValue());
    bandOffBtn.setEnabled (true);
    refilterDue = juce::Time::getMillisecondCounter() + 120;   // the filtered view follows a moment later (it filters the whole track)
    repaint();
}

void SliceStartPanel::timerCallback()
{
    // the stems: their progress on the button, and the knobs on as soon as they are here
    if (auto k = proc.getKit (deck).getKitForGui(); k != nullptr && (k->canMix() ? 1 : 0) != shownCan) syncKnobs();
    if (stemsGetBtn.isVisible())
    {
        auto& sep = proc.getStemSeparator();
        const int st = sep.getState (deck);
        auto s = proc.getDeck (deck).getSampleForGui();
        juce::String t = "SEPARATE STEMS";
        if (s != nullptr && s->hasStems) t = "STEMS " + juce::String (juce::roundToInt (s->stemProgress.load() * 100.f)) + "%...";
        else if (st == StemSeparator::queued) t = "WAITING...";
        else if (st == StemSeparator::running) t = "SEPARATING " + juce::String (juce::roundToInt (sep.getProgress (deck) * 100.f)) + "%";
        else if (st == StemSeparator::building) t = "BUILDING STEMS...";
        else if (st == StemSeparator::failed) t = "RETRY STEMS";
        const bool idle = t == "SEPARATE STEMS" || t == "RETRY STEMS";
        if (stemsGetBtn.getButtonText() != t) stemsGetBtn.setButtonText (t);
        if (stemsGetBtn.isEnabled() != idle) stemsGetBtn.setEnabled (idle);
    }
    if (refilterDue != 0 && juce::Time::getMillisecondCounter() >= refilterDue) { refilterDue = 0; refilter(); repaint(); }
    // the playhead: repaint while it moves, and once when it stops
    const double p = playPos();
    if (p != shownPlay) { shownPlay = p; repaint(); }
}

void SliceStartPanel::refilter()
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr) return;
    const auto b = shownBand();
    if (b.hp == filtKeyHp && b.lp == filtKeyLp && ! filt.empty()) return;
    filtKeyHp = b.hp; filtKeyLp = b.lp;
    const auto& buf = k->bufferFor (row);
    const int n = buf.getNumSamples(), nc = juce::jmax (1, buf.getNumChannels());
    filt.assign ((size_t) n, 0.f);
    const float* l = buf.getReadPointer (0);
    const float* r = buf.getReadPointer (juce::jmin (1, nc - 1));
    // a slice with its own stem mix: the view shows that mix around the slice
    const float* ml = nullptr; const float* mr = nullptr; int m0 = 0, m1 = 0;
    if (auto* x = hitNow(); x != nullptr && x->mixBuf != nullptr && x->mixBuf->getNumSamples() > 0)
    {
        ml = x->mixBuf->getReadPointer (0); mr = x->mixBuf->getReadPointer (juce::jmin (1, x->mixBuf->getNumChannels() - 1));
        m0 = (int) x->mixOff; m1 = juce::jmin (n, m0 + x->mixBuf->getNumSamples());
    }
    bd::Biquad hp[2], lp[2];
    const double fs = k->src->sampleRate;
    for (auto& f : hp) f.set (4, fs, juce::jmax (10.0, (double) b.hp), 0.707, 0.0);
    for (auto& f : lp) f.set (3, fs, juce::jmin (fs * 0.45, (double) (b.lp > 0.f ? b.lp : 20000.f)), 0.707, 0.0);
    for (int i = 0; i < n; ++i)
    {
        float x = ml != nullptr && i >= m0 && i < m1 ? 0.5f * (ml[i - m0] + mr[i - m0]) : 0.5f * (l[i] + r[i]);
        if (b.hp > 0.f) for (auto& f : hp) x = f.process (x, 0);
        if (b.lp > 0.f) for (auto& f : lp) x = f.process (x, 0);
        filt[(size_t) i] = x;
    }
    // the overview: min / max per column over the whole track
    const int cols = juce::jmax (64, (int) overview().getWidth());
    ovLo.assign ((size_t) cols, 0.f); ovHi.assign ((size_t) cols, 0.f);
    for (int c = 0; c < cols; ++c)
    {
        const int i0 = (int) ((juce::int64) c * n / cols), i1 = juce::jmax (i0 + 1, (int) ((juce::int64) (c + 1) * n / cols));
        float lo = 0.f, hi = 0.f;
        for (int i = i0; i < i1 && i < n; i += 4) { lo = juce::jmin (lo, filt[(size_t) i]); hi = juce::jmax (hi, filt[(size_t) i]); }
        ovLo[(size_t) c] = lo; ovHi[(size_t) c] = hi;
    }
}

void SliceStartPanel::goTo (int r, int h)
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr || r < 0 || r >= bd::numRows || h < 0 || h >= (int) k->rows[r].size()) return;
    row = r; hit = h;
    setMode = 0;
    setStartBtn.setToggleState (false, juce::dontSendNotification);
    setEndBtn.setToggleState (false, juce::dontSendNotification);
    dragging = 0;
    shownPlay = -2.0;
    filtKeyHp = filtKeyLp = -9.f;   // the band may differ: filter the view again
    syncKnobs();
    centre();
    refilter();
    if (hear) hear();
    repaint();
}

void SliceStartPanel::stepSlice (int dir)
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr) return;
    const int n = (int) k->rows[row].size();
    if (n > 0) goTo (row, ((hit + dir) % n + n) % n);
}

void SliceStartPanel::stepRank (int dir)
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr) return;
    for (int i = 1; i < bd::numRows; ++i)
    {
        const int r = ((row + dir * i) % bd::numRows + bd::numRows) % bd::numRows;
        if (! k->rows[r].empty())
        {
            // the rank's chosen slice, if it has one
            const int sel = proc.getKit (deck).rs[r].sel.load();
            goTo (r, sel >= 0 && sel < (int) k->rows[r].size() ? sel : 0);
            return;
        }
    }
}

//==============================================================================
// TAKE LANES
static juce::Colour takeCol (int t)
{
    static const juce::uint32 c[] { 0xff4fc3f7, 0xffffb74d, 0xffba68c8, 0xff81c784, 0xfff06292, 0xffffee58 };
    return juce::Colour (c[juce::jlimit (0, 5, t)]);
}
static const char* laneNames[bd::Takes::numLanes] { "VOCALS", "DRUMS", "BASS", "MUSIC" };

TakeLanesPanel::TakeLanesPanel (MeltdeckProcessor& p, int d, int r, int h, juce::Colour c)
    : proc (p), deck (d), row (r), hit (h), col (c)
{
    setSize (900, 520);
    refreshLoop();
    { auto k = proc.getKit (deck).getKitForGui(); can = isLoop() ? proc.loopStemsReady (deck) : k != nullptr && k->canMix(); }
    for (auto* b : { &addBtn, &cellsBtn, &hearBtn, &offBtn }) { addAndMakeVisible (b); b->setEnabled (can); }
    hearBtn.setEnabled (true);
    addBtn.setTooltip ("Add a take right after the last one (or click an empty place in the strip above)");
    cellsBtn.setTooltip ("How many cells each lane has: 4, 8, 16 or 32 (the picks are kept)");
    hearBtn.setTooltip ("Play the slice (the comp)");
    offBtn.setTooltip ("Takes off: the slice is its first take again");
    addBtn.onClick = [this] { addTakeAt (-1.0); };
    cellsBtn.onClick = [this] { const int n = cur().cells; setCells (n >= 32 ? 4 : n * 2); };
    if (isLoop())
    {
        hearBtn.setButtonText ("PLAY");
        hearBtn.setTooltip ("Play / stop the deck (with LOOP ON you hear the comp go round)");
        offBtn.setTooltip ("Takes off: the loop plays the track as it is");
    }
    hearBtn.onClick = [this] { if (isLoop()) { proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, deck); return; }  proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, row * 256 + hit); };
    offBtn.onClick = [this] { setTakes (nullptr); rebuild(); repaint(); };
    rebuild();
    rclick::flag (*this);
    rcGuard = std::make_unique<RightClickGuard> (*this);
    addAndMakeVisible (*rcGuard);
    startTimerHz (30);
}

TakeLanesPanel::~TakeLanesPanel() { stopTimer(); }

std::shared_ptr<SampleData> TakeLanesPanel::src() const
{
    if (isLoop()) return proc.getDeck (deck).getSampleForGui();
    auto k = proc.getKit (deck).getKitForGui();
    return k != nullptr ? k->src : nullptr;
}

const juce::AudioBuffer<float>& TakeLanesPanel::stemBuf (int lane) const
{
    static const juce::AudioBuffer<float> none;
    if (isLoop()) { auto s = src(); return s != nullptr && proc.loopStemsReady (deck) ? s->stems[(size_t) lane] : none; }   // (the deck keeps it alive)
    auto k = proc.getKit (deck).getKitForGui();
    return k != nullptr ? k->mixStem (lane) : none;
}

bool TakeLanesPanel::setTakes (const bd::Takes* t)
{
    if (! isLoop()) return proc.setSliceTakes (deck, row, hit, t);
    const bool ok = loopThere && proc.setLoopTakes (deck, loopHit.start, loopHit.len, t);
    refreshLoop();
    return ok;
}

void TakeLanesPanel::refreshLoop()
{
    if (! isLoop()) return;
    auto& d = proc.getDeck (deck);
    auto s = src();
    const double a = d.uiLoopStart.load(), n = d.uiLoopLen.load();
    loopThere = s != nullptr && proc.apvts.getRawParameterValue (Params::d (deck, "loop"))->load() > 0.5f && a >= 0.0 && n > 64.0;
    if (! loopThere) return;
    loopHit.start = a; loopHit.len = n; loopHit.name = "LOOP";
    auto* lt = proc.loopTakesAt (deck, a, n);
    loopHit.takes = lt != nullptr ? lt->takes : bd::Takes();
    for (int i = 0; i < Params::numStems; ++i)
        loopHit.stemMix[i] = proc.apvts.getRawParameterValue (Params::d (deck, Params::stemMuteIDs[i]))->load() > 0.5f ? 0.f
                           : proc.apvts.getRawParameterValue (Params::d (deck, Params::stemVolIDs[i]))->load();
}

const bd::Hit* TakeLanesPanel::hitNow() const
{
    if (isLoop()) return loopThere ? &loopHit : nullptr;
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr || hit >= (int) k->rows[row].size()) return nullptr;
    return &k->rows[row][(size_t) hit];
}

bd::Takes TakeLanesPanel::cur() const
{
    auto* x = hitNow();
    if (x == nullptr) return {};
    if (x->takes.on()) return x->takes;
    bd::Takes t;
    t.len = x->len;
    t.starts = { x->start };
    t.setCells (16);
    return t;
}

void TakeLanesPanel::commit (const bd::Takes& t)
{
    if (setTakes (&t)) rebuild();
    repaint();
}

bool TakeLanesPanel::addTakeAt (double start)
{
    auto sm = src();
    auto t = cur();
    if (! can || sm == nullptr || ! t.on() || (int) t.starts.size() >= bd::Takes::maxTakes) return false;
    const double total = (double) sm->length();
    if (start < 0.0) start = *std::max_element (t.starts.begin(), t.starts.end()) + t.len;
    start = juce::jlimit (0.0, juce::jmax (0.0, total - t.len), start);
    t.starts.push_back (start);
    commit (t);
    return true;
}

void TakeLanesPanel::pick (int take, int lane, int cell, bool allLanes, bool mute)
{
    auto t = cur();
    if (! can || take < 0 || take >= (int) t.starts.size() || cell < 0 || cell >= t.cells) return;
    for (int k = 0; k < bd::Takes::numLanes; ++k)
        if (allLanes || k == lane) t.pick[k][(size_t) cell] = (int8_t) (mute ? -1 : take);
    commit (t);
}

void TakeLanesPanel::setCells (int n)
{
    auto t = cur();
    if (! can) return;
    t.setCells (n);
    commit (t);
}

float TakeLanesPanel::laneH() const
{
    const int nt = juce::jmax (1, numTakes());
    return juce::jlimit (8.f, 22.f, (lanesArea().getHeight() - (nt - 1) * 6.f) / (float) (nt * bd::Takes::numLanes));
}

juce::Rectangle<float> TakeLanesPanel::laneRect (int take, int lane) const
{
    const auto a = lanesArea();
    const float lh = laneH();
    return { a.getX(), a.getY() + take * (lh * bd::Takes::numLanes + 6.f) + lane * lh, a.getWidth(), lh - 1.f };
}

int TakeLanesPanel::cellAt (float x) const
{
    const auto a = lanesArea();
    const int n = cur().cells;
    return juce::jlimit (0, n - 1, (int) ((x - a.getX()) / a.getWidth() * n));
}

double TakeLanesPanel::ovFrom() const
{
    auto t = cur();
    if (! t.on()) return 0.0;
    const double lo = *std::min_element (t.starts.begin(), t.starts.end()), hi = *std::max_element (t.starts.begin(), t.starts.end()) + t.len;
    const double span = juce::jmax (hi - lo + 2.0 * t.len, 8.0 * t.len);
    return juce::jmax (0.0, 0.5 * (lo + hi) - 0.5 * span);
}

double TakeLanesPanel::ovLen() const
{
    auto t = cur();
    if (! t.on()) return 1.0;
    const double lo = *std::min_element (t.starts.begin(), t.starts.end()), hi = *std::max_element (t.starts.begin(), t.starts.end()) + t.len;
    return juce::jmax (hi - lo + 2.0 * t.len, 8.0 * t.len);
}

void TakeLanesPanel::rebuild()
{
    refreshLoop();
    auto k = proc.getKit (deck).getKitForGui();
    auto sm = src();
    auto* x = hitNow();
    for (auto& a : pk) for (auto& b : a) b.clear();
    compPk.clear();
    if (sm == nullptr || x == nullptr) return;
    const auto t = cur();
    const int cols = juce::jmax (64, (int) lanesArea().getWidth());
    auto peaks = [cols] (const float* l, const float* r, juce::int64 from, double len, juce::int64 n, std::vector<float>& out)
    {
        out.assign ((size_t) cols, 0.f);
        for (int c = 0; c < cols; ++c)
        {
            const juce::int64 i0 = from + (juce::int64) (c * len / cols), i1 = juce::jmax (i0 + 1, from + (juce::int64) ((c + 1) * len / cols));
            const juce::int64 step = juce::jmax ((juce::int64) 1, (i1 - i0) / 48);
            float m = 0.f;
            for (auto i = i0; i < i1; i += step) if (i >= 0 && i < n) m = juce::jmax (m, std::abs (0.5f * (l[i] + r[i])));
            out[(size_t) c] = m;
        }
    };
    if (can)
        for (int ti = 0; ti < (int) t.starts.size(); ++ti)
            for (int ln = 0; ln < bd::Takes::numLanes; ++ln)
            {
                const auto& st = stemBuf (ln);
                if (st.getNumSamples() == 0) continue;
                peaks (st.getReadPointer (0), st.getReadPointer (juce::jmin (1, st.getNumChannels() - 1)), (juce::int64) t.starts[(size_t) ti], t.len, st.getNumSamples(), pk[ti][ln]);
            }
    if (isLoop() && can)
    {
        // what the loop plays: every lane's picked takes, at the deck's stem levels
        compPk.assign ((size_t) cols, 0.f);
        for (int c = 0; c < cols; ++c)
            for (int ln = 0; ln < bd::Takes::numLanes; ++ln)
            {
                const int ti = t.pick[ln][(size_t) juce::jmin (t.cells - 1, c * t.cells / cols)];
                if (ti >= 0 && ti < (int) t.starts.size() && c < (int) pk[ti][ln].size()) compPk[(size_t) c] = juce::jmax (compPk[(size_t) c], pk[ti][ln][(size_t) c] * x->stemMix[ln]);
            }
    }
    else if (isLoop()) peaks (sm->buffer.getReadPointer (0), sm->buffer.getReadPointer (juce::jmin (1, sm->buffer.getNumChannels() - 1)), (juce::int64) x->start, x->len, sm->length(), compPk);
    else if (x->mixBuf != nullptr && x->mixBuf->getNumSamples() > 0)
    {
        const auto& mb = *x->mixBuf;
        peaks (mb.getReadPointer (0), mb.getReadPointer (juce::jmin (1, mb.getNumChannels() - 1)), (juce::int64) (x->start - x->mixOff), x->len, mb.getNumSamples(), compPk);
    }
    else
    {
        const auto& b = k->bufferFor (row);
        peaks (b.getReadPointer (0), b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1)), (juce::int64) x->start, x->len, b.getNumSamples(), compPk);
    }
    // the overview: the full mix around the takes
    const double f0 = ovFrom(), fl = ovLen();
    if (f0 != ovKeyFrom || fl != ovKeyLen)
    {
        ovKeyFrom = f0; ovKeyLen = fl;
        const auto& b = sm->buffer;
        const int oc = juce::jmax (64, (int) overview().getWidth());
        ovLo.assign ((size_t) oc, 0.f); ovHi.assign ((size_t) oc, 0.f);
        const float* l = b.getReadPointer (0); const float* r = b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
        const juce::int64 n = b.getNumSamples();
        for (int c = 0; c < oc; ++c)
        {
            const juce::int64 i0 = (juce::int64) (f0 + c * fl / oc), i1 = juce::jmax (i0 + 1, (juce::int64) (f0 + (c + 1) * fl / oc));
            const juce::int64 step = juce::jmax ((juce::int64) 1, (i1 - i0) / 64);
            float lo = 0.f, hi = 0.f;
            for (auto i = i0; i < i1; i += step) if (i >= 0 && i < n) { const float v = 0.5f * (l[i] + r[i]); lo = juce::jmin (lo, v); hi = juce::jmax (hi, v); }
            ovLo[(size_t) c] = lo; ovHi[(size_t) c] = hi;
        }
    }
    cellsBtn.setButtonText ("CELLS " + juce::String (t.cells));
    offBtn.setEnabled (can && x->takes.on());
    addBtn.setEnabled (can && (int) t.starts.size() < bd::Takes::maxTakes);
}

void TakeLanesPanel::timerCallback()
{
    if (isLoop())
    {
        // the loop was moved, switched or resized, the stems came, or a stem knob moved: show what is there now
        auto& d = proc.getDeck (deck);
        const bool there = loopThere, could = can; const double a = loopHit.start, n = loopHit.len;
        float mix[4]; for (int i = 0; i < 4; ++i) mix[i] = loopHit.stemMix[i];
        refreshLoop();
        can = proc.loopStemsReady (deck);
        bool moved = there != loopThere || could != can || std::abs (a - loopHit.start) > 1.0 || std::abs (n - loopHit.len) > 1.0;
        for (int i = 0; i < 4; ++i) moved = moved || mix[i] != loopHit.stemMix[i];
        if (moved && dragTake < 0) { cellsBtn.setEnabled (can); ovKeyFrom = -1.0; rebuild(); repaint(); }
        double lp = -1.0;
        if (loopThere && d.uiPlaying.load()) if (const double q = (d.uiPos.load() - loopHit.start) / juce::jmax (1.0, loopHit.len); q >= 0.0 && q <= 1.0) lp = q;
        if (lp != shownPlay) { shownPlay = lp; repaint(); }
        return;
    }
    auto& kt = proc.getKit (deck);
    double p = -1.0;
    if (auto* x = hitNow(); x != nullptr && kt.uiRowHit[row].load() == hit)
    {
        const double q = kt.uiRowPos[row].load();
        if (q >= x->start && q <= x->start + x->len) p = (q - x->start) / juce::jmax (1.0, x->len);
    }
    if (p != shownPlay) { shownPlay = p; repaint(); }
}

void TakeLanesPanel::resized()
{
    if (rcGuard != nullptr) rcGuard->setBounds (getLocalBounds());
    auto r = getLocalBounds().reduced (10).removeFromBottom (26);
    addBtn.setBounds (r.removeFromLeft (90).reduced (2, 0));
    cellsBtn.setBounds (r.removeFromLeft (100).reduced (2, 0));
    hearBtn.setBounds (r.removeFromLeft (70).reduced (2, 0));
    offBtn.setBounds (r.removeFromRight (110).reduced (2, 0));
    rebuild();
}

void TakeLanesPanel::paint (juce::Graphics& g)
{
    g.fillAll (ck::slateLo);
    auto sm = src();
    auto* x = hitNow();
    g.setFont (ck::mono (11.f));
    g.setColour (ck::paper);
    if (sm == nullptr || x == nullptr) { g.drawText (isLoop() ? "Switch LOOP ON first: TAKE LANES builds the loop that runs." : "No slice", getLocalBounds(), juce::Justification::centred); return; }
    const auto t = cur();
    const double sr = sm->sampleRate;
    g.drawText ("TAKE LANES   " + (isLoop() ? "DECK " + juce::String (deck + 1) : juce::String (bd::rowNames[row])) + " / " + x->name + "   " + juce::String (numTakes()) + (numTakes() == 1 ? " take" : " takes")
                    + ", " + juce::String (t.len / sr * 1000.0, 0) + " ms each",
                juce::Rectangle<float> (10.f, 6.f, (float) getWidth() - 20.f, 18.f), juce::Justification::left);
    if (! can)
    {
        g.setColour (ck::orange);
        g.drawText ("Take lanes need stems: split this track into stems first (STEMS on the deck).", getLocalBounds().toFloat().reduced (20.f), juce::Justification::centred);
        return;
    }
    // overview: the track around the takes, each take a coloured box (drag to move, click empty space to add one)
    {
        auto o = overview();
        g.setColour (ck::inkC); g.fillRoundedRectangle (o, 3.f);
        const int oc = (int) ovLo.size();
        g.setColour (ck::stencil.withAlpha (0.55f));
        for (int c = 0; c < oc; ++c)
        {
            const float xx = o.getX() + (float) c / oc * o.getWidth(), mid = o.getCentreY(), hh = o.getHeight() * 0.48f;
            g.drawVerticalLine ((int) xx, mid - ovHi[(size_t) c] * hh * 1.4f, mid - ovLo[(size_t) c] * hh * 1.4f + 1.f);
        }
        const double f0 = ovFrom(), fl = ovLen();
        for (int ti = 0; ti < (int) t.starts.size(); ++ti)
        {
            const float x0 = o.getX() + (float) ((t.starts[(size_t) ti] - f0) / fl) * o.getWidth(), w = (float) (t.len / fl) * o.getWidth();
            juce::Rectangle<float> b (x0, o.getY() + 1.f, juce::jmax (3.f, w), o.getHeight() - 2.f);
            g.setColour (takeCol (ti).withAlpha (0.28f)); g.fillRect (b);
            g.setColour (takeCol (ti)); g.drawRect (b, 1.5f);
            g.setFont (ck::mono (9.f)); g.drawText ("T" + juce::String (ti + 1), b.reduced (3.f, 1.f), juce::Justification::topLeft);
        }
    }
    // COMP: what the slice plays, with each lane's take colours under it
    {
        auto cr = compRow();
        g.setColour (ck::stencil); g.setFont (ck::mono (9.f));
        g.drawText ("COMP", juce::Rectangle<float> (10.f, cr.getY(), lbl - 14.f, 14.f), juce::Justification::left);
        g.setFont (ck::mono (7.5f));
        g.drawText (isLoop() ? "(the loop)" : "(the slice)", juce::Rectangle<float> (10.f, cr.getY() + 14.f, lbl - 14.f, 12.f), juce::Justification::left);
        g.setColour (ck::inkC); g.fillRoundedRectangle (cr, 3.f);
        auto wv = cr.withTrimmedBottom (10.f);
        const int nc = (int) compPk.size();
        g.setColour (col);
        for (int c = 0; c < nc; ++c)
        {
            const float xx = wv.getX() + (float) c / nc * wv.getWidth(), hh = juce::jmin (1.f, compPk[(size_t) c] * 1.6f) * wv.getHeight() * 0.5f;
            g.drawVerticalLine ((int) xx, wv.getCentreY() - hh, wv.getCentreY() + hh + 1.f);
        }
        const float cw = cr.getWidth() / t.cells;
        for (int ln = 0; ln < bd::Takes::numLanes; ++ln)
            for (int c = 0; c < t.cells; ++c)
            {
                const int pt = t.pick[ln][(size_t) c];
                if (pt < 0) continue;
                g.setColour (takeCol (pt).withAlpha (x->stemMix[ln] > 0.001f ? 0.95f : 0.25f));
                g.fillRect (cr.getX() + c * cw, cr.getBottom() - 10.f + ln * 2.5f, cw - 1.f, 2.f);
            }
        if (shownPlay >= 0.0)
        {
            g.setColour (ck::paper);
            const float px = cr.getX() + (float) shownPlay * cr.getWidth();
            g.drawLine (px, cr.getY(), px, lanesArea().getBottom(), 1.f);
        }
    }
    // the lanes: per take, its 4 stems; lit cells = that take plays there
    const float cw = lanesArea().getWidth() / t.cells;
    for (int ti = 0; ti < (int) t.starts.size(); ++ti)
    {
        const auto tc = takeCol (ti);
        auto first = laneRect (ti, 0);
        juce::Rectangle<float> chip (10.f, first.getY(), 30.f, juce::jmin (18.f, laneH() * 2.f - 2.f));
        g.setColour (tc); g.fillRoundedRectangle (chip, 3.f);
        g.setColour (juce::Colours::black); g.setFont (ck::mono (10.f));
        g.drawText ("T" + juce::String (ti + 1), chip, juce::Justification::centred);
        if (ti > 0) { g.setColour (ck::stencil); g.drawText (juce::CharPointer_UTF8 ("\xc3\x97"), chip.translated (32.f, 0.f).withWidth (14.f), juce::Justification::centred); }
        for (int ln = 0; ln < bd::Takes::numLanes; ++ln)
        {
            auto lr = laneRect (ti, ln);
            const bool audible = x->stemMix[ln] > 0.001f;
            g.setColour (ck::stencil.withAlpha (audible ? 0.9f : 0.35f)); g.setFont (ck::mono (juce::jmin (8.f, laneH() - 2.f)));
            g.drawText (laneNames[ln], juce::Rectangle<float> (lbl - 44.f, lr.getY(), 40.f, lr.getHeight()), juce::Justification::right);
            g.setColour (ck::inkC); g.fillRect (lr);
            for (int c = 0; c < t.cells; ++c)
                if (t.pick[ln][(size_t) c] == ti)
                {
                    g.setColour (tc.withAlpha (audible ? 0.32f : 0.12f));
                    g.fillRect (lr.getX() + c * cw, lr.getY(), cw, lr.getHeight());
                }
            const auto& pv = pk[ti][ln];
            const int nc = (int) pv.size();
            for (int c = 0; c < nc; ++c)
            {
                const int cell = juce::jmin (t.cells - 1, c * t.cells / juce::jmax (1, nc));
                const bool lit = t.pick[ln][(size_t) cell] == ti;
                g.setColour (lit ? tc.withAlpha (audible ? 1.f : 0.4f) : ck::stencil.withAlpha (0.28f));
                const float xx = lr.getX() + (float) c / nc * lr.getWidth(), hh = juce::jmin (1.f, pv[(size_t) c] * 1.8f) * lr.getHeight() * 0.5f;
                g.drawVerticalLine ((int) xx, lr.getCentreY() - hh, lr.getCentreY() + hh + 1.f);
            }
            g.setColour (ck::slateLo.withAlpha (0.6f));
            for (int c = 1; c < t.cells; ++c) g.drawVerticalLine ((int) (lr.getX() + c * cw), lr.getY(), lr.getBottom());
        }
    }
    g.setColour (ck::stencil.withAlpha (0.8f)); g.setFont (ck::mono (8.5f));
    g.drawText ("click / drag cells = that take plays there  /  Shift = all 4 stems  /  Alt = mute  /  drag a take box above to move it (Alt = free)  /  stem levels: " + juce::String (isLoop() ? "the deck's stem knobs" : "STEMS in SLICE EDIT"),
                juce::Rectangle<float> (10.f, (float) getHeight() - 54.f, (float) getWidth() - 20.f, 12.f), juce::Justification::left);
}

void TakeLanesPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! can || e.mods.isPopupMenu()) return;   // a right-click never picks, moves or adds
    auto t = cur();
    dragTake = -1; paintTake = -1; lastCell = -1;
    if (overview().contains (e.position))
    {
        const auto o = overview();
        const double f0 = ovFrom(), fl = ovLen(), pos = f0 + (e.position.x - o.getX()) / o.getWidth() * fl;
        for (int ti = (int) t.starts.size() - 1; ti >= 0; --ti)
            if (pos >= t.starts[(size_t) ti] && pos <= t.starts[(size_t) ti] + t.len) { if (! (isLoop() && ti == 0)) { dragTake = ti; dragGrab = pos - t.starts[(size_t) ti]; } return; }   // (take 1 of a loop is the loop: it stays)
        // an empty place: a new take there (on the cell grid from take 1, Alt = free)
        double st = pos - 0.5 * t.len;
        if (! e.mods.isAltDown()) { const double cl = t.len / t.cells; st = t.starts[0] + std::round ((st - t.starts[0]) / cl) * cl; }
        addTakeAt (st);
        return;
    }
    // a take's × (not take 1): remove it
    for (int ti = 1; ti < (int) t.starts.size(); ++ti)
        if (juce::Rectangle<float> (42.f, laneRect (ti, 0).getY(), 14.f, 18.f).contains (e.position))
        {
            t.removeTake (ti);
            commit (t);
            return;
        }
    for (int ti = 0; ti < (int) t.starts.size(); ++ti)
        for (int ln = 0; ln < bd::Takes::numLanes; ++ln)
            if (laneRect (ti, ln).expanded (0.f, 0.5f).contains (e.position))
            {
                paintTake = ti; paintLane = e.mods.isShiftDown() ? -1 : ln; paintMute = e.mods.isAltDown();
                lastCell = cellAt (e.position.x);
                pick (ti, ln, lastCell, paintLane < 0, paintMute);
                return;
            }
}

void TakeLanesPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (! can) return;
    if (dragTake >= 0)
    {
        auto sm = src();
        auto t = cur();
        if (sm == nullptr || dragTake >= (int) t.starts.size()) return;
        const auto o = overview();
        const double f0 = ovKeyFrom, fl = ovKeyLen;   // (the view stays put while dragging)
        double st = f0 + (e.position.x - o.getX()) / o.getWidth() * fl - dragGrab;
        if (dragTake > 0 && ! e.mods.isAltDown()) { const double cl = t.len / t.cells; st = t.starts[0] + std::round ((st - t.starts[0]) / cl) * cl; }
        st = juce::jlimit (0.0, juce::jmax (0.0, (double) sm->length() - t.len), st);
        if (std::abs (st - t.starts[(size_t) dragTake]) < 1.0) return;
        t.starts[(size_t) dragTake] = st;
        if (setTakes (&t)) { const double a = ovKeyFrom, b = ovKeyLen; rebuild(); ovKeyFrom = a; ovKeyLen = b; }
        repaint();
        return;
    }
    if (paintTake >= 0)
    {
        const int c = cellAt (e.position.x);
        if (c == lastCell) return;
        // fill every cell passed over (a fast drag skips none)
        auto t = cur();
        const int a = juce::jmin (c, lastCell), b = juce::jmax (c, lastCell);
        for (int ci = a; ci <= b; ++ci)
            for (int ln = 0; ln < bd::Takes::numLanes; ++ln)
                if (paintLane < 0 || ln == paintLane) t.pick[ln][(size_t) ci] = (int8_t) (paintMute ? -1 : paintTake);
        lastCell = c;
        commit (t);
    }
}

void TakeLanesPanel::mouseUp (const juce::MouseEvent&)
{
    if (dragTake >= 0) { dragTake = -1; ovKeyFrom = -1.0; rebuild(); repaint(); }
    paintTake = -1;
}

void SliceStartPanel::sliceMenu()
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr) return;
    juce::PopupMenu m;
    for (int r = 0; r < bd::numRows; ++r)
    {
        if (k->rows[r].empty()) continue;
        juce::PopupMenu sub;
        for (int h = 0; h < (int) k->rows[r].size(); ++h)
            sub.addItem (1 + r * 256 + h, juce::String (h + 1) + "  " + k->rows[r][(size_t) h].name, true, r == row && h == hit);
        m.addSubMenu (bd::rowNames[r], sub, true, nullptr, r == row);
    }
    juce::Component::SafePointer<SliceStartPanel> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (titleArea().toNearestInt())), [safe] (int res)
    {
        if (safe != nullptr && res > 0) safe->goTo ((res - 1) / 256, (res - 1) % 256);
    });
}

bool SliceStartPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::leftKey)  { stepSlice (-1); return true; }
    if (key == juce::KeyPress::rightKey) { stepSlice (1); return true; }
    if (key == juce::KeyPress::upKey)    { stepRank (-1); return true; }
    if (key == juce::KeyPress::downKey)  { stepRank (1); return true; }
    return false;
}

void SliceStartPanel::resized()
{
    if (rcGuard != nullptr) rcGuard->setBounds (getLocalBounds());
    {
        int x = 8;
        for (auto* b : { &prevSliceBtn, &nextSliceBtn, &prevRankBtn, &nextRankBtn }) { b->setBounds (x, 4, 23, 20); x += b == &nextSliceBtn ? 29 : 24; }
    }
    auto r = getLocalBounds().reduced (10);
    auto btns = r.removeFromBottom (26);
    for (auto* b : { &b10L, &b1L, &b1R, &b10R }) b->setBounds (btns.removeFromLeft (60).reduced (2, 0));
    btns.removeFromLeft (8);
    snapBtn.setBounds (btns.removeFromLeft (104).reduced (2, 0));
    hearBtn.setBounds (btns.removeFromLeft (64).reduced (2, 0));
    resetBtn.setBounds (btns.removeFromLeft (110).reduced (2, 0));
    bandOffBtn.setBounds (btns.removeFromLeft (100).reduced (2, 0));
    setEndBtn.setBounds (btns.removeFromRight (84).reduced (2, 0));
    setStartBtn.setBounds (btns.removeFromRight (90).reduced (2, 0));
    r.removeFromBottom (4);
    auto knobs = r.removeFromBottom (64);
    const int kw = knobs.getWidth() / 4;
    for (auto* k : { &zoomK, &centreK, &radiusK, &lenK }) k->setBounds (knobs.removeFromLeft (kw).withSizeKeepingCentre (52, 52).translated (-40, 0));
    // STEMS row (above the wheels): the name at the left, 4 smaller knobs, RANK SOURCE at the right
    r.removeFromBottom (2);
    auto st = r.removeFromBottom (54);
    auto qc = st.removeFromRight (124), sc = st.removeFromRight (120);   // two columns: the stems' keys, the grid's keys
    quantBtn.setBounds (qc.removeFromTop (27).withSizeKeepingCentre (120, 23));
    toGridBtn.setBounds (qc.withSizeKeepingCentre (120, 23));
    stemsGetBtn.setBounds (sc.withSizeKeepingCentre (116, 26));
    stemsOffBtn.setBounds (sc.removeFromTop (27).withSizeKeepingCentre (116, 23));
    takesBtn.setBounds (sc.withSizeKeepingCentre (116, 23));
    st.removeFromLeft (64);
    const int sw = st.getWidth() / 4;
    for (auto& k : stemK) k.setBounds (st.removeFromLeft (sw).withSizeKeepingCentre (44, 44).translated (-sw / 2 + 30, 0));
}

void SliceStartPanel::paint (juce::Graphics& g)
{
    g.fillAll (ck::slateLo);
    auto k = proc.getKit (deck).getKitForGui();
    auto* x = hitNow();
    g.setFont (ck::mono (11.f));
    g.setColour (ck::paper);
    if (k == nullptr || x == nullptr) { g.drawText ("No slice", getLocalBounds(), juce::Justification::centred); return; }
    const double sr = k->src->sampleRate;
    const double cut = x->cutStart >= 0.0 ? x->cutStart : x->start;
    const double dms = (x->start - cut) / sr * 1000.0;
    const auto band = shownBand();
    auto hzT = [] (float hz) { return hz >= 1000.f ? juce::String (hz / 1000.f, 1) + "k" : juce::String (juce::roundToInt (hz)); };
    const juce::String bandTxt = band.hp <= 0.f && band.lp <= 0.f ? juce::String ("ALL FREQUENCIES")
                               : (band.hp > 0.f ? hzT (band.hp) : juce::String ("0")) + " - " + (band.lp > 0.f ? hzT (band.lp) : juce::String ("20k")) + " Hz"
                                 + (x->bandC > 0.f ? "  (ITS OWN)" : "  (RANK BAND)");
    {
        // the title (click it: every slice in a menu)
        const auto ta = titleArea();
        g.setColour (ck::paper.withAlpha (0.06f)); g.fillRoundedRectangle (ta, 3.f);
        g.setColour (ck::paper);
        const juce::String nOf = " (" + juce::String (hit + 1) + "/" + juce::String ((int) k->rows[row].size()) + ")";
        fitText (g, juce::String (bd::rowNames[row]) + " / " + x->name + nOf + "  " + juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")) + "   " + bandTxt,
                 ta.reduced (6.f, 0.f), juce::Justification::centredLeft);
    }
    g.setColour (std::abs (dms) < 0.05 && x->cutLen < 0.0 ? ck::stencil : ck::phos);
    g.drawText (std::abs (dms) < 0.05 && x->cutLen < 0.0 ? juce::String ("AS CUT") : (dms >= 0 ? "+" : "") + juce::String (dms, 1) + " ms  " + juce::String (x->len / sr * 1000.0, 0) + " ms LONG",
                getWidth() - 230, 6, 220, 16, juce::Justification::centredRight);
    // overview: the whole track through the band, the slice marked, the view's window
    {
        auto o = overview();
        g.setColour (ck::screen); g.fillRoundedRectangle (o, 3.f);
        const int cols = (int) ovLo.size();
        if (cols > 0)
        {
            float pk = 1.0e-4f;
            for (int c = 0; c < cols; ++c) pk = juce::jmax (pk, ovHi[(size_t) c], -ovLo[(size_t) c]);
            const float mid = o.getCentreY(), hh = o.getHeight() * 0.46f / pk;
            g.setColour (col.withAlpha (0.7f));
            for (int c = 0; c < cols; ++c)
            {
                const float px = o.getX() + o.getWidth() * c / cols;
                g.drawVerticalLine ((int) px, mid - ovHi[(size_t) c] * hh, mid - ovLo[(size_t) c] * hh + 1.f);
            }
        }
        const double n = (double) juce::jmax (1, k->bufferFor (row).getNumSamples());
        auto ox = [&] (double p) { return o.getX() + (float) (p / n) * o.getWidth(); };
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (ox (v0), o.getY(), juce::jmax (2.f, ox (v0 + vLen) - ox (v0)), o.getHeight()));
        g.setColour (ck::lime);
        g.fillRect (ox (x->start) - 1.f, o.getY(), 2.f, o.getHeight());
        if (const double pp = playPos(); pp >= 0.0) { g.setColour (juce::Colours::white); g.fillRect (ox (pp) - 1.f, o.getY(), 2.f, o.getHeight()); }
    }
    auto v = view();
    g.setColour (ck::screen); g.fillRoundedRectangle (v, 3.f);
    // the view: with stems, one lane per stem in its own colour (the same scale for all, so bleed looks small); the slice part lit
    if (k->canMix())
    {
        static const char* laneNm[4] { "VOCALS", "DRUMS", "BASS", "MUSIC" };
        const int W = (int) v.getWidth();
        std::vector<float> lo[4], hi[4];
        float pk = 1.0e-4f;
        for (int s = 0; s < 4; ++s)
        {
            const auto& b = k->mixStem (s);
            const int n = b.getNumSamples(), chs = b.getNumChannels();
            lo[s].assign ((size_t) W + 1, 0.f); hi[s].assign ((size_t) W + 1, 0.f);
            if (n <= 0 || chs <= 0) continue;
            const float* c0 = b.getReadPointer (0);
            const float* c1 = b.getReadPointer (juce::jmin (1, chs - 1));
            for (int px = 0; px < W; ++px)
            {
                const double a = v0 + vLen * px / W, e = v0 + vLen * (px + 1) / W;
                const int i0 = juce::jlimit (0, n, (int) a), i1 = juce::jlimit (0, n, juce::jmax ((int) a + 1, (int) e));
                float l = 0.f, h = 0.f;
                const int step = juce::jmax (1, (i1 - i0) / 96);
                for (int i = i0; i < i1; i += step) { const float y = 0.5f * (c0[i] + c1[i]); l = juce::jmin (l, y); h = juce::jmax (h, y); }
                lo[s][(size_t) px] = l; hi[s][(size_t) px] = h; pk = juce::jmax (pk, h, -l);
            }
        }
        const float lh = (v.getHeight() - 14.f) / 4.f;   // the help line under the lanes keeps its own strip (it hid the MUSIC lane)
        g.setColour (ck::paper.withAlpha (0.08f)); g.fillRect (v.getX(), v.getY() + lh * 4.f, v.getWidth(), 1.f);
        for (int s = 0; s < 4; ++s)
        {
            const float top = v.getY() + lh * s, mid = top + lh * 0.5f, hh = lh * 0.46f / pk;
            const float lvl = (float) stemK[s].getValue();
            const auto c = stemCol[s];
            if (s > 0) { g.setColour (ck::paper.withAlpha (0.08f)); g.fillRect (v.getX(), top, v.getWidth(), 1.f); }
            for (int px = 0; px < W; ++px)
            {
                const double a = v0 + vLen * px / W;
                const bool in = a >= x->start && a < x->start + x->len;
                g.setColour (c.withAlpha (in ? (lvl > 0.005f ? 0.95f : 0.3f) : 0.22f));
                g.drawVerticalLine ((int) v.getX() + px, mid - hi[s][(size_t) px] * hh, mid - lo[s][(size_t) px] * hh + 1.f);
            }
            g.setFont (ck::mono (8.5f));
            g.setColour (c.withAlpha (0.9f));
            g.drawText (juce::String (laneNm[s]) + (lvl > 0.005f ? "  " + juce::String (juce::roundToInt (lvl * 100.f)) + "%" : juce::String ("  OFF")),
                        juce::Rectangle<float> (v.getX() + 6.f, top + 2.f, 120.f, 11.f), juce::Justification::left);
        }
    }
    const int n = k->canMix() ? 0 : (int) filt.size();
    if (n > 0)
    {
        float pk = 1.0e-4f;
        std::vector<float> lo ((size_t) v.getWidth() + 1), hi ((size_t) v.getWidth() + 1);
        for (int px = 0; px < (int) v.getWidth(); ++px)
        {
            const double a = v0 + vLen * px / v.getWidth(), b = v0 + vLen * (px + 1) / v.getWidth();
            const int i0 = juce::jlimit (0, n, (int) a), i1 = juce::jlimit (0, n, juce::jmax ((int) a + 1, (int) b));
            float l = 0.f, h = 0.f;
            const int step = juce::jmax (1, (i1 - i0) / 96);
            for (int i = i0; i < i1; i += step) { l = juce::jmin (l, filt[(size_t) i]); h = juce::jmax (h, filt[(size_t) i]); }
            lo[(size_t) px] = l; hi[(size_t) px] = h; pk = juce::jmax (pk, h, -l);
        }
        const float mid = v.getCentreY(), hh = v.getHeight() * 0.46f / pk;
        for (int px = 0; px < (int) v.getWidth(); ++px)
        {
            const double a = v0 + vLen * px / v.getWidth();
            const bool in = a >= x->start && a < x->start + x->len;
            g.setColour (in ? col : ck::stencil.withAlpha (0.4f));
            g.drawVerticalLine ((int) v.getX() + px, mid - hi[(size_t) px] * hh, mid - lo[(size_t) px] * hh + 1.f);
        }
    }
    if (const int q = proc.sliceQuant(); q > 0 && proc.getDeck (deck).getSampleForGui() == k->src)
    {
        // QUANTIZE on: the grid that the edges snap to (beats brighter)
        auto& dk = proc.getDeck (deck);
        const double b0 = dk.gridBeatAt (v0) * q, b1 = dk.gridBeatAt (v0 + vLen) * q;
        const int every = v.getWidth() / juce::jmax (1.0, b1 - b0) >= 6.0 ? 1 : q * (v.getWidth() * q / juce::jmax (1.0, b1 - b0) >= 6.0 ? 1 : 4);
        if (b1 > b0 && (b1 - b0) / every < 400.0)
            for (long long i = (long long) std::ceil (b0); i <= (long long) std::floor (b1); ++i)
            {
                if (((i % every) + every) % every != 0) continue;
                g.setColour (ck::paper.withAlpha (i % q == 0 ? 0.3f : 0.13f));
                g.fillRect (posToX (dk.gridPosAt ((double) i / q)), v.getY(), 1.f, v.getHeight() - 14.f);
            }
    }
    auto line = [&] (double p, juce::Colour c, float w, bool dash)
    {
        const float lx = posToX (p);
        if (lx < v.getX() || lx > v.getRight()) return;
        g.setColour (c);
        if (dash) { const float d[] { 3.f, 3.f }; g.drawDashedLine ({ lx, v.getY(), lx, v.getBottom() }, d, 2, w); }
        else g.fillRect (lx - w * 0.5f, v.getY(), w, v.getHeight());
    };
    if (x->cutStart >= 0.0) line (cut, ck::stencil.withAlpha (0.7f), 1.f, true);
    if (x->cutLen >= 0.0) line (cut + x->cutLen, ck::stencil.withAlpha (0.7f), 1.f, true);
    line (x->start + x->len, ck::orange, 2.f, false);
    line (x->start, ck::lime, 2.f, false);
    for (auto [p, c] : { std::pair<double, juce::Colour> { x->start, ck::lime }, { x->start + x->len, ck::orange } })
        if (const float sx = posToX (p); sx >= v.getX() && sx <= v.getRight())
        {
            juce::Path t; t.addTriangle (sx - 6.f, v.getY(), sx + 6.f, v.getY(), sx, v.getY() + 8.f);
            g.setColour (c); g.fillPath (t);
            // a flag with its name: START to the right of the green line, END to the left of the orange one
            const bool isStart = c == ck::lime;
            const bool armed = setMode == (isStart ? 1 : 2);
            auto fr = juce::Rectangle<float> (isStart ? sx + 1.f : sx - 41.f, v.getY() + 10.f, 40.f, 14.f);
            g.setColour (c.withAlpha (armed ? 1.f : 0.85f)); g.fillRect (fr);
            if (armed) { g.setColour (juce::Colours::white); g.drawRect (fr.expanded (1.f), 1.f); }
            g.setColour (juce::Colours::black); g.setFont (ck::mono (9.f));
            g.drawText (isStart ? "START" : "END", fr, juce::Justification::centred);
        }
    if (const double pp = playPos(); pp >= 0.0)
    {
        // the PLAYHEAD: where the sound plays now (HEAR, a pad, or the kit)
        const float px = posToX (pp);
        if (px >= v.getX() && px <= v.getRight())
        {
            g.setColour (juce::Colours::white.withAlpha (0.25f)); g.fillRect (px - 3.f, v.getY(), 6.f, v.getHeight());
            g.setColour (juce::Colours::white); g.fillRect (px - 1.f, v.getY(), 2.f, v.getHeight());
            juce::Path t; t.addTriangle (px - 5.f, v.getBottom(), px + 5.f, v.getBottom(), px, v.getBottom() - 7.f);
            g.fillPath (t);
        }
    }
    g.setColour (ck::stencil.withAlpha (0.8f)); g.setFont (ck::mono (8.5f));
    g.drawText ((setMode == 1 ? juce::String ("SET START is lit: click to put the START there  /  ") : setMode == 2 ? juce::String ("SET END is lit: click to put the END there  /  ") : juce::String()) + "drag the green START or the orange END" + (proc.sliceQuant() > 0 ? juce::String (" (on the grid; Alt = free)") : juce::String()) + "  /  wheel = zoom  /  click the strip above to look there  ("
                + juce::String (vLen / sr * 1000.0 < 1000.0 ? juce::String (juce::roundToInt (vLen / sr * 1000.0)) + " ms" : juce::String (vLen / sr, 1) + " s") + " on screen)",
                v.reduced (4.f, 2.f), juce::Justification::bottomLeft);
    // the wheels' names and values
    g.setFont (ck::mono (9.f));
    {
        // the STEMS row's name (and why it is off)
        auto k0 = stemK[0].getBounds().toFloat();
        g.setColour (ck::stencil); g.setFont (ck::mono (9.f));
        g.drawText ("STEMS", juce::Rectangle<float> (12.f, k0.getY() + 8.f, 60.f, 14.f), juce::Justification::left);
        g.setFont (ck::mono (7.5f));
        g.drawText (k->canMix() ? (x->mixed() ? "OWN MIX" : "AS RANK") : "NO STEMS", juce::Rectangle<float> (12.f, k0.getY() + 22.f, 60.f, 12.f), juce::Justification::left);
        if (! k->canMix())
        {
            // why the knobs are off, where the knobs' values would be
            g.setColour (ck::paper.withAlpha (0.85f)); g.setFont (ck::mono (9.5f));
            g.drawText ("Off: this track has no stems yet. Separate it to mix vocals, drums, bass and music into this slice.",
                        juce::Rectangle<float> (k0.getX(), k0.getBottom() + 1.f, (float) stemsGetBtn.getX() - k0.getX() - 8.f, 12.f), juce::Justification::left);
        }
        g.setFont (ck::mono (9.f));
    }
    for (auto* kn : { &zoomK, &centreK, &radiusK, &lenK, &stemK[0], &stemK[1], &stemK[2], &stemK[3] })
    {
        auto lr = labelOf (*kn);
        const float a = kn->isEnabled() ? 1.f : 0.35f;
        g.setColour (ck::stencil.withMultipliedAlpha (a)); g.drawText (kn->popupName, lr.removeFromTop (14.f), juce::Justification::left);
        g.setColour (ck::paper.withMultipliedAlpha (a)); g.drawText (kn->isEnabled() ? kn->getTextFromValue (kn->getValue()) : juce::String ("--"), lr, juce::Justification::topLeft);
    }
}

juce::Rectangle<float> SliceStartPanel::labelOf (const Knob& kn) const
{
    const bool small = kn.getWidth() < 50;
    return { (float) kn.getRight() + 6.f, (float) kn.getY() + (small ? 4.f : 8.f), small ? 90.f : 120.f, 36.f };
}

void SliceStartPanel::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        // right-click: menus only, never a click (the title: the menu of every slice)
        if (titleArea().contains (e.position)) sliceMenu();
        return;
    }
    // a click on a wheel's name or value: type a value (as a click on the wheel does)
    for (auto* kn : { &zoomK, &centreK, &radiusK, &lenK, &stemK[0], &stemK[1], &stemK[2], &stemK[3] })
        if (kn->isEnabled() && labelOf (*kn).contains (e.position)) { kn->startTyping(); return; }
    auto k = proc.getKit (deck).getKitForGui();
    auto* x = hitNow();
    if (k == nullptr || x == nullptr) return;
    if (titleArea().contains (e.position)) { sliceMenu(); return; }
    grabKeyboardFocus();   // the arrow keys step through the slices
    if (overview().contains (e.position))
    {
        // the strip: look at that part of the track
        const double n = (double) k->bufferFor (row).getNumSamples();
        v0 = (e.position.x - overview().getX()) / overview().getWidth() * n - vLen * 0.5;
        repaint();
        return;
    }
    if (! view().contains (e.position)) return;
    // the nearer line: the start (green) or the end (orange)
    if (setMode != 0) dragging = setMode;   // SET START / SET END lit: that marker jumps to the click
    else
    {
        const float sx = posToX (x->start), ex = posToX (x->start + x->len);
        dragging = std::abs (e.position.x - ex) < std::abs (e.position.x - sx) ? 2 : 1;
    }
    mouseDrag (e);
}

void SliceStartPanel::mouseDrag (const juce::MouseEvent& e)
{
    auto* x = hitNow();
    if (dragging == 0 || x == nullptr) return;
    auto v = view();
    const bool free = e.mods.isAltDown();
    const double end = x->start + x->len;
    double p = onGrid (xToPos (juce::jlimit (v.getX(), v.getRight(), e.position.x)), free);
    if (proc.sliceQuant() > 0 && ! free)   // at least one grid step stays
    {
        if (dragging == 1 && p > end - 64.0) p = onGrid (end - 64.0, false, -1);
        if (dragging == 2 && p < x->start + 64.0) p = onGrid (x->start + 64.0, false, 1);
    }
    auto k = proc.getKit (deck).getKitForGui();
    const double minLen = 0.005 * (k != nullptr ? k->src->sampleRate : 44100.0);
    if (dragging == 1) { const double ns = juce::jmin (p, end - minLen); apply (ns, end - ns, false); }
    else apply (x->start, juce::jmax (minLen, p - x->start), false);
}

void SliceStartPanel::mouseUp (const juce::MouseEvent&)
{
    if (dragging != 0 && hear) hear();   // hear it as it is now
    dragging = 0;
}

void SliceStartPanel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (std::abs (w.deltaY) > 1.0e-4f) zoomAt (e.position, w.deltaY > 0 ? 0.8 : 1.25);
}

void SliceStartPanel::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    if (scale > 0.f) zoomAt (e.position, 1.0 / juce::jlimit (0.5, 2.0, (double) scale));   // pinch: fingers apart = closer
}

void SliceStartPanel::zoomAt (juce::Point<float> p, double times)
{
    auto k = proc.getKit (deck).getKitForGui();
    if (k == nullptr || ! view().contains (p)) return;
    const double sr = k->src->sampleRate, at = xToPos (p.x);
    const double nl = juce::jlimit (0.01 * sr, 30.0 * sr, vLen * times);
    v0 = at - (at - v0) * nl / vLen;
    vLen = nl;
    syncing = true;
    zoomK.setValue (std::log (vLen / sr / 0.01) / std::log (3000.0), juce::dontSendNotification);
    syncing = false;
    repaint();
}

//==============================================================================
// SLICE BANK BROWSER
struct BankBrowser::Row : public juce::Component
{
    BankBrowser& owner;
    int idx = -1;   // into owner.all
    bool sel = false;
    explicit Row (BankBrowser& o) : owner (o) { rclick::flag (*this); }
    juce::Rectangle<float> star() const { return { 4.f, 0.f, 22.f, (float) getHeight() }; }
    void paint (juce::Graphics& g) override
    {
        if (idx < 0 || idx >= (int) owner.all.size()) return;
        const auto& it = owner.all[(size_t) idx];
        auto r = getLocalBounds().toFloat();
        if (sel) { g.setColour (ck::phos.withAlpha (0.14f)); g.fillRect (r); }
        if (owner.playing == idx)
        {
            const float pr = juce::jmax (0.f, owner.proc.uiBankPreview.load());
            g.setColour (ck::lime.withAlpha (0.18f)); g.fillRect (r.withWidth (r.getWidth() * pr));
        }
        juce::Path st; st.addStar (star().getCentre(), 5, 3.f, 7.f, 0.f);
        g.setColour (it.fav ? ck::phos : ck::stencil.withAlpha (0.35f));
        if (it.fav) g.fillPath (st); else g.strokePath (st, juce::PathStrokeType (1.f));
        const int ri = [&] { for (int q = 0; q < bd::numRows; ++q) if (bd::rowTitle (q) == it.cat) return q; return -1; }();
        g.setColour (ri >= 0 ? kitRowCol[ri] : ck::stencil);
        g.setFont (ck::mono (10.f));
        g.drawText (it.cat.toUpperCase(), juce::Rectangle<float> (30.f, 0.f, 92.f, r.getHeight()), juce::Justification::centredLeft);
        g.setColour (ck::paper);
        g.setFont (ck::mono (11.f));
        g.drawText (it.label, juce::Rectangle<float> (124.f, 0.f, r.getWidth() - 124.f - 230.f, r.getHeight()), juce::Justification::centredLeft);
        g.setColour (ck::stencil);
        g.setFont (ck::mono (10.f));
        g.drawText (it.song, juce::Rectangle<float> (r.getWidth() - 226.f, 0.f, 170.f, r.getHeight()), juce::Justification::centredLeft);
        g.drawText (juce::String (it.secs, it.secs < 10.0 ? 2 : 1) + " s", juce::Rectangle<float> (r.getWidth() - 56.f, 0.f, 50.f, r.getHeight()), juce::Justification::centredRight);
        g.setColour (ck::slate); g.drawHorizontalLine (getHeight() - 1, 0.f, r.getWidth());
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { owner.rowMenu (idx); return; }
        owner.list.selectRow (owner.list.getRowNumberOfComponent (this));
        if (star().contains (e.position)) { owner.toggleFav (idx); return; }
        owner.hear (idx);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 6 || idx < 0 || idx >= (int) owner.all.size()) return;
        // into a DAW, Finder, or onto a deck (it loads there)
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ owner.all[(size_t) idx].file.getFullPathName() }, false, this);
    }
};

BankBrowser::BankBrowser (MeltdeckProcessor& p) : proc (p)
{
    list.setRowHeight (24);
    list.setColour (juce::ListBox::backgroundColourId, ck::screen);
    addAndMakeVisible (list);
    search.setTextToShowWhenEmpty ("search song or slice name", ck::stencil.withAlpha (0.6f));
    search.setColour (juce::TextEditor::backgroundColourId, ck::inkC);
    search.setColour (juce::TextEditor::textColourId, ck::paper);
    search.setColour (juce::TextEditor::outlineColourId, ck::slate);
    search.onTextChange = [this] { filter(); };
    addAndMakeVisible (search);
    for (auto* b : { &allTab, &favTab }) { b->setClickingTogglesState (false); b->setColour (juce::TextButton::buttonOnColourId, ck::phos.darker (0.4f)); addAndMakeVisible (b); }
    allTab.onClick = [this] { favOnly = false; filter(); };
    favTab.onClick = [this] { favOnly = true; filter(); };
    for (auto* b : { &folderBtn, &refreshBtn, &stopBtn }) addAndMakeVisible (b);
    folderBtn.onClick = [this] { auto d = proc.getSliceBankFolder(); d.createDirectory(); d.revealToUser(); };
    refreshBtn.onClick = [this] { rescan(); };
    stopBtn.onClick = [this] { proc.previewBankFile ({}); playing = -1; list.repaint(); };
    setSize (760, 480);
    rescan();
    startTimerHz (20);
}

BankBrowser::~BankBrowser() { proc.previewBankFile ({}); }

juce::File BankBrowser::favFileFor (const Item& it) const
{
    return proc.getSliceBankFolder().getChildFile ("Favourites").getChildFile (it.cat).getChildFile (it.song).getChildFile (it.file.getFileName());
}

void BankBrowser::rescan()
{
    all.clear();
    const auto root = proc.getSliceBankFolder();
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    auto addFrom = [&] (const juce::File& base, bool favFolder)
    {
        for (auto& cd : base.findChildFiles (juce::File::findDirectories, false))
        {
            if (! favFolder && cd.getFileName() == "Favourites") continue;
            for (auto& sd : cd.findChildFiles (juce::File::findDirectories, false))
                for (auto& f : sd.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff"))
                {
                    Item it;
                    it.file = f; it.cat = cd.getFileName(); it.song = sd.getFileName();
                    // "<Song> - <Category> 03 [KICK 3]" -> "<Category> 03 [KICK 3]"
                    auto nm = f.getFileNameWithoutExtension();
                    it.label = nm.startsWith (it.song + " - ") ? nm.fromFirstOccurrenceOf (it.song + " - ", false, false) : nm;
                    if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); r != nullptr && r->sampleRate > 0)
                        it.secs = (double) r->lengthInSamples / r->sampleRate;
                    if (favFolder)
                    {
                        // a favourite is in the bank too: show it once (its bank copy), unless that one was removed
                        const auto bankTwin = root.getChildFile (it.cat).getChildFile (it.song).getChildFile (f.getFileName());
                        if (bankTwin.existsAsFile()) continue;
                    }
                    all.push_back (it);
                }
        }
    };
    addFrom (root, false);
    addFrom (root.getChildFile ("Favourites"), true);
    for (auto& it : all) it.fav = favFileFor (it).existsAsFile();
    std::sort (all.begin(), all.end(), [] (const Item& a, const Item& b)
    {
        if (a.cat != b.cat) return a.cat < b.cat;
        if (a.song != b.song) return a.song < b.song;
        return a.label < b.label;
    });
    playing = -1;
    filter();
}

void BankBrowser::filter()
{
    shown.clear();
    for (auto& c : catCount) c = 0;
    const auto q = search.getText().trim().toLowerCase();
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& it = all[(size_t) i];
        if (favOnly && ! it.fav) continue;
        if (q.isNotEmpty() && ! (it.song.toLowerCase().contains (q) || it.label.toLowerCase().contains (q) || it.cat.toLowerCase().contains (q))) continue;
        int ci = -1;
        for (int r = 0; r < bd::numRows; ++r) if (bd::rowTitle (r) == it.cat) ci = r;
        if (ci >= 0) ++catCount[ci];
        if (cat >= 0 && ci != cat) continue;
        shown.push_back (i);
    }
    allTab.setToggleState (! favOnly, juce::dontSendNotification);
    favTab.setToggleState (favOnly, juce::dontSendNotification);
    list.updateContent();
    list.repaint();
    repaint();
}

juce::Component* BankBrowser::refreshComponentForRow (int row, bool selected, juce::Component* existing)
{
    auto* rc = dynamic_cast<Row*> (existing);
    if (rc == nullptr) { delete existing; rc = new Row (*this); }
    rc->idx = row >= 0 && row < (int) shown.size() ? shown[(size_t) row] : -1;
    rc->sel = selected;
    rc->repaint();
    return rc;
}

void BankBrowser::hear (int idx)
{
    if (idx < 0 || idx >= (int) all.size()) return;
    playing = idx;
    proc.previewBankFile (all[(size_t) idx].file);
    list.repaint();
}

void BankBrowser::toggleFav (int idx)
{
    if (idx < 0 || idx >= (int) all.size()) return;
    auto& it = all[(size_t) idx];
    const auto ff = favFileFor (it);
    if (it.fav)
    {
        // the bank copy stays; if the favourite is the only copy, it goes back into the bank first
        const auto bank = proc.getSliceBankFolder().getChildFile (it.cat).getChildFile (it.song).getChildFile (it.file.getFileName());
        if (! bank.existsAsFile()) { bank.getParentDirectory().createDirectory(); ff.copyFileTo (bank); it.file = bank; }
        ff.deleteFile();
        it.fav = false;
    }
    else
    {
        ff.getParentDirectory().createDirectory();
        it.fav = it.file.copyFileTo (ff);
    }
    if (favOnly) filter(); else list.repaint();
}

void BankBrowser::rowMenu (int idx)
{
    if (idx < 0 || idx >= (int) all.size()) return;
    const auto it = all[(size_t) idx];
    juce::PopupMenu m, load;
    m.addSectionHeader (it.cat.toUpperCase() + " / " + it.song);
    m.addItem ("Hear it", [this, idx] { hear (idx); });
    m.addItem (it.fav ? "Remove from favourites" : "Add to favourites", [this, idx] { toggleFav (idx); });
    for (int d = 0; d < Params::numDecks; ++d)
        load.addItem ("Deck " + juce::String (d + 1), [this, d, f = it.file] { proc.loadFile (d, f); });
    m.addSubMenu ("Load onto a deck", load);
    m.addItem ("Show in Finder", [f = it.file] { f.revealToUser(); });
    m.addSeparator();
    m.addItem ("Move to the Trash", [this, idx]
    {
        auto& x = all[(size_t) idx];
        if (playing == idx) { proc.previewBankFile ({}); playing = -1; }
        favFileFor (x).moveToTrash();
        x.file.moveToTrash();
        rescan();
    });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void BankBrowser::timerCallback()
{
    const float pr = proc.uiBankPreview.load();
    if (pr != lastProg) { lastProg = pr; if (pr < 0.f && playing >= 0) playing = -1; list.repaint(); }
}

void BankBrowser::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (28);
    allTab.setBounds (top.removeFromLeft (70).reduced (2, 1));
    favTab.setBounds (top.removeFromLeft (130).reduced (2, 1));
    top.removeFromLeft (10);
    refreshBtn.setBounds (top.removeFromRight (80).reduced (2, 1));
    folderBtn.setBounds (top.removeFromRight (110).reduced (2, 1));
    stopBtn.setBounds (top.removeFromRight (60).reduced (2, 1));
    top.removeFromRight (8);
    search.setBounds (top.reduced (2, 1));
    r.removeFromTop (8);
    r.removeFromBottom (18);
    auto left = r.removeFromLeft (130);
    catRects.clear();
    const float h = juce::jmin (22.f, left.getHeight() / (float) (bd::numRows + 1));
    for (int i = 0; i <= bd::numRows; ++i) catRects.push_back ({ (float) left.getX(), left.getY() + i * h, (float) left.getWidth() - 6.f, h - 2.f });
    list.setBounds (r);
}

void BankBrowser::paint (juce::Graphics& g)
{
    g.fillAll (ck::slateLo);
    for (int i = 0; i < (int) catRects.size(); ++i)
    {
        const int c = i - 1;   // -1 = ALL
        const auto& rr = catRects[(size_t) i];
        const bool on = cat == c;
        int n = 0;
        if (c < 0) for (auto x : catCount) n += x; else n = catCount[c];
        g.setColour (on ? ck::slate : ck::inkC.withAlpha (0.5f));
        g.fillRoundedRectangle (rr, 3.f);
        g.setColour (c < 0 ? ck::paper : kitRowCol[c].withAlpha (n > 0 ? 1.f : 0.35f));
        g.setFont (ck::mono (10.f));
        g.drawText (c < 0 ? juce::String ("ALL") : bd::rowTitle (c).toUpperCase(), rr.reduced (6.f, 0.f), juce::Justification::centredLeft);
        g.setColour (ck::stencil.withAlpha (n > 0 ? 0.9f : 0.35f));
        g.drawText (juce::String (n), rr.reduced (6.f, 0.f), juce::Justification::centredRight);
    }
    g.setColour (ck::stencil);
    g.setFont (ck::mono (9.5f));
    g.drawText (all.empty() ? juce::String ("The bank is empty. In the kit, right-click a rank or slice name > Save to the bank.")
                            : juce::String (shown.size()) + " of " + juce::String (all.size()) + " slices   |   click = hear (speakers only)   star = favourite   drag = into your DAW or onto a deck   right-click = more",
                getLocalBounds().reduced (10, 4).removeFromBottom (14), juce::Justification::centredLeft);
}

void BankBrowser::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < (int) catRects.size(); ++i)
        if (catRects[(size_t) i].contains (e.position)) { cat = i - 1; filter(); return; }
}

void MeltdeckEditor::showBankBrowser()
{
    if (bankWin == nullptr)
    {
        struct Win : public juce::DocumentWindow
        {
            Win() : juce::DocumentWindow ("Slice Bank", ck::slateLo, juce::DocumentWindow::closeButton) {}
            void closeButtonPressed() override { setVisible (false); if (auto* b = dynamic_cast<BankBrowser*> (getContentComponent())) b->rescan(); }
        };
        auto w = std::make_unique<Win>();
        w->setUsingNativeTitleBar (true);
        w->setLookAndFeel (&getLookAndFeel());
        w->setContentOwned (new BankBrowser (proc), true);
        w->setResizable (true, false);
        w->setResizeLimits (560, 320, 1600, 1200);
        w->centreAroundComponent (this, w->getWidth(), w->getHeight());
        bankWin = std::move (w);
    }
    else if (auto* b = dynamic_cast<BankBrowser*> (bankWin->getContentComponent())) b->rescan();
    bankWin->setVisible (true);
    bankWin->toFront (true);
}

void KitPage::refreshBankMarks (bool force)
{
    auto k = proc.getKit (deck).getKitForGui();
    const auto song = proc.bankSongName (deck);
    if (! force && k.get() == marksKit && song == marksSong) return;
    marksKit = k.get(); marksSong = song;
    bankMarks.clear(); favMarks.clear();
    if (k == nullptr) return;
    // one folder listing per category, not a file check per slice
    for (int r = 0; r < bd::numRows; ++r)
    {
        if (k->rows[r].empty()) continue;
        for (int fav = 0; fav < 2; ++fav)
        {
            const auto dir = proc.sliceBankFile (deck, r, 0, fav == 1).getParentDirectory();
            if (! dir.isDirectory()) continue;
            for (int h = 0; h < (int) k->rows[r].size(); ++h)
                if (proc.sliceBankFile (deck, r, h, fav == 1).existsAsFile()) (fav ? favMarks : bankMarks).insert (r * 100 + h);
        }
    }
}

// a rank's look: its colour (swatches, or any colour) and its place in the list
namespace
{
struct RankColourPicker : public juce::Component, private juce::ChangeListener
{
    RankColourPicker (int rank) : r (rank)
    {
        addAndMakeVisible (sel);
        sel.setCurrentColour (ui::prefs().rowCol[r]);
        sel.addChangeListener (this);
        setSize (300, 320);
    }
    ~RankColourPicker() override { sel.removeChangeListener (this); ui::prefs().keep(); }
    void resized() override { sel.setBounds (getLocalBounds()); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { ui::prefs().rowCol[r] = sel.getCurrentColour().withAlpha (1.f); ++ui::prefs().gen; }
    int r;
    juce::ColourSelector sel { juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour | juce::ColourSelector::showColourspace };
};
}

void KitPage::addLookItems (juce::PopupMenu& m, int r)
{
    auto safe = juce::Component::SafePointer<KitPage> (this);
    auto changed = [safe] { ++ui::prefs().gen; ui::prefs().keep(); if (safe != nullptr) safe->prefsChanged(); };
    juce::PopupMenu sw;
    static const struct { const char* n; juce::uint32 c; } cols16[] {
        { "Red", 0xffe8202e }, { "Orange", 0xffff7a22 }, { "Amber", 0xffffad1e }, { "Yellow", 0xfffff03a }, { "Lime", 0xff9ae85a }, { "Green", 0xff2fd463 },
        { "Teal", 0xff1fd0b0 }, { "Cyan", 0xff35d6ff }, { "Blue", 0xff3f8cff }, { "Indigo", 0xff7a6cff }, { "Violet", 0xffb05cff }, { "Pink", 0xffff5cb8 },
        { "Rose", 0xffff8a9a }, { "White", 0xfff2f2f2 }, { "Grey", 0xff9aa0a8 } };
    for (auto& q : cols16)
    {
        juce::PopupMenu::Item it (q.n);
        it.itemID = 9000; it.colour = juce::Colour (q.c); it.isTicked = ui::prefs().rowCol[r] == juce::Colour (q.c);
        it.action = [r, c = juce::Colour (q.c), changed] { ui::prefs().rowCol[r] = c; changed(); };
        sw.addItem (it);
    }
    sw.addSeparator();
    sw.addItem ("Any colour...", [safe, r]
    {
        if (safe == nullptr) return;
        auto c = safe->cols();
        juce::CallOutBox::launchAsynchronously (guardedPopup (std::make_unique<RankColourPicker> (r)),
            safe->localAreaToGlobal (juce::Rectangle<float> (c.name, safe->rowRect (r).getY(), c.hitL - c.name, (float) safe->rowH).toNearestInt()), nullptr);
    });
    sw.addItem ("This rank's default", [r, changed] { ui::prefs().rowCol[r] = ui::UiPrefs::defaultColours()[r]; changed(); });
    sw.addItem ("Every rank's default", [changed] { ui::prefs().resetColours(); changed(); });
    m.addSectionHeader ("LOOK  " + bd::rowTitle (r));
    m.addSubMenu ("Colour", sw);
    const bool free = ! ui::prefs().locked;
    const int at = ui::prefs().posOf (r);
    juce::PopupMenu pl;
    pl.addItem ("To the top", free && at > 0, false, [r, changed] { ui::prefs().moveRank (r, 0); changed(); });
    pl.addItem ("Up", free && at > 0, false, [r, at, changed] { ui::prefs().moveRank (r, at - 1); changed(); });
    pl.addItem ("Down", free && at < bd::numRows - 1, false, [r, at, changed] { ui::prefs().moveRank (r, at + 1); changed(); });
    pl.addItem ("To the bottom", free && at < bd::numRows - 1, false, [r, changed] { ui::prefs().moveRank (r, bd::numRows - 1); changed(); });
    pl.addSeparator();
    pl.addItem ("Default order", free, false, [changed] { ui::prefs().resetOrder(); changed(); });
    m.addSubMenu ("Move (or drag its grip)", pl);
}

void KitPage::rankMenu (int r)
{
    juce::PopupMenu m;
    {
        auto k = proc.getKit (deck).getKitForGui();
        const bool can = k != nullptr && proc.getDeck (deck).getSampleForGui() != nullptr && proc.rankScanBusy.load() < 0;
        m.addItem ("Rescan " + juce::String (bd::rowNames[r]) + " only (the other ranks stay)", can, false, [this, r] { proc.rescanRank (deck, r); });
        m.addSeparator();
    }
    addLookItems (m, r);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void KitPage::sliceMenu (int r)
{
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    if (k == nullptr || k->rows[r].empty()) return;
    refreshBankMarks (true);
    const int h = juce::jlimit (0, (int) k->rows[r].size() - 1, kit.rs[r].sel.load());
    const auto hitNm = k->rows[r][(size_t) h].name;
    const bool inBank = bankMarks.count (r * 100 + h) > 0, isFav = favMarks.count (r * 100 + h) > 0;
    juce::PopupMenu m;
    m.addItem (8, "Edit slice " + hitNm + " (start, length, frequencies)...");
    m.addSeparator();
    {
        // BAND RANGE: how wide this rank's band plays (wider = more of its tone and clarity, less of a thin layer)
        auto hzTxt = [] (bd::RowBand b)
        {
            auto f = [] (float hz) { return hz >= 1000.f ? juce::String (hz / 1000.f, 1) + "k" : juce::String (juce::roundToInt (hz)); };
            if (b.hp <= 0.f && b.lp <= 0.f) return juce::String ("all");
            if (b.hp <= 0.f) return "under " + f (b.lp) + " Hz";
            if (b.lp <= 0.f) return "over " + f (b.hp) + " Hz";
            return f (b.hp) + "-" + f (b.lp) + " Hz";
        };
        const int cur = kit.rs[r].bandRange.load();
        m.addSectionHeader ("BAND RANGE  " + bd::rowTitle (r) + ": " + hzTxt (bd::bandFor (r, cur)) + (kit.bands.load() ? "" : "  (BANDS is off)"));
        juce::PopupMenu all;
        for (int rg = bd::bandRangeMin; rg <= bd::bandRangeMax; ++rg)
        {
            m.addItem (100 + rg - bd::bandRangeMin, juce::String (bd::bandRangeName (rg)) + "   " + hzTxt (bd::bandFor (r, rg)), true, cur == rg);
            all.addItem (200 + rg - bd::bandRangeMin, bd::bandRangeName (rg));
        }
        m.addSubMenu ("Every rank of this deck", all);
        m.addSeparator();
    }
    {
        // SEND TO FX BUS: the rank (or only this slice) plays through a KIT bus chain in the FX RACK
        const int rb = kit.rs[r].bus.load(), hb = kit.hitBus[r][juce::jlimit (0, bd::maxHits - 1, h)].load();
        auto busTxt = [] (int b) { return b <= 0 ? juce::String ("KIT OUT (no bus)") : "KIT " + rk::kitLetter (b - 1); };
        m.addSectionHeader ("SEND TO FX BUS  " + bd::rowTitle (r) + ": " + busTxt (rb));
        for (int b = 0; b <= bd::KitPlayer::numKitBuses; ++b) m.addItem (300 + b, "Rank > " + busTxt (b), true, rb == b);
        juce::PopupMenu one;
        one.addItem (310, "As its rank (" + busTxt (rb) + ")", true, hb < 0);
        for (int b = 0; b <= bd::KitPlayer::numKitBuses; ++b) one.addItem (311 + b, busTxt (b), true, hb == b);
        m.addSubMenu ("Only slice " + hitNm + (hb >= 0 ? "  (" + busTxt (hb) + ")" : juce::String()), one);
        m.addItem (320, "Open this rank's bus in the FX RACK", rb > 0 || hb > 0);
        m.addSeparator();
    }
    m.addSectionHeader ("SLICE BANK  " + bd::rowTitle (r) + " / " + proc.bankSongName (deck));
    m.addItem (1, inBank ? "Save " + hitNm + " to the bank again" : "Save " + hitNm + " to the bank");
    m.addItem (2, isFav ? "Remove " + hitNm + " from favourites" : "Save " + hitNm + " as a favourite");
    m.addItem (3, "Save all " + juce::String (k->rows[r].size()) + " " + bd::rowTitle (r) + " slices to the bank");
    m.addItem (4, "Save every rank's slices to the bank");
    m.addSeparator();
    m.addItem (5, "Show this slice in Finder", inBank || isFav);
    m.addItem (6, "Open the slice bank folder");
    m.addItem (7, "Open the favourites folder");
    m.addItem (9, "Open the slice bank browser...");
    m.addSeparator();
    addLookItems (m, r);
    auto c = cols();
    auto area = juce::Rectangle<float> (c.name, rowRect (r).getY(), c.hitR + 14.f - c.name, (float) rowH);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (area.toNearestInt())),
                     [safe = juce::Component::SafePointer<KitPage> (this), r, h, hitNm, isFav] (int res)
                     {
                         if (safe == nullptr || res <= 0 || res == 9000) return;   // (9000: a colour, done by its own action)
                         auto& pr = safe->proc;
                         const int d = safe->deck;
                         auto say = [&] (const juce::String& t) { safe->note = t; safe->noteUntil = juce::Time::getMillisecondCounter() + 4000; };
                         if (res >= 100 && res < 100 + bd::bandRangeMax - bd::bandRangeMin + 1)
                         {
                             const int rg = res - 100 + bd::bandRangeMin;
                             pr.getKit (d).rs[r].bandRange.store (rg);
                             say (bd::rowTitle (r) + " band: " + bd::bandRangeName (rg));
                             safe->repaint();
                             return;
                         }
                         if (res >= 300 && res <= 320)
                         {
                             auto& kt = pr.getKit (d);
                             if (res <= 304) { kt.rs[r].bus.store (res - 300); say (bd::rowTitle (r) + (res == 300 ? juce::String (": kit out, no bus") : " > KIT " + rk::kitLetter (res - 301))); }
                             else if (res == 310) { kt.hitBus[r][h].store (-1); say (hitNm + ": as its rank"); }
                             else if (res >= 311 && res <= 315) { kt.hitBus[r][h].store ((int8_t) (res - 311)); say (hitNm + (res == 311 ? juce::String (": kit out, no bus") : " > KIT " + rk::kitLetter (res - 312))); }
                             else if (res == 320)
                             {
                                 const int b = juce::jmax ((int) kt.hitBus[r][h].load(), kt.rs[r].bus.load());
                                 if (auto* ed = MeltdeckEditor::of (*safe); ed != nullptr && b > 0)
                                 { if (auto* rd = ed->getRackDrawer()) rd->setBus (rk::kitBus (d, b - 1)); ed->setRackOpen (true); }
                             }
                             safe->repaint();
                             return;
                         }
                         if (res >= 200 && res < 200 + bd::bandRangeMax - bd::bandRangeMin + 1)
                         {
                             const int rg = res - 200 + bd::bandRangeMin;
                             for (auto& q : pr.getKit (d).rs) q.bandRange.store (rg);
                             say (juce::String ("Every rank's band: ") + bd::bandRangeName (rg));
                             safe->repaint();
                             return;
                         }
                         if (res == 9)
                         {
                             if (auto* ed = MeltdeckEditor::of (*safe)) ed->showBankBrowser();
                             return;
                         }
                         if (res == 8)
                         {
                             auto* kp = safe.getComponent();
                             auto panel = std::make_unique<SliceStartPanel> (pr, d, r, h, kitRowCol[r],
                                 [kp, d, r, h] { if (kp != nullptr) kp->proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, d, r * 256 + h); });
                             auto c2 = kp->cols();
                             auto area = kp->localAreaToGlobal (juce::Rectangle<float> (c2.hitName, kp->rowRect (r).getY(), c2.hitR - c2.hitName, (float) kp->rowH).toNearestInt());
                             juce::CallOutBox::launchAsynchronously (std::move (panel), area, nullptr);
                             return;
                         }
                         if (res == 1 || (res == 2 && ! isFav))
                         {
                             auto f = pr.saveSliceToBank (d, r, h, res == 2);
                             say (f == juce::File() ? juce::String ("COULD NOT SAVE ") + hitNm
                                                    : (res == 2 ? "FAVOURITE: " : "SAVED: ") + bd::rowTitle (r) + " / " + f.getFileNameWithoutExtension());
                         }
                         else if (res == 2)
                         {
                             pr.sliceBankFile (d, r, h, true).deleteFile();   // the bank copy stays
                             say ("REMOVED FROM FAVOURITES: " + hitNm);
                         }
                         else if (res == 3) say ("SAVED " + juce::String (pr.saveRankToBank (d, r)) + " " + bd::rowTitle (r).toUpperCase() + " SLICES TO THE BANK");
                         else if (res == 4)
                         {
                             int n = 0;
                             for (int q = 0; q < bd::numRows; ++q) n += pr.saveRankToBank (d, q);
                             say ("SAVED " + juce::String (n) + " SLICES TO THE BANK");
                         }
                         else if (res == 5)
                         {
                             auto f = pr.sliceBankFile (d, r, h, isFav);
                             if (! f.existsAsFile()) f = pr.sliceBankFile (d, r, h, ! isFav);
                             f.revealToUser();
                         }
                         else if (res == 6 || res == 7)
                         {
                             auto dir = pr.getSliceBankFolder();
                             if (res == 7) dir = dir.getChildFile ("Favourites");
                             dir.createDirectory();
                             dir.revealToUser();
                         }
                         safe->refreshBankMarks (true);
                         safe->repaint();
                     });
}

void KitPage::padMenu (int pd)
{
    const int pad = slotOf (pd);   // the kit pad slot (bank * 9 + pad)
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    juce::PopupMenu m;
    m.addSectionHeader ("BANK " + bankLabel (pad / bd::numPads) + "  PAD " + juce::String (pd + 1));
    for (int r = 0; r < bd::numRows; ++r)
    {
        juce::PopupMenu sub;
        sub.addItem (1000 + r * 100, "Follow the rank's chosen slice", true, kit.padRow[pad].load() == r && kit.padHit[pad].load() == -1);
        sub.addItem (1000 + r * 100 + 90, "NEXT: each hit plays the next slice (the phrase in order)", true, kit.padRow[pad].load() == r && kit.padHit[pad].load() == bd::KitPlayer::padNextHit);
        sub.addSeparator();
        if (k != nullptr)
            for (int i = 0; i < (int) k->rows[r].size(); ++i)
                sub.addItem (1000 + r * 100 + 1 + i, k->rows[r][(size_t) i].name, true, kit.padRow[pad].load() == r && kit.padHit[pad].load() == i);
        m.addSubMenu (bd::rowNames[r], sub, true, nullptr, kit.padRow[pad].load() == r);
    }
    m.addSeparator();
    m.addItem (2, "Learn MIDI note");
    m.addItem (3, "Forget MIDI note");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (padRect (pd).toNearestInt())),
                     [safe = juce::Component::SafePointer<KitPage> (this), pad] (int res)
                     {
                         if (safe == nullptr || res <= 0) return;
                         auto& kk = safe->proc.getKit (safe->deck);
                         if (res == 2) { kk.padLearn.store (pad); safe->learnBtn.setToggleState (true, juce::dontSendNotification); }
                         else if (res == 3) kk.padMidi[pad].store (-1);
                         else if (res >= 1000)
                         {
                             kk.padRow[pad].store ((res - 1000) / 100);
                             kk.padHit[pad].store ((res - 1000) % 100 == 90 ? bd::KitPlayer::padNextHit : (res - 1000) % 100 - 1);
                             kk.padNext[pad].store (0);
                         }
                         safe->repaint();
                     });
}

void KitPage::copySel()
{
    if (! hasSel) return;
    auto& kit = proc.getKit (deck);
    const int p = kit.editPat.load();
    clip.row0 = selR0; clip.rows = selR1 - selR0 + 1; clip.steps = selS1 - selS0 + 1;
    clip.hit.assign ((size_t) (clip.rows * clip.steps), 0);
    clip.vel.assign ((size_t) (clip.rows * clip.steps), bd::defVel);
    clip.split.assign ((size_t) (clip.rows * clip.steps), 0);
    clip.semis.assign ((size_t) (clip.rows * clip.steps), 0);
    for (int r = 0; r < clip.rows; ++r)
        for (int s = 0; s < clip.steps; ++s)
        {
            clip.hit[(size_t) (r * clip.steps + s)] = kit.hitAt (p, rankAt (selR0 + r), selS0 + s);
            clip.vel[(size_t) (r * clip.steps + s)] = kit.rawAt (p, rankAt (selR0 + r), selS0 + s);
            clip.split[(size_t) (r * clip.steps + s)] = kit.splitAt (p, rankAt (selR0 + r), selS0 + s) ? 1 : 0;
            clip.semis[(size_t) (r * clip.steps + s)] = kit.semisAt (p, rankAt (selR0 + r), selS0 + s);
        }
    cursorSt = (selS1 + 1) % juce::jmax (1, totalSteps());   // past the end: the paste point wraps to the start
    cursorR = rankAt (selR0);
    repaint();
}

void KitPage::pasteAt (int step, int row)
{
    if (clip.rows == 0) return;
    proc.backup ("before paste", true);
    auto& kit = proc.getKit (deck);
    const int p = kit.editPat.load(), total = totalSteps();
    const int r0 = clip.rows == 1 ? ui::prefs().posOf (row) : clip.row0;   // (places in the list, as you see them)
    for (int r = 0; r < clip.rows; ++r)
        for (int s = 0; s < clip.steps; ++s)
        {
            const int rr = r0 + r < bd::numRows ? rankAt (r0 + r) : -1, ss = total > 0 ? (step + s) % total : -1;   // a paste past the end wraps round to bar 1
            if (rr < 0 || rr >= bd::numRows || ss < 0 || ss >= total) continue;
            kit.setStep (p, rr, ss, clip.hit[(size_t) (r * clip.steps + s)], clip.vel[(size_t) (r * clip.steps + s)]);
            if ((size_t) (r * clip.steps + s) < clip.split.size()) kit.setSplit (p, rr, ss, clip.split[(size_t) (r * clip.steps + s)] != 0 && clip.hit[(size_t) (r * clip.steps + s)] > 0);
            if ((size_t) (r * clip.steps + s) < clip.semis.size()) kit.setSemis (p, rr, ss, clip.hit[(size_t) (r * clip.steps + s)] > 0 ? clip.semis[(size_t) (r * clip.steps + s)] : 0);
        }
    hasSel = true;
    selR0 = juce::jlimit (0, bd::numRows - 1, r0); selR1 = juce::jlimit (0, bd::numRows - 1, r0 + clip.rows - 1);
    selS0 = juce::jlimit (0, total - 1, step); selS1 = juce::jlimit (0, total - 1, step + clip.steps - 1);
    cursorSt = (step + clip.steps) % juce::jmax (1, total);
    if (selS0 < pageFirst() || selS0 >= pageFirst() + vis()) { page = selS0 / juce::jmax (1, vis() / 2); manualUntil = juce::Time::getMillisecondCounter() + 4000; }
    repaint();
}

void KitPage::duplicateSel()
{
    if (! hasSel) return;
    const int after = selS1 + 1;
    copySel();
    pasteAt (after, rankAt (selR0));
}

void KitPage::deleteSel()
{
    if (! hasSel) return;
    proc.backup ("before delete steps", true);
    auto& kit = proc.getKit (deck);
    const int p = kit.editPat.load();
    for (int r = selR0; r <= selR1; ++r)
        for (int s = selS0; s <= selS1; ++s) kit.setStep (p, rankAt (r), s, 0);
    repaint();
}

bool KitPage::keyPressed (const juce::KeyPress& key)
{
    if (padView) return false;
    const bool cmd = key.getModifiers().isCommandDown(), shift = key.getModifiers().isShiftDown();
    const int kc = key.getKeyCode();
    if (cmd && (kc == 'C' || kc == 'c')) { copySel(); return true; }
    if (cmd && (kc == 'X' || kc == 'x')) { if (hasSel) { copySel(); deleteSel(); } return true; }
    if (cmd && (kc == 'V' || kc == 'v')) { pasteAt (cursorSt, cursorR); return true; }
    if (cmd && (kc == 'D' || kc == 'd')) { duplicateSel(); return true; }
    if (cmd && (kc == 'A' || kc == 'a'))
    {
        // the whole pattern, every rank (then Cmd+D doubles it, Cmd+C copies it)
        hasSel = true; selR0 = 0; selR1 = bd::numRows - 1; selS0 = 0; selS1 = juce::jmax (0, totalSteps() - 1);
        repaint();
        return true;
    }
    if (hasSel && (kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey)) { deleteSel(); return true; }
    if (hasSel && kc == juce::KeyPress::escapeKey) { hasSel = false; repaint(); return true; }
    if (cmd || key.getModifiers().isAltDown() || key.getModifiers().isCtrlDown()) return false;
    // view keys (never laptop-play keys): [ ] page, - = zoom
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (ch == '[') { pageBy (-1); return true; }
    if (ch == ']') { pageBy (1); return true; }
    if (ch == '-' || ch == '_') { setZoom (zoomBars * 2 * bd::stepsPerBar); return true; }
    if (ch == '=' || ch == '+') { setZoom (zoomBars / 2 * bd::stepsPerBar); return true; }
    // the row under the mouse: arrows change its slice, Return plays it
    const int hr = hoverRow();
    if (hr >= 0 && (kc == juce::KeyPress::leftKey || kc == juce::KeyPress::rightKey))
    {
        const int dlt = kc == juce::KeyPress::leftKey ? -1 : 1;
        if (hasSel && inSel (hr)) nudgeHits (hr, dlt);
        else setSel (hr, proc.getKit (deck).rs[hr].sel.load() + dlt, true);
        return true;
    }
    if (kc == juce::KeyPress::upKey || kc == juce::KeyPress::downKey)
    {
        // up / down: the pitch of the lit step under the mouse, or of the whole box (Shift = an octave)
        const int dlt = (kc == juce::KeyPress::upKey ? 1 : -1) * (shift ? 12 : 1);
        int r = -1, st = -1;
        const bool lit = litUnderMouse (r, st);
        if (hasSel && ! (lit && ! inBox (r, st)))
        {
            if (! lit) { r = rankAt (selR0); st = selS0; }
            nudgeSemis (r, st, dlt);
            return true;
        }
        if (lit) { nudgeSemis (r, st, dlt); return true; }
        return false;
    }
    if (hr >= 0 && kc == juce::KeyPress::returnKey) { playRow (hr); return true; }
    // letter keys: plain when the laptop KEYS are off; with Shift while they play the decks
    if (laptopKeysOn != nullptr && laptopKeysOn() && ! shift) return false;
    if (ch == 'f') { setFollow (! follow); return true; }
    if (hr >= 0)
    {
        auto& q = proc.getKit (deck).rs[hr];
        if (ch == 'm') { q.mute.store (! q.mute.load()); muteB[hr]->setToggleState (q.mute.load(), juce::dontSendNotification); repaint(); return true; }
        if (ch == 's') { q.solo.store (! q.solo.load()); soloB[hr]->setToggleState (q.solo.load(), juce::dontSendNotification); repaint(); return true; }
        if (ch == 'p') { playRow (hr); return true; }
    }
    return false;
}

void KitPage::tick()
{
    {
        const bool ok = noteValid();
        if (noteK.isEnabled() != ok) { noteK.setEnabled (ok); repaint(); }
        if (ok && ! noteK.isMouseButtonDown())
            if (const int v = proc.getKit (deck).semisAt (notePat, noteR, noteSt); v != (int) noteK.getValue()) { noteK.setValue (v, juce::dontSendNotification); repaint(); }
    }
    refreshBankMarks (false);   // a new kit or song: look up its bank marks once
    if (prefsGen != ui::prefs().gen) prefsChanged();
    auto& kit = proc.getKit (deck);
    const int st = kit.uiState.load();
    auto k = kit.getKitForGui();
    juce::String t;
    auto L = [] (int p) { return juce::String::charToString ((juce::juce_wchar) ('A' + p)); };
    if (st == 1) t = "BREAKING DOWN...";
    else if (k == nullptr) t = proc.getDeck (deck).getSampleForGui() != nullptr ? "WAITING" : "DROP A TRACK";
    else if (const int vg = rowPage(); kit.uiStepG[vg].load() >= 0)
    {
        const int pp = kit.uiPatG[vg].load();
        t = juce::String (kit.groupsSplit() ? (vg == 0 ? "DRUMS " : "MUSIC ") : "") + "PLAYING " + L (pp);
        if (kit.chain.load()) t << " " << (kit.uiRepG[vg].load() + 1) << "/" << juce::jmax (1, kit.reps[pp].load());
        if (const int c = kit.cuedG[vg].load(); c >= 0) t << "  NEXT " << L (c);
        t << "  EDIT " << L (kit.editPat.load());
    }
    else
    {
        int rows = 0, hits = 0;
        for (auto& r : k->rows) { rows += r.empty() ? 0 : 1; hits += (int) r.size(); }
        t = juce::String (k->fromStems ? "FROM STEMS" : "FROM MIX") + "  " + juce::String (rows) + " ROWS / " + juce::String (hits) + " HITS";
    }
    if (! padView)
    {
        const int bsT = juce::jmax (4, proc.getKit (deck).barSteps.load());
        const int total = totalSteps(), first = pageFirst(), bars = juce::jmax (1, total / bsT);
        const int b0 = first / bsT + 1, b1 = juce::jmin (bars, (first + vis()) / bsT);
        t = (b1 > b0 ? "BARS " + juce::String (b0) + "-" + juce::String (b1) : "BAR " + juce::String (b0)) + "/" + juce::String (bars)
            + (follow ? "  " : " HOLD  ") + t;
    }
    if (note.isNotEmpty() && juce::Time::getMillisecondCounter() < noteUntil) t = note;
    status.setText (t, juce::dontSendNotification);
    if (drag == Drag::none && dragInfo.isNotEmpty() && ! isMouseOver (true)) dragInfo.clear();
    const int first = pageFirst();
    page = first / juce::jmax (1, vis() / 2);   // (page counts halves of the view)
    if (lenCombo.getSelectedId() != kit.lenIdx[kit.editPat.load()].load() + 1)
        lenCombo.setSelectedId (kit.lenIdx[kit.editPat.load()].load() + 1, juce::dontSendNotification);
    if (nrCombo.getSelectedId() != kit.nrRate.load() + 1) nrCombo.setSelectedId (kit.nrRate.load() + 1, juce::dontSendNotification);
    chainBtn.setToggleState (kit.chain.load(), juce::dontSendNotification);
    if (cueCombo.getSelectedId() != kit.cueQ.load() + 1) cueCombo.setSelectedId (kit.cueQ.load() + 1, juce::dontSendNotification);
    recBtn.setToggleState (kit.padRec.load(), juce::dontSendNotification);
    if (! nrCombo.isPopupActive() && nrCombo.getSelectedId() != kit.padLen.load() + 1) nrCombo.setSelectedId (kit.padLen.load() + 1, juce::dontSendNotification);
    for (int i = 0; i < bd::numPadBanks; ++i)
    {
        bankBtns[i].setToggleState (i == kit.padBank.load(), juce::dontSendNotification);
        if (bankBtns[i].getButtonText() != bankLabel (i)) bankBtns[i].setButtonText (bankLabel (i));   // a session load / duplicate
    }
    padKeysBtn.setToggleState (padKeysOn (proc), juce::dontSendNotification);
    fullBtn.setToggleState (kit.fullLevel.load(), juce::dontSendNotification);
    eraseBtn.setToggleState (kit.erase.load(), juce::dontSendNotification);
    learnBtn.setToggleState (kit.padLearn.load() >= 0, juce::dontSendNotification);
    // knobs / M / S follow the processor's state (a session load, another view)
    for (int r = 0; r < bd::numRows; ++r)
    {
        auto& q = kit.rs[r];
        std::atomic<float>* vals[] { &q.vol, &q.pitch, &q.attack, &q.sustain, &q.low, &q.mid, &q.high };
        for (int kk = 0; kk < 7; ++kk)
        {
            auto* kn = knobs[r * 7 + kk];
            if (! kn->isMouseButtonDown() && std::abs (kn->getValue() - vals[kk]->load()) > 1e-4) kn->setValue (vals[kk]->load(), juce::dontSendNotification);
        }
        std::atomic<float>* fv[] { &q.rev, &q.revSize, &q.dly, &q.dlyTime, &q.drive, &q.crush, &q.filt, &q.chop, &q.glitch };
        for (int kk = 0; kk < numFxKnobs; ++kk)
        {
            auto* kn = fxKnobs[r * numFxKnobs + kk];
            if (! kn->isMouseButtonDown() && std::abs (kn->getValue() - fv[kk]->load()) > 1e-4) kn->setValue (fv[kk]->load(), juce::dontSendNotification);
        }
        muteB[r]->setToggleState (q.mute.load(), juce::dontSendNotification);
        soloB[r]->setToggleState (q.solo.load(), juce::dontSendNotification);
        revB[r]->setToggleState (q.backward.load(), juce::dontSendNotification);
        swB[r]->setToggleState (q.swing.load(), juce::dontSendNotification);
        if (r == 0 && ! swingBox.isPopupActive()) swingBox.setSelectedId (juce::roundToInt (kit.swing.load() * 100.f) + (kit.swingGrid.load() == 1 ? 100 : 0), juce::dontSendNotification);
        if (r == 0) bandsBtn.setToggleState (kit.bands.load(), juce::dontSendNotification);
        const bool has = k != nullptr && ! k->rows[r].empty();
        for (int kk = 0; kk < 7; ++kk) knobs[r * 7 + kk]->setAlpha (has ? 1.f : 0.3f);
        for (int kk = 0; kk < numFxKnobs; ++kk) fxKnobs[r * numFxKnobs + kk]->setAlpha (has ? 1.f : 0.3f);
        playB[r]->setVisible (false);
        diceB[r]->setEnabled (has);
    }
    prevBtn.setEnabled (totalSteps() > vis());
    nextBtn.setEnabled (totalSteps() > vis());
    followBtn.setToggleState (follow, juce::dontSendNotification);
    copyBtn.setEnabled (hasSel);
    dupBtn.setEnabled (hasSel);
    pasteBtn.setEnabled (clip.rows > 0);
    if (padView) { repaint(); return; }
    // the moving parts: the header and the rank names (levels) each frame. The steps (up to 12 x 256 of them) only when
    // something there changed: the playhead, the view, a mute, an edit from elsewhere
    const auto c = cols();
    repaint (0, 0, getWidth(), headH);
    repaint (0, headH, (int) std::ceil (c.grid) - 1, getHeight() - headH - inspH);
    juce::uint64 sig = 1469598103934665603ull;
    auto mix = [&sig] (juce::uint64 v) { sig = (sig ^ v) * 1099511628211ull; };
    {
        // the strip's words follow its knobs
        const int nk = fxBank ? numFxKnobs : 7;
        for (int kk = 0; kk < nk; ++kk)
        {
            auto* kn = fxBank ? fxKnobs[insp * numFxKnobs + kk] : knobs[insp * 7 + kk];
            mix ((juce::uint64) (juce::int64) std::llround (kn->getValue() * 1000.0) * 2u + (kn->isMouseOverOrDragging() ? 1u : 0u));
        }
        mix ((juce::uint64) insp);
        if (sig != stripSig) { stripSig = sig; repaint (getLocalBounds().removeFromBottom (inspH)); }
        sig = 1469598103934665603ull;
    }
    const int ep = kit.editPat.load();
    mix ((juce::uint64) first); mix ((juce::uint64) vis()); mix ((juce::uint64) ep); mix ((juce::uint64) totalSteps()); mix ((juce::uint64) (size_t) k.get());
    for (int q = 0; q < 2; ++q) mix ((juce::uint64) (kit.uiPatG[q].load() == ep ? kit.uiStepG[q].load() + 2 : 1));
    mix (proc.apvts.getRawParameterValue (Params::d (deck, "kit"))->load() > 0.5f ? 1 : 0);
    for (int r = 0; r < bd::numRows; ++r)
    {
        mix ((kit.rs[r].mute.load() ? 1u : 0u) | (kit.rs[r].solo.load() ? 2u : 0u) | (kit.rs[r].backward.load() ? 4u : 0u));
        if (onPage (r)) for (int q = first; q < juce::jmin (totalSteps(), first + vis()); ++q) mix ((juce::uint64) kit.hitAt (ep, r, q) * 256u + (juce::uint64) kit.rawAt (ep, r, q) + (kit.splitAt (ep, r, q) ? 65536u : 0u) + (juce::uint64) (kit.semisAt (ep, r, q) + 64) * 131072u);
    }
    if (sig != gridSig) { gridSig = sig; repaint ((int) c.grid - 1, headH, getWidth(), getHeight() - headH - inspH); }
}

void KitPage::paint (juce::Graphics& g)
{
    refreshDragOptsTip();
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    auto c = cols();
    const bool on = proc.apvts.getRawParameterValue (Params::d (deck, "kit"))->load() > 0.5f;
    const int ep = kit.editPat.load();
    const int vs = vis();
    const int total = totalSteps(), first = pageFirst(), count = juce::jmin (vs, total - first);
    const int vg = rowPage();
    // each rank shows the playhead of its own group (DRUMS and MUSIC can play different patterns)
    const int playingG[2] { kit.uiPatG[0].load() == ep ? kit.uiStepG[0].load() : -1, kit.uiPatG[1].load() == ep ? kit.uiStepG[1].load() : -1 };
    const int playing = playingG[vg];
    const float cw = c.gridW / (float) vs;
    const auto now = juce::Time::getMillisecondCounter();

    // pattern buttons A-D: filled = editing, glow = playing, blinking = cued next, bar = has notes, xN = chain count
    for (int p = 0; p < bd::numPats; ++p)
    {
        auto b = patRect (p);
        const bool isPlay = (kit.uiStepG[0].load() >= 0 && kit.uiPatG[0].load() == p) || (kit.uiStepG[1].load() >= 0 && kit.uiPatG[1].load() == p),
                   cued = kit.cuedG[0].load() == p || kit.cuedG[1].load() == p;
        g.setColour (p == ep ? col : ck::inkC);
        g.fillRoundedRectangle (b, 3.f);
        if (isPlay) ck::glowRect (g, b.reduced (1.f), ck::phos, 0.55f);
        if (cued && (now / 250) % 2 == 0) { g.setColour (ck::paper); g.drawRoundedRectangle (b.reduced (0.5f), 3.f, 1.5f); }
        else { g.setColour (ck::slateHi.withAlpha (0.6f)); g.drawRoundedRectangle (b.reduced (0.5f), 3.f, 1.f); }
        g.setColour (p == ep ? ink : (isPlay ? ck::phos : ck::stencil));
        g.setFont (ck::mono (12.f));
        fitText (g, juce::String::charToString ((juce::juce_wchar) ('A' + p)), b.withTrimmedBottom (4.f), juce::Justification::centred);
        if (kit.patternHasNotes (p)) { g.setColour ((p == ep ? ink : col).withAlpha (0.8f)); g.fillRect (b.getX() + 6.f, b.getBottom() - 4.f, b.getWidth() - 12.f, 2.f); }
        if (kit.chain.load())
        {
            g.setFont (ck::mono (7.5f));
            g.setColour (p == ep ? ink : ck::lime);
            fitText (g, juce::String::charToString (0xd7) + juce::String (kit.reps[p].load()), b.reduced (2.f, 1.f), juce::Justification::topRight);
        }
    }

    // header line 3: bar readout, knob names over the chain
    g.setFont (ck::mono (9.f));
    g.setColour (ck::stencil);
    const float ly = 53.f;
    if (! padView)
    {
        const int bsP = juce::jmax (4, kit.barSteps.load());
        const int bars = total / bsP;
        const int b0 = first / bsP + 1, b1 = juce::jmin (bars, (first + vs) / bsP);
        juce::String rd = (b1 > b0 ? "BARS " + juce::String (b0) + "-" + juce::String (b1) : "BAR " + juce::String (b0)) + " / " + juce::String (bars)
                        + (follow ? "" : "  HOLD");
        juce::ignoreUnused (rd);   // the bar readout is in the status line (left of the grid)
        // the bar strip: the whole pattern, the part on screen lit. Swipe or scroll over it, click or drag in it: the view moves
        auto strip = posStrip();
        const bool hot = stripHot || stripDrag;
        g.setColour (ck::inkC); g.fillRoundedRectangle (strip, 3.f);
        g.setColour (col.withAlpha (hot ? 0.75f : 0.55f));
        g.fillRoundedRectangle (strip.getX() + strip.getWidth() * first / (float) total, strip.getY(), strip.getWidth() * count / (float) total, strip.getHeight(), 3.f);
        g.setColour (hot ? ck::paper.withAlpha (0.8f) : ck::slateHi.withAlpha (0.7f)); g.drawRoundedRectangle (strip.reduced (0.5f), 3.f, 1.f);
        // a tick at every bar of the pattern
        g.setColour (ck::paper.withAlpha (0.18f));
        for (int st = bsP; st < total; st += bsP) g.fillRect (strip.getX() + strip.getWidth() * st / (float) total, strip.getY() + 2.f, 1.f, strip.getHeight() - 4.f);
        // bar numbers over the bars on screen
        g.setFont (ck::mono (9.5f));
        for (int st = first; st < first + count; st += bsP)
        {
            const float x = c.grid + c.gridW * (st - first) / (float) vs;
            auto nb = juce::Rectangle<float> (x, strip.getY(), 17.f, strip.getHeight());
            g.setColour (ck::inkC); g.fillRect (nb);
            g.setColour (juce::Colours::white.withAlpha (0.9f)); g.drawText (juce::String (st / bsP + 1), nb, juce::Justification::centred, false);
        }
        if (playing >= 0) { g.setColour (ck::paper); g.fillRect (strip.getX() + strip.getWidth() * playing / (float) total, strip.getY() - 1.f, 2.f, strip.getHeight() + 2.f); }
    }
    g.setColour (ck::stencil);
    fitText (g, "DK", juce::Rectangle<float> (c.dk - 2.f, ly - 2.f, 24.f, 11.f), juce::Justification::centred);
    fitText (g, "M", juce::Rectangle<float> (c.m, ly - 2.f, 20.f, 11.f), juce::Justification::centred);
    fitText (g, "S", juce::Rectangle<float> (c.s, ly - 2.f, 20.f, 11.f), juce::Justification::centred);
    fitText (g, "HIT", juce::Rectangle<float> (c.hitL, ly - 2.f, 60.f, 11.f), juce::Justification::centredLeft);

    bool anySolo = false;
    for (auto& q : kit.rs) anySolo |= q.solo.load();
    const bool tiny = cw < 8.f;   // 8 or 16 bars on screen: plain bright bars, no frames (they would hide the notes)
    for (int q = pageR0(); q < pageR1(); ++q)
    {
        const int r = rankAt (q);
        auto rr = rowRect (r);
        auto rc = kitRowCol[r];
        const bool has = k != nullptr && ! k->rows[r].empty();
        const bool audible = has && ! kit.rs[r].mute.load() && (! anySolo || kit.rs[r].solo.load());
        if (q % 2 == 0) { g.setColour (ck::inkC.withAlpha (0.25f)); g.fillRect (rr); }
        if (r == insp) { g.setColour (rc.withAlpha (0.16f)); g.fillRect (rr.withRight (c.grid - 2.f)); g.setColour (rc); g.fillRect (c.grid - 4.f, rr.getY() + 3.f, 2.f, rr.getHeight() - 6.f); }
        // the grip: three lines; drag it to move the rank up or down the list
        g.setColour (drag == Drag::order && dragRow == r ? rc : ck::stencil.withAlpha (0.55f));
        for (int gl = -1; gl <= 1; ++gl) g.fillRect (c.grip + 2.f, rr.getCentreY() + gl * 4.f - 0.5f, 7.f, 1.5f);
        // name + level
        const float lvl = juce::jlimit (0.f, 1.f, kit.uiRowLevel[r].load() * 1.6f);
        auto nm = juce::Rectangle<float> (c.name + 2.f, rr.getY() + 2.f, c.hitL - c.name - 5.f, rr.getHeight() - 4.f);
        g.setColour (ck::inkC); g.fillRoundedRectangle (nm, 3.f);
        if (lvl > 0.02f && audible) ck::glowRect (g, nm.withWidth (nm.getWidth() * lvl), rc, 0.5f * lvl + 0.2f);
        g.setColour (has ? (audible ? rc : rc.withAlpha (0.45f)) : ck::stencil.withAlpha (0.35f));
        g.setFont (ck::mono (9.5f));
        fitText (g, bd::rowNames[r], nm.reduced (4.f, 0.f), juce::Justification::centredLeft);
        if (proc.uiRankPreview[deck].load() == r) { g.setColour (rc); g.drawRoundedRectangle (nm, 3.f, 1.6f); }   // playing through
        if (const int rb = kit.rs[r].bus.load(); rb > 0)
        {
            // FX BUS tag: the KIT bus this rank plays through (glows while that bus's chain works)
            auto tg = nm.removeFromRight (12.f).reduced (1.f, 2.f);
            float act = 0.f;
            for (int q = 0; q < rk::numSlots; ++q) act = juce::jmax (act, proc.rack.uiLevel[rk::kitBus (deck, rb - 1)][q].load());
            g.setColour (crt::phos.withAlpha (0.18f + 0.6f * act)); g.fillRoundedRectangle (tg, 2.f);
            g.setColour (crt::phos); g.setFont (ck::mono (8.f));
            fitText (g, rk::kitLetter (rb - 1), tg, juce::Justification::centred);
        }
        // hit selector: < name >   (click the name for the whole list)
        auto lcd = juce::Rectangle<float> (c.hitName, rr.getY() + 2.f, c.hitR - c.hitName, rr.getHeight() - 4.f);
        g.setColour (ck::screen); g.fillRect (lcd);
        g.setColour (ck::slateLo); g.drawRect (lcd, 1.f);
        g.setColour (has ? ck::stencil : ck::stencil.withAlpha (0.25f));
        g.setFont (ck::mono (11.f));
        fitText (g, "<", juce::Rectangle<float> (c.hitL, rr.getY(), 14.f, rr.getHeight()), juce::Justification::centred);
        fitText (g, ">", juce::Rectangle<float> (c.hitR, rr.getY(), 14.f, rr.getHeight()), juce::Justification::centred);
        g.setFont (ck::mono (9.5f));
        if (has)
        {
            const int sel = juce::jlimit (0, (int) k->rows[r].size() - 1, kit.rs[r].sel.load());
            // the slice number always shows: the name gets the room left of it (and of the bank mark)
            const auto cnt = juce::String (sel + 1) + "/" + juce::String (k->rows[r].size());
            const float cw = ck::mono (9.5f).getStringWidthFloat (cnt);
            g.setColour (ck::phos);
            fitText (g, k->rows[r][(size_t) sel].name, lcd.reduced (4.f, 0.f).withTrimmedRight (cw + 12.f), juce::Justification::centredLeft);
            g.setColour (ck::phos.withAlpha (0.85f));
            fitText (g, cnt, lcd.reduced (4.f, 0.f), juce::Justification::centredRight);
            // SLICE BANK marks, left of the count: a star = favourite, a dot = in the bank
            const float mx = lcd.getRight() - 6.f - ck::mono (9.5f).getStringWidthFloat (cnt) - 6.f, my = lcd.getCentreY();
            if (favMarks.count (r * 100 + sel) > 0)
            {
                juce::Path st;
                st.addStar ({ mx, my }, 5, 1.6f, 4.2f, 0.f);
                g.setColour (ck::phos); g.fillPath (st);
            }
            else if (bankMarks.count (r * 100 + sel) > 0) { g.setColour (ck::phos.withAlpha (0.7f)); g.fillEllipse (mx - 1.8f, my - 1.8f, 3.6f, 3.6f); }
        }
        else
        {
            g.setColour (ck::stencil.withAlpha (0.3f));
            fitText (g, kit.uiState.load() == 1 ? "..." : "--", lcd.reduced (4.f, 0.f), juce::Justification::centredLeft);
        }
        if (padView) continue;
        // NOTE TRAILS: how long each note sounds, as a faded band over the empty steps after it (to the next note)
        const double secStep = 15.0 / juce::jmax (20.0, proc.uiBpm.load());
        auto noteSteps = [&] (int stp) -> double
        {
            const int hv = kit.hitAt (ep, r, stp);
            if (! has || hv <= 0) return 0.0;
            const auto& hh = k->rows[r][(size_t) (hv - 1) % k->rows[r].size()];
            double dur = hh.len / juce::jmax (1.0, k->src->sampleRate) / kit.fitFor (proc.uiBpm.load());
            const float su = kit.rs[r].sustain.load();
            if (su < bd::susNatural - 0.01f) { const float xs = juce::jmax (0.f, su) / bd::susNatural; dur *= 0.04 + 0.96 * xs * xs; }
            else if (su > bd::susNatural + 0.01f) dur = juce::jmax (dur, secStep * std::pow (64.0, (su - bd::susNatural) / (1.0 - bd::susNatural)));
            return dur / secStep;
        };
        double trSt = -1.0, trEnd = -1.0;
        float trVel = 1.f;
        for (int b = first - 1; b >= juce::jmax (0, first - 128); --b)   // a note before the view can trail into it
            if (kit.hitAt (ep, r, b) != 0) { trSt = b; trEnd = b + noteSteps (b); trVel = (float) kit.velAt (ep, r, b) / 127.f; break; }
        // steps: brightness = velocity, the number = which hit plays
        for (int kk = 0; kk < vs; ++kk)
        {
            const int st = first + kk;
            auto cell = cellRect (r, kk);
            if (st >= total) { g.setColour (ck::inkC.withAlpha (0.4f)); g.fillRect (cell); continue; }
            if (kit.hitAt (ep, r, st) != 0) { trSt = st; trEnd = st + noteSteps (st); trVel = (float) kit.velAt (ep, r, st) / 127.f; }
            const float trCov = trSt >= 0.0 && st > trSt ? (float) juce::jlimit (0.0, 1.0, trEnd - st) : 0.f;
            const float trFade = trCov > 0.f ? (float) (1.0 - (st - trSt) / juce::jmax (1.0, trEnd - trSt)) : 0.f;
            const int v = kit.hitAt (ep, r, st);
            const float vel = v != 0 ? (float) kit.velAt (ep, r, st) / 127.f : 1.f;
            const bool beat = st % 4 == 0;
            const juce::Colour sc = (has ? rc : ck::stencil).withAlpha (on && audible ? 1.f : 0.45f);
            // velocity shows in the colour: a quiet note is dim and grey-ish, a loud one bright and full colour
            auto velCol = [vel] (juce::Colour c)
            {
                return c.withSaturation (c.getSaturation() * (0.15f + 0.85f * std::pow (vel, 0.8f)))
                        .withMultipliedBrightness (0.28f + 0.87f * vel);
            };
            if (tiny)
            {
                const bool evenBeat = ((st / 4) & 1) == 0;
                g.setColour (v != 0 ? velCol (sc) : (evenBeat ? ck::slateShade : ck::inkC).withAlpha (beat ? 0.95f : 0.7f));
                g.fillRect (v != 0 ? cell.expanded (0.5f, 0.f) : cell);
            }
            else if (skin.skin == cockpit)
                drawCockpitStep (g, cell, v != 0, v != 0 ? velCol (sc) : sc, beat, false);
            else
            {
                g.setColour (v != 0 ? velCol (rc) : juce::Colour (beat ? 0xff3a3f4a : 0xff2a2e36));
                g.fillRoundedRectangle (cell, 2.f);
            }
            if (v == 0 && trCov > 0.f && has)
            {
                // the trail: fades along the note's length, brighter for a louder note
                const float a = (0.10f + 0.30f * trVel) * (0.35f + 0.65f * trFade) * (on && audible ? 1.f : 0.5f);
                g.setColour (rc.withAlpha (a));
                auto band = cell.withTrimmedTop (cell.getHeight() * 0.22f).withTrimmedBottom (cell.getHeight() * 0.22f);
                g.fillRect (band.withX (band.getX() - 2.f).withWidth (band.getWidth() * trCov + 2.f));
            }
            if (v != 0)
            {
                // velocity bar along the bottom of the step
                if (! tiny)
                {
                g.setColour (ck::inkC.withAlpha (0.7f));
                g.fillRect (cell.getX() + 1.f, cell.getBottom() - 3.f, cell.getWidth() - 2.f, 2.f);
                g.setColour (ck::paper.withAlpha (0.85f));
                g.fillRect (cell.getX() + 1.f, cell.getBottom() - 3.f, (cell.getWidth() - 2.f) * vel, 2.f);
                }
                if (kit.revAt (ep, r, st) != kit.rs[r].backward.load())
                {
                    // reversed: a small left-pointing wedge in the top-left corner
                    juce::Path w;
                    const float sz = juce::jmin (6.f, cell.getHeight() * 0.45f), x0 = cell.getX() + 1.5f, y0 = cell.getY() + 1.5f;
                    w.addTriangle (x0, y0 + sz * 0.5f, x0 + sz, y0, x0 + sz, y0 + sz);
                    g.setColour (ck::paper);
                    g.fillPath (w);
                }
                if (kit.splitAt (ep, r, st))
                {
                    // split: two 1/32 notes, shown as a gap down the middle
                    g.setColour (ck::inkC);
                    g.fillRect (cell.getCentreX() - (cw > 8.f ? 1.f : 0.5f), cell.getY(), cw > 8.f ? 2.f : 1.f, cell.getHeight() - 3.f);
                }
                const int sem = kit.semisAt (ep, r, st);
                const bool pitchView = pitchBtn.getToggleState();
                if (sem != 0)
                {
                    // the step's pitch: a line, higher = up, lower = down (the middle = 0)
                    const float half = cell.getHeight() * 0.5f - 2.f, up = juce::jlimit (-1.f, 1.f, (float) sem / 12.f);   // an octave = the edge
                    const float y = cell.getCentreY() - 1.f - (up > 0.f ? juce::jmax (2.f, up * half) : juce::jmin (-2.f, up * half));
                    if (tiny) { g.setColour (ck::inkC); g.fillRect (cell.getX() - 0.5f, y - 1.f, cell.getWidth() + 1.f, 4.f); g.setColour (juce::Colours::white); g.fillRect (cell.getX() - 0.5f, y, cell.getWidth() + 1.f, 2.f); }
                    else if (! pitchView)
                    {
                        juce::Path a;   // a small arrow in the top-right corner
                        const float sz = juce::jmin (5.f, cell.getWidth() * 0.4f), x1 = cell.getRight() - 1.f, y0 = cell.getY() + 1.f;
                        if (sem > 0) a.addTriangle (x1 - sz, y0 + sz, x1, y0 + sz, x1 - sz * 0.5f, y0);
                        else a.addTriangle (x1 - sz, y0, x1, y0, x1 - sz * 0.5f, y0 + sz);
                        g.setColour (juce::Colours::white); g.fillPath (a);
                    }
                }
                if (pitchView && cw >= 10.f)
                {
                    g.setColour (ck::inkC.withAlpha (sem != 0 ? 1.f : 0.55f));
                    g.setFont (ck::mono (juce::jlimit (7.f, 12.f, cw * (std::abs (sem) > 9 ? 0.42f : 0.5f))));
                    g.drawFittedText (signedNum (sem), cell.withTrimmedBottom (2.f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
                }
                else if (has && k->rows[r].size() > 1 && cw >= 10.f)
                {
                    g.setColour (ck::inkC);
                    g.setFont (ck::mono (juce::jlimit (7.f, 13.f, cw * 0.5f)));
                    fitText (g, juce::String (v), cell.withTrimmedBottom (2.f), juce::Justification::centred);
                }
            }
            if (st == playingG[bd::groupOf (r)])
            {
                g.setColour (ck::paper.withAlpha (0.85f));
                ck::brackets (g, cell.expanded (1.f, 2.f), 3.f, 1.2f);
            }
            if (ck::daylight && v == 0 && ((st / 4) & 1) != 0)
            {
                // Skinny Cream: every other beat (4 steps) is a lighter band, so the beats read at a glance
                g.setColour (ck::slateLit.withAlpha (0.28f));
                g.fillRect (cell.reduced (1.f));
            }
            const bool barLine = st % juce::jmax (4, kit.barSteps.load()) == 0;
            if (kk > 0 && (barLine || (ck::daylight && st % 4 == 0)))
            {
                const float gapX = cell.getX() - (cw > 14.f ? 1.5f : 1.f);
                if (ck::daylight)
                {
                    // Skinny Cream: a dark line each beat, a heavier one each bar
                    const float w = barLine ? 2.f : 1.f;
                    g.setColour (juce::Colour (0xff3a2a1c).withAlpha (barLine ? 0.95f : 0.6f));
                    g.fillRect (gapX - w * 0.5f, rr.getY(), w, rr.getHeight());
                }
                else
                {
                    g.setColour (ck::stencil.withAlpha (tiny ? 0.8f : 0.5f));
                    g.fillRect (gapX - 0.5f, rr.getY() + (tiny ? 0.f : 1.f), 1.f, rr.getHeight() - (tiny ? 0.f : 2.f));
                }
            }
        }
    }

    // where a dragged rank will land
    if (drag == Drag::order && orderTo >= 0)
    {
        const float y = (float) headH + (juce::jlimit (pageR0(), pageR1(), orderTo) - pageR0()) * rowH;
        g.setColour (ck::orange); g.fillRect (c.grip, y - 1.5f, (float) getWidth() - c.grip, 3.f);
    }
    // the strip for the picked rank
    {
        auto st = getLocalBounds().removeFromBottom (inspH).withTrimmedTop (4).toFloat();
        const auto rc = kitRowCol[insp];
        const bool has = k != nullptr && ! k->rows[insp].empty();
        g.setColour (ck::inkC.withAlpha (ck::daylight ? 0.12f : 0.55f)); g.fillRoundedRectangle (st, 4.f);
        g.setColour (rc); g.fillRoundedRectangle (st.withWidth (5.f), 2.f);
        g.setFont (ck::mono (12.5f));
        fitText (g, bd::rowNames[insp], st.withTrimmedLeft (14.f).withWidth (112.f), juce::Justification::centredLeft);
        auto lcd = inspPrev.getBounds().toFloat().withX ((float) inspPrev.getRight() + 2.f).withRight ((float) inspNext.getX() - 2.f);
        g.setColour (ck::screen); g.fillRect (lcd); g.setColour (ck::slateLo); g.drawRect (lcd, 1.f);
        g.setFont (ck::mono (10.5f)); g.setColour (ck::phos.withAlpha (has ? 1.f : 0.35f));
        if (has)
        {
            const int sel = juce::jlimit (0, (int) k->rows[insp].size() - 1, kit.rs[insp].sel.load());
            fitText (g, k->rows[insp][(size_t) sel].name, lcd.reduced (5.f, 0.f).withTrimmedRight (32.f), juce::Justification::centredLeft);
            fitText (g, juce::String (sel + 1) + "/" + juce::String ((int) k->rows[insp].size()), lcd.reduced (5.f, 0.f), juce::Justification::centredRight);
        }
        else fitText (g, "no slices", lcd.reduced (5.f, 0.f), juce::Justification::centredLeft);
        const int nk = fxBank ? numFxKnobs : 7;
        const float kw = inspKnobs.getWidth() / (float) nk;
        // each knob's name and value, in words you can read; the one under the mouse is lit
        for (int kk = 0; kk < nk; ++kk)
        {
            const auto* kn = fxBank ? fxKnobs[insp * numFxKnobs + kk] : knobs[insp * 7 + kk];
            const bool hot = kn->isMouseOverOrDragging();
            auto tr = juce::Rectangle<float> (inspKnobs.getX() + kk * kw, st.getCentreY() - 15.f, kw, 30.f).withLeft ((float) kn->getRight() + 2.f).withTrimmedRight (2.f);
            if (hot) { g.setColour (rc.withAlpha (0.2f)); g.fillRoundedRectangle (tr.expanded (2.f, 3.f), 3.f); }
            g.setColour (ck::stencil); g.setFont (ck::mono (9.5f));
            g.drawFittedText ((fxBank ? kitFxNames : kitKnobNames)[kk], tr.removeFromTop (13.f).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
            g.setColour (ck::daylight ? ck::inkC : ck::phos); g.setFont (ck::mono (12.f));
            g.drawFittedText (const_cast<Knob*> (kn)->getTextFromValue (kn->getValue()), tr.toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
        }
        if (! padView && ! noteArea.isEmpty())
        {
            // NOTE PITCH: its name, the note's pitch (and note name), or how to pick one
            const bool ok = noteValid();
            auto tr = noteArea.toFloat().withLeft ((float) noteK.getRight() + 3.f).withSizeKeepingCentre (noteArea.getRight() - noteK.getRight() - 3.f, 30.f);
            if (noteK.isMouseOverOrDragging()) { g.setColour (ck::orange.withAlpha (0.2f)); g.fillRoundedRectangle (tr.expanded (2.f, 3.f), 3.f); }
            g.setColour (ok ? ck::orange : ck::stencil); g.setFont (ck::mono (9.5f));
            g.drawFittedText ("NOTE PITCH", tr.removeFromTop (13.f).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
            g.setColour (ok ? (ck::daylight ? ck::inkC : ck::phos) : ck::stencil); g.setFont (ck::mono (ok ? 12.f : 9.5f));
            juce::String vt = ok ? semisInfo (noteR, noteSt).replace ("PITCH ", "") : juce::String ("click a note");
            if (ok) vt = vt.contains (" =") ? vt.replaceFirstOccurrenceOf (" =", " st =") : vt + " st";
            g.drawFittedText (vt, tr.toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
            // a thin line splits NOTE (one note) from the rank's own knobs (whole row)
            g.setColour (ck::stencil.withAlpha (0.35f));
            g.fillRect ((float) noteArea.getRight() + 2.f, (float) noteArea.getY() + 8.f, 1.f, (float) noteArea.getHeight() - 16.f);
        }
    }

    // DUCK whips: a cable from each ducked rank's handle to the rank it ducks under
    for (int q = pageR0(); q < pageR1(); ++q)
    {
        const int r = rankAt (q);
        const auto a = whipEnd (r);
        const int ds = kit.rs[r].duckSrc.load();
        const bool linked = ds >= 0 && ds < bd::numRows && ds != r;
        const float dv = juce::jlimit (0.f, 1.f, kit.uiDuck[r].load());
        auto knob = juce::Rectangle<float> (9.f, 9.f).withCentre (a);
        if (linked) ck::glowRect (g, knob.expanded (2.f), kitRowCol[r], 0.15f + 0.8f * dv);
        g.setColour (linked ? kitRowCol[r] : ck::slateHi.withAlpha (0.6f));
        if (linked) g.fillEllipse (knob); else g.drawEllipse (knob.reduced (0.5f), 1.2f);
        g.setColour (ck::inkC); g.fillEllipse (juce::Rectangle<float> (3.f, 3.f).withCentre (a));
    }
    auto cable = [&] (juce::Point<float> a, juce::Point<float> b, juce::Colour cc, float w)
    {
        const auto p = whipPath (a, b);
        g.setColour (ck::inkC.withAlpha (0.8f)); g.strokePath (p, juce::PathStrokeType (w + 2.f));
        g.setColour (cc); g.strokePath (p, juce::PathStrokeType (w));
    };
    for (int r = 0; r < bd::numRows; ++r)
        if (const int ds = kit.rs[r].duckSrc.load(); ds >= 0 && ds < bd::numRows && ds != r && ! (drag == Drag::whip && dragRow == r))
        {
            // a link to a rank on the other page runs to the page edge, with that rank's name there
            if (! onPage (r) && ! onPage (ds)) continue;
            const float edgeY = posOf (r) < pageR0() || posOf (ds) < pageR0() ? (float) headH + 2.f : (float) (headH + (pageR1() - pageR0()) * rowH) - 2.f;
            const auto a = onPage (r) ? whipEnd (r) : juce::Point<float> (whipEnd (ds).x + 14.f, edgeY);
            const auto b = onPage (ds) ? whipEnd (ds) : juce::Point<float> (whipEnd (r).x + 14.f, edgeY);
            cable (a, b, kitRowCol[r].withAlpha (0.85f), 1.6f);   // the colour of the rank it comes from
            if (! onPage (r) || ! onPage (ds))
            {
                const int other = onPage (r) ? ds : r;
                const auto e = onPage (r) ? b : a;
                g.setFont (ck::mono (8.f)); g.setColour (kitRowCol[other]);
                fitText (g, bd::rowNames[other], juce::Rectangle<float> (e.x - 74.f, e.y - (edgeY > headH + 10.f ? 11.f : 1.f), 70.f, 10.f), juce::Justification::centredRight);
            }
        }
    if (drag == Drag::whip && dragRow >= 0)
    {
        const int tr = rowAt (whipPos.y);
        const bool ok = tr >= 0 && tr != dragRow;
        auto end = ok ? whipEnd (tr) : whipPos;
        // its rank is on the other page now (the page changed while dragging): it starts at the page edge
        const auto start = onPage (dragRow) ? whipEnd (dragRow)
                                            : juce::Point<float> (whipEnd (rankAt (pageR0())).x + 14.f, posOf (dragRow) < pageR0() ? (float) headH + 2.f
                                                                                                         : (float) (headH + (pageR1() - pageR0()) * rowH) - 2.f);
        cable (start, end, ok ? kitRowCol[dragRow] : ck::stencil, 2.f);
        juce::String t = ok ? juce::String (bd::rowNames[dragRow]) + " DUCKS UNDER " + bd::rowNames[tr] : juce::String ("DROP ON A RANK (OFF HERE)");
        g.setFont (ck::mono (9.5f));
        auto tip = juce::Rectangle<float> (end.x + 24.f, end.y - 8.f, 220.f, 16.f);
        g.setColour (ck::inkC.withAlpha (0.92f)); g.fillRoundedRectangle (tip, 3.f);
        g.setColour (ok ? kitRowCol[tr] : ck::stencil); fitText (g, t, tip, juce::Justification::centred);
    }

    if (! padView)
    {
        // the cursor (paste point) and the selection box
        if (cursorSt >= first && cursorSt < first + vs && onPage (cursorR))
        {
            // the paste point: an orange line, and a marker on the row a one-row paste goes to
            auto cr = cellRect (cursorR, cursorSt - first);
            g.setColour (ck::orange.withAlpha (0.85f));
            g.fillRect (cr.getX() - 1.5f, (float) headH, 2.f, (float) ((pageR1() - pageR0()) * rowH));
            g.drawRect (cr.expanded (1.f), 1.5f);
        }
        if (noteValid() && noteSt >= first && noteSt < first + vs && onPage (noteR))
        {
            // the picked note (NOTE PITCH edits it): an orange ring
            auto nr = cellRect (noteR, noteSt - first).expanded (2.f);
            g.setColour (ck::orange); g.drawRoundedRectangle (nr, 2.5f, 2.f);
        }
        if (hasSel)
        {
            const int a = juce::jmax (selS0, first), b = juce::jmin (selS1, first + vs - 1);
            const int ra = juce::jmax (selR0, pageR0()), rb = juce::jmin (selR1, pageR1() - 1);
            if (a <= b && ra <= rb)
            {
                auto sr = cellRect (rankAt (ra), a - first).getUnion (cellRect (rankAt (rb), b - first)).expanded (1.5f, 1.5f);
                g.setColour (ck::orange.withAlpha (0.12f)); g.fillRect (sr);
                g.setColour (ck::orange); g.drawRect (sr, 1.2f);
                ck::brackets (g, sr.expanded (1.f), 5.f, 1.6f);
            }
        }
        if (dragInfo.isNotEmpty() && cellR >= 0 && cellSt >= first && cellSt < first + vs)
        {
            auto cr = cellRect (cellR, cellSt - first);
            const float tw = juce::jmax (84.f, ck::mono (11.f).getStringWidthFloat (dragInfo) + 14.f);
            auto tip = juce::Rectangle<float> (juce::jlimit (c.grid, juce::jmax (c.grid, c.grid + c.gridW - tw), cr.getCentreX() - tw * 0.5f), cr.getY() - 21.f, tw, 18.f);
            if (tip.getY() < headH) tip.setY (cr.getBottom() + 3.f);
            g.setColour (ck::inkC.withAlpha (0.92f)); g.fillRoundedRectangle (tip, 3.f);
            g.setColour (ck::phos); g.setFont (ck::mono (11.f));
            fitText (g, dragInfo, tip, juce::Justification::centred);
        }
        return;
    }

    // ---- pad view: 3 x 3 pads (pad 1 bottom left) ----
    for (int pd = 0; pd < bd::numPads; ++pd)
    {
        auto b = padRect (pd);
        const int sl = slotOf (pd);
        const int r = juce::jlimit (0, bd::numRows - 1, kit.padRow[sl].load());
        const int hsel = kit.padHit[sl].load();
        auto rc = kitRowCol[r];
        const bool has = k != nullptr && ! k->rows[r].empty();
        const float fl = juce::jlimit (0.f, 1.f, kit.uiPadFlash[sl].load());
        // rubber pad: dark well, lighter face, a glow in the row colour when it plays
        g.setColour (ck::inkC); g.fillRoundedRectangle (b, 7.f);
        auto face = b.reduced (4.f);
        juce::ColourGradient grad (ck::slate.brighter (0.15f), face.getX(), face.getY(), ck::slateLo, face.getX(), face.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (face, 5.f);
        if (fl > 0.02f) ck::glowRect (g, face, rc, 0.25f + 0.7f * fl);
        g.setColour (pd == padSel ? col : ck::slateHi.withAlpha (0.5f));
        g.drawRoundedRectangle (face, 5.f, pd == padSel ? 2.f : 1.f);
        if (pd == padSel) ck::brackets (g, b.expanded (2.f), 7.f, 1.5f);
        g.setFont (ck::mono (10.f));
        g.setColour (ck::stencil);
        fitText (g, juce::String (pd + 1), face.reduced (6.f, 4.f), juce::Justification::topLeft);
        if (padKeysOn (proc))
        {
            g.setColour (ck::phos.withAlpha (0.8f));
            fitText (g, juce::String::charToString ((juce::juce_wchar) padKeys[pd]).toUpperCase(), face.reduced (6.f, 4.f), juce::Justification::topRight);
        }
        g.setColour (has ? rc : rc.withAlpha (0.4f));
        g.setFont (ck::mono (11.f));
        fitText (g, bd::rowNames[r], face.withTrimmedTop (face.getHeight() * 0.28f).withHeight (face.getHeight() * 0.22f), juce::Justification::centred);
        g.setColour (ck::phos.withAlpha (has ? 0.9f : 0.3f));
        g.setFont (ck::mono (9.f));
        juce::String hn = "--";
        if (has)
        {
            if (hsel == bd::KitPlayer::padNextHit)
                hn = "NEXT > " + juce::String ((kit.padNext[sl].load() % juce::jmax (1, (int) k->rows[r].size())) + 1) + "/" + juce::String ((int) k->rows[r].size());
            else
            {
                const int hi = hsel >= 0 ? hsel : kit.rs[r].sel.load();
                if (hi >= 0 && hi < (int) k->rows[r].size()) hn = k->rows[r][(size_t) hi].name + (hsel < 0 ? " *" : "");
            }
        }
        fitText (g, hn, face.withTrimmedTop (face.getHeight() * 0.5f).withHeight (face.getHeight() * 0.2f), juce::Justification::centred);
        const bool learning = kit.padLearn.load() == sl;
        g.setColour (learning ? (((now / 250) % 2 == 0) ? learn : ck::stencil) : ck::stencil.withAlpha (0.7f));
        g.setFont (ck::mono (8.f));
        fitText (g, learning ? juce::String ("HIT A PAD...") : midiNoteText (kit.padMidi[sl].load()), face.reduced (5.f, 4.f), juce::Justification::bottomRight);
        if (dropHover && b.contains (getMouseXYRelative().toFloat())) { g.setColour (ck::orange); g.drawRoundedRectangle (b.expanded (2.f), 8.f, 2.f); }
    }
    // the selected pad + help, right of the pads
    auto pr = padRect (2);
    auto info = juce::Rectangle<float> (pr.getRight() + 26.f, (float) headH + 4.f, c.grid + c.gridW - pr.getRight() - 30.f, 22.f);
    g.setColour (col); g.setFont (ck::mono (11.f));
    {
        const int ps = slotOf (padSel);
        const int r = juce::jlimit (0, bd::numRows - 1, kit.padRow[ps].load());
 fitText (g, "BANK " + bankLabel (ps / bd::numPads) + "  PAD " + juce::String (padSel + 1) + "  " + bd::rowNames[r] + "  " + midiNoteText (kit.padMidi[ps].load()), info, juce::Justification::centredLeft);
    }
    g.setColour (ck::stencil); g.setFont (ck::mono (9.f));
    const char* help[] { "Click a pad: higher on the pad = harder hit.", "Right-click a pad: pick its rank and hit.",
                         "Drag a slice name (left) onto a pad to put it there.",
                         "Keys: T Y U / G H J / B N M play the pads, 5 6 7 8 = bank.", "MIDI: ch 10, notes 36-71 (4 banks), or LEARN.",
                         "REC > STEPS: what you drum is written on the rank's steps.", "CLICK: metronome; the box sets the time signature." };
    auto hl = info.getWidth() > 620.f ? info.withTrimmedLeft (270.f).withHeight (23.f)   // beside the pad controls when there is room
                                      : info.withY ((float) headH + 188.f).withHeight (23.f);   // under the pad controls; each line may wrap once
    for (auto* line : help) { g.drawFittedText (line, hl.toNearestInt(), juce::Justification::topLeft, 2, 1.f); hl.translate (0.f, 24.f); }
}

void KitPage::paintOverChildren (juce::Graphics& g)
{
    if (padView || nVis >= bd::numRows) return;
    // the rank list's scroll bar: where the ranks on screen sit in all 15 (drag it, or scroll over the rank names)
    auto bar = rowBar();
    g.setColour (ck::inkC.withAlpha (0.8f));
    g.fillRoundedRectangle (bar, 2.f);
    const float n = (float) bd::numRows;
    auto thumb = bar.withY (bar.getY() + bar.getHeight() * rowTop / n).withHeight (bar.getHeight() * nVis / n);
    g.setColour (col.withAlpha (rowBarDrag ? 1.f : 0.75f));
    g.fillRoundedRectangle (thumb, 2.f);
    // a hint that more ranks sit above / below
    g.setColour (ck::stencil);
    g.setFont (ck::mono (8.f));
    if (rowTop > 0) g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xb2"), juce::Rectangle<float> (6.f, (float) headH - 11.f, 10.f, 10.f), juce::Justification::centred);
    if (rowTop < bd::numRows - nVis) g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xbc"), juce::Rectangle<float> (6.f, bar.getBottom() + 1.f, 10.f, 10.f), juce::Justification::centred);
}

void KitPage::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == this && ! padView && ! e.mods.isPopupMenu() && rowBar().expanded (4.f, 0.f).contains (e.position))
    {
        rowBarDrag = true;
        mouseDrag (e);
        return;
    }
    if (e.eventComponent != this)   // a bank tab (listened to): right-click renames it; a left click is the tab's own
    {
        for (int b = 0; b < bd::numPadBanks; ++b)
            if (e.eventComponent == &bankBtns[b] && e.mods.isPopupMenu()) renameBank (b);
        return;
    }
    drag = Drag::none;
    dragRow = -1;
    lastStep = -1;
    dragInfo.clear();
    const auto p = e.position;
    auto& kit = proc.getKit (deck);
    // pattern buttons
    for (int q = 0; q < bd::numPats; ++q)
        if (patRect (q).contains (p))
        {
            if (e.mods.isPopupMenu()) { patternMenu (q); return; }
            // every rank (DRUMS and MUSIC); for one group only: right-click > Cue for DRUMS / MUSIC only
            const bool playingNow = kit.uiStepG[0].load() >= 0 || kit.uiStepG[1].load() >= 0;
            kit.selectPattern (q, playingNow);
            hasSel = false;
            page = 0;
            repaint();
            return;
        }
    if (! padView && ! e.mods.isPopupMenu() && posStrip().expanded (0.f, 3.f).contains (p)) { stripDrag = true; stripJump (p.x); return; }
    if (p.y < headH) { if (e.mods.isPopupMenu()) RightClickGuard::toParent (*this, e); return; }
    if (e.mods.isPopupMenu())
        if (const int wr = whipAt (p); wr >= 0)
        {
            // right-click a whip: its menu (unhook)
            juce::PopupMenu m;
            m.addItem (1, "Unhook this duck cable");
            juce::Component::SafePointer<KitPage> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, wr] (int res)
            {
                if (safe == nullptr || res != 1) return;
                safe->proc.getKit (safe->deck).rs[wr].duckSrc.store (-1);
                safe->repaint();
            });
            return;
        }
    auto c = cols();
    if (padView && p.x >= c.grid && p.x < c.grid + c.gridW)
    {
        for (int pd = 0; pd < bd::numPads; ++pd)
            if (padRect (pd).contains (p))
            {
                if (e.mods.isPopupMenu()) { padMenu (pd); return; }   // (it does not pick the pad or learn it)
                padSel = pd;
                if (kit.padLearn.load() >= 0) kit.padLearn.store (slotOf (pd));
                auto b = padRect (pd);
                const int v = juce::jlimit (1, 127, (int) std::round (127.f - 87.f * (p.y - b.getY()) / b.getHeight()));
                proc.sendCommand (MeltdeckProcessor::CmdType::KitPad, deck, slotOf (pd) * 256 + v);
                padDownIdx = slotOf (pd);
                drag = Drag::pad;
                repaint();
                return;
            }
        return;
    }
    const int r = rowAt (p.y);
    if (r < 0) { if (e.mods.isPopupMenu()) RightClickGuard::toParent (*this, e); return; }
    auto k = kit.getKitForGui();
    const bool has = k != nullptr && ! k->rows[r].empty();
    if (! e.mods.isPopupMenu()) setInsp (r);   // a right-click never picks the rank the bottom strip edits
    if (p.x >= c.grip - 2.f && p.x < c.name && ! padView && ! e.mods.isPopupMenu())
    {
        if (ui::prefs().locked) { note = "LAYOUT IS LOCKED (LAYOUT > Lock)"; noteUntil = juce::Time::getMillisecondCounter() + 3000; return; }
        drag = Drag::order; dragRow = r; orderTo = -1;
        repaint();
        return;
    }
    if (e.mods.isPopupMenu())
    {
        // right-click on a rank: only menus (duck, slice bank, step), never a step, a hit or a play
        if (p.x >= c.dk && p.x < c.dk + 21.f) { duckMenu (r); return; }
        if (p.x < c.name || (p.x >= c.name && p.x < c.hitR + 14.f && ! has)) { rankMenu (r); return; }
        if (p.x >= c.name && p.x < c.hitR + 14.f) { sliceMenu (r); return; }
        if (! padView && p.x >= c.grid && p.x < c.grid + c.gridW)
            if (const int st = stepAt (p.x); st >= 0 && st < totalSteps()) stepMenu (r, st);
        return;
    }
    if (p.x >= c.dk && p.x < c.dk + 21.f)   // DUCK whip: drag onto another rank; right-click for depth / release
    {
        if (e.mods.isPopupMenu()) { duckMenu (r); return; }
        drag = Drag::whip; dragRow = r; whipPos = p;
        repaint();
        return;
    }
    // < > : with a box over this row, its steps change hit; without, the hit for new steps changes
    const bool boxOnRow = hasSel && inSel (r);
    if (e.mods.isPopupMenu() && p.x >= c.name && p.x < c.hitR + 14.f) { if (has) sliceMenu (r); return; }   // SLICE BANK menu
    if (p.x >= c.hitL && p.x < c.hitName) { if (boxOnRow) nudgeHits (r, -1); else setSel (r, kit.rs[r].sel.load() - 1, auditionOn()); return; }
    if (p.x >= c.hitR && p.x < c.hitR + 14.f) { if (boxOnRow) nudgeHits (r, 1); else setSel (r, kit.rs[r].sel.load() + 1, auditionOn()); return; }
    if (! padView && p.x >= c.name && p.x < c.hitL)
    {
        // the rank name: drag = the rank as a WAV; click (track paused) = hear this rank's pattern once, alone
        if (has) { drag = Drag::rankName; dragRow = r; downX = p.x; downY = p.y; }
        return;
    }
    if (! padView && p.x >= c.hitName && p.x < c.hitR && proc.uiRankPreview[deck].load() >= 0)
    {
        proc.stopRankPreview (deck);   // the slice name ends a rank play-through
        repaint();
        return;
    }
    if (p.x >= c.name && p.x < c.hitR)   // name / hit: hear it; in pad view, drag it onto a pad
    {
        if (has) setSel (r, kit.rs[r].sel.load(), true);
        if (has && padView) { drag = Drag::slice; dragRow = r; downX = p.x; downY = p.y; }
        return;
    }
    if (padView || p.x < c.grid || p.x >= c.grid + c.gridW) return;
    const int st = stepAt (p.x);
    if (st < 0 || st >= totalSteps()) return;
    grabKeyboardFocus();
    const int ep = kit.editPat.load();
    downX = p.x; downY = p.y;
    cursorR = r; cursorSt = st;
    manualUntil = juce::Time::getMillisecondCounter() + 2500;
    if (e.mods.isPopupMenu()) { stepMenu (r, st); return; }
    if (e.mods.isShiftDown() && hasSel && ! selBtn.getToggleState())
    {
        // Shift-click: the box grows to here from its first corner, also across pages (select up to the whole pattern)
        drag = Drag::marquee;
        selR0 = juce::jmin (anchorR, posOf (r)); selR1 = juce::jmax (anchorR, posOf (r));
        selS0 = juce::jmin (anchorS, st); selS1 = juce::jmax (anchorS, st);
        repaint();
        return;
    }
    if (selBtn.getToggleState() || e.mods.isShiftDown())
    {
        drag = Drag::marquee;
        anchorR = posOf (r); anchorS = st;
        hasSel = true; selR0 = selR1 = posOf (r); selS0 = selS1 = st;
        repaint();
        return;
    }
    const int cur = kit.hitAt (ep, r, st);
    startSemis.clear();
    if (has && cur != 0 && inBox (r, st) && ! e.mods.isAltDown() && dragKind (e.mods.isCommandDown()) == 2)
    {
        // PITCH on a step of the box: the whole box moves
        for (int q = selR0; q <= selR1; ++q) for (int s2 = selS0; s2 <= selS1; ++s2) startSemis.push_back (kit.semisAt (ep, rankAt (q), s2));
    }
    else hasSel = false;
    if (! has) { repaint(); return; }
    if (cur != 0 && e.mods.isAltDown())
    {
        // alt-click a lit step: it plays reversed (or forward again)
        kit.setReversed (ep, r, st, ! kit.revAt (ep, r, st));
        repaint();
        return;
    }
    if (cur != 0 && e.getNumberOfClicks() >= 2
        && ! (r == placedR && st == placedSt && juce::Time::getMillisecondCounter() - placedAt < 800))
    {
        // a double-click on a lit step clears it (a single click only picks the note)
        kit.setStep (ep, r, st, 0);
        if (r == noteR && st == noteSt) setNote (-1, -1);
        hasSel = false;
        repaint();
        return;
    }
    if (cur != 0)
    {
        // a lit step: drag up / down for velocity or hit, a click (no drag) picks it, a sideways drag moves it
        drag = Drag::cell;
        cellR = r; cellSt = st; startVel = kit.velAt (ep, r, st); startHit = cur; axis = 0;
        if (startSemis.empty()) startSemis.push_back (kit.semisAt (ep, r, st));
        setNote (r, st);
        repaint();
        return;
    }
    // an empty step: place the row's hit, and keep placing while dragging
    dragVal = kit.rs[r].sel.load() + 1;
    drag = Drag::paint;
    dragRow = r;
    kit.setStep (ep, r, st, dragVal, bd::defVel);
    placedR = r; placedSt = st; placedAt = juce::Time::getMillisecondCounter();
    // in PITCH mode a new note starts at the pitch of the note you had picked (write a melody note by note)
    const int carry = pitchBtn.getToggleState() && noteValid() && noteR == r ? kit.semisAt (ep, noteR, noteSt) : 0;
    kit.setSemis (ep, r, st, carry);
    setNote (r, st);
    lastStep = st;
    audition (r, dragVal - 1);
    repaint();
}

void KitPage::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != this) return;
    if (stripDrag) { stripJump (e.position.x); return; }
    if (rowBarDrag)
    {
        auto bar = rowBar();
        const float f = (e.position.y - bar.getY()) / juce::jmax (1.f, bar.getHeight());
        scrollRowsTo (juce::roundToInt (f * bd::numRows - nVis * 0.5f));
        return;
    }
    auto& kit = proc.getKit (deck);
    auto c = cols();
    const int ep = kit.editPat.load();
    const int total = totalSteps();
    if (drag == Drag::whip)
    {
        whipPos = e.position;
        // hold the whip at the top or bottom edge of the ranks: the list scrolls, so it can be dropped on any rank
        if (const auto now = juce::Time::getMillisecondCounter(); now > edgeScrollAt)
        {
            const float top = (float) headH, bot = (float) (headH + nVis * rowH);
            if (e.position.y < top + 10.f && rowTop > 0) { scrollRowsTo (rowTop - 1); edgeScrollAt = now + 180; }
            else if (e.position.y > bot - 10.f && rowTop < bd::numRows - nVis) { scrollRowsTo (rowTop + 1); edgeScrollAt = now + 180; }
        }
        repaint();
        return;
    }
    if (drag == Drag::order)
    {
        // the line shows where the rank goes; hold at an edge to scroll
        if (const auto now = juce::Time::getMillisecondCounter(); now > edgeScrollAt)
        {
            if (e.position.y < headH + 4.f && rowTop > 0) { scrollRowsTo (rowTop - 1); edgeScrollAt = now + 180; }
            else if (e.position.y > headH + nVis * rowH - 4.f && rowTop < bd::numRows - nVis) { scrollRowsTo (rowTop + 1); edgeScrollAt = now + 180; }
        }
        orderTo = juce::jlimit (pageR0(), pageR1(), pageR0() + juce::roundToInt ((e.position.y - headH) / (float) rowH));
        repaint();
        return;
    }
    if (drag == Drag::rankName)
    {
        if (e.getDistanceFromDragStart() > 5 && dragRow >= 0)
        {
            const int r = dragRow;
            drag = Drag::none;
            auto f = proc.renderKitToFile (deck, 1 << r, juce::String (bd::rowNames[r]).toLowerCase().replaceCharacter (' ', '_'));
            if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        }
        return;
    }
    if (drag == Drag::slice)
    {
        if (e.getDistanceFromDragStart() > 5)
            if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this); dc != nullptr && ! dc->isDragAndDropActive())
            {
                const int h = kit.rs[dragRow].sel.load();
                juce::Image img (juce::Image::ARGB, 120, 20, true);
                {
                    juce::Graphics ig (img);
                    ig.setColour (ck::inkC.withAlpha (0.9f)); ig.fillRoundedRectangle (0.f, 0.f, 120.f, 20.f, 4.f);
                    ig.setColour (kitRowCol[dragRow]); ig.drawRoundedRectangle (0.5f, 0.5f, 119.f, 19.f, 4.f, 1.f);
                    ig.setFont (ck::mono (10.f));
                    auto kd = kit.getKitForGui();
                    ig.drawText (kd != nullptr && h < (int) kd->rows[dragRow].size() ? kd->rows[dragRow][(size_t) h].name : juce::String (bd::rowNames[dragRow]),
                                 juce::Rectangle<int> (0, 0, 120, 20), juce::Justification::centred);
                }
                dc->startDragging ("slice:" + juce::String (dragRow) + ":" + juce::String (h), this, juce::ScaledImage (img));
                drag = Drag::none;
            }
        return;
    }
    if (drag == Drag::marquee)
    {
        const int r = juce::jlimit (pageR0(), pageR1() - 1, pageR0() + (int) std::floor ((e.position.y - headH) / (float) rowH));
        // past the right / left edge of the grid: the view pages on, so a box can reach any bar
        if (e.position.x > c.grid + c.gridW + 8.f && pageFirst() + vis() < total && juce::Time::getMillisecondCounter() > manualUntil - 3600) { pageBy (1); manualUntil = juce::Time::getMillisecondCounter() + 4000; }
        else if (e.position.x < c.grid - 8.f && pageFirst() > 0 && juce::Time::getMillisecondCounter() > manualUntil - 3600) { pageBy (-1); manualUntil = juce::Time::getMillisecondCounter() + 4000; }
        const int st = juce::jlimit (pageFirst(), juce::jmin (total - 1, pageFirst() + vis() - 1), stepAt (juce::jlimit (c.grid, c.grid + c.gridW - 1.f, e.position.x)));
        selR0 = juce::jmin (anchorR, r); selR1 = juce::jmax (anchorR, r);   // (r: a place in the list)
        selS0 = juce::jmin (anchorS, st); selS1 = juce::jmax (anchorS, st);
        repaint();
        return;
    }
    if (drag == Drag::cell)
    {
        const float dx = e.position.x - downX, dy = e.position.y - downY;
        if (axis == 0)
        {
            if (std::abs (dy) > 4.f && std::abs (dy) >= std::abs (dx)) axis = 1;
            else if (std::abs (dx) > 6.f && ! hasSel && e.mods.isCommandDown()) axis = 3;   // Cmd + sideways: another slice
            else if (std::abs (dx) > 6.f && ! hasSel)
            {
                // sideways: the note moves with the mouse
                axis = 2;
                drag = Drag::move;
                moving = { kit.hitAt (ep, cellR, cellSt), kit.rawAt (ep, cellR, cellSt), kit.semisAt (ep, cellR, cellSt), kit.splitAt (ep, cellR, cellSt) };
                under = {};
                moveAt = cellSt;
                kit.setStep (ep, cellR, cellSt, 0);
            }
        }
        if (axis == 1)
        {
            const int kind = hasSel ? 2 : dragKind (false);   // up / down: VOLUME (velocity) unless HIT or PITCH is lit
            auto k = kit.getKitForGui();
            if (kind == 2)
            {
                const int d = juce::roundToInt (-dy / 7.f), was = kit.semisAt (ep, cellR, cellSt);   // 7 px a semitone
                if (hasSel)
                {
                    size_t i = 0;
                    for (int q = selR0; q <= selR1; ++q)
                        for (int s2 = selS0; s2 <= selS1; ++s2, ++i)
                            if (i < startSemis.size() && kit.hitAt (ep, rankAt (q), s2) > 0) kit.setSemis (ep, rankAt (q), s2, startSemis[i] + d);
                }
                else if (! startSemis.empty()) kit.setSemis (ep, cellR, cellSt, startSemis[0] + d);
                if (const int nowS = kit.semisAt (ep, cellR, cellSt); nowS != was) audition (cellR, kit.hitAt (ep, cellR, cellSt) - 1, nowS);
                dragInfo = semisInfo (cellR, cellSt);
            }
            else if (kind == 1 && k != nullptr)
            {
                const int nh = (int) k->rows[cellR].size();
                int h = startHit - 1 + (int) std::round (-dy / 10.f);
                h = ((h % nh) + nh) % nh;
                if (h + 1 != kit.hitAt (ep, cellR, cellSt))
                {
                    kit.setStep (ep, cellR, cellSt, h + 1, kit.rawAt (ep, cellR, cellSt));
                    audition (cellR, h, kit.semisAt (ep, cellR, cellSt));
                }
                dragInfo = "HIT " + juce::String (h + 1) + " " + k->rows[cellR][(size_t) h].name;
            }
            else
            {
                const int v = juce::jlimit (1, 127, startVel + (int) std::round (-dy * 1.2f));
                kit.vel[ep][cellR][cellSt].store ((uint8_t) (v | (kit.rawAt (ep, cellR, cellSt) & bd::KitPlayer::revBit)));
                dragInfo = "VEL " + juce::String (v);
            }
            repaint();
        }
        if (axis == 3)
        {
            // Cmd + drag left / right: the note plays the slice before / after (14 px a slice)
            if (auto k = kit.getKitForGui(); k != nullptr && ! k->rows[cellR].empty())
            {
                const int nh = (int) k->rows[cellR].size();
                int h = startHit - 1 + (int) std::round (dx / 14.f);
                h = ((h % nh) + nh) % nh;
                if (h + 1 != kit.hitAt (ep, cellR, cellSt))
                {
                    kit.setStep (ep, cellR, cellSt, h + 1, kit.rawAt (ep, cellR, cellSt));
                    audition (cellR, h, kit.semisAt (ep, cellR, cellSt));
                }
                dragInfo = "SLICE " + juce::String (h + 1) + " " + k->rows[cellR][(size_t) h].name;
                repaint();
            }
            return;
        }
        if (drag != Drag::paint && drag != Drag::move) return;
    }
    if (drag == Drag::move)
    {
        const int st = juce::jlimit (0, total - 1, stepAt (juce::jlimit (c.grid, c.grid + c.gridW - 1.f, e.position.x)));
        if (st < 0 || st == moveAt) return;
        auto put = [&] (int s2, const StepData& d)
        {
            kit.setStep (ep, cellR, s2, d.hit, d.hit > 0 ? d.raw : bd::defVel);
            if (d.hit > 0) { kit.setSemis (ep, cellR, s2, d.semis); kit.setSplit (ep, cellR, s2, d.split); }
        };
        put (moveAt, under);   // the note it was on comes back
        under = { kit.hitAt (ep, cellR, st), kit.rawAt (ep, cellR, st), kit.semisAt (ep, cellR, st), kit.splitAt (ep, cellR, st) };
        put (st, moving);
        moveAt = st;
        cursorSt = st;
        setNote (cellR, st);
        dragInfo = "MOVE TO STEP " + juce::String (st + 1);
        manualUntil = juce::Time::getMillisecondCounter() + 2500;
        repaint();
        return;
    }
    if (drag != Drag::paint || dragRow < 0) return;
    const int st = stepAt (e.position.x);
    if (st == lastStep || st < 0 || st >= total || e.position.x < c.grid || e.position.x >= c.grid + c.gridW) return;
    lastStep = st;
    kit.setStep (ep, dragRow, st, dragVal, bd::defVel);
    kit.setSemis (ep, dragRow, st, 0);
    manualUntil = juce::Time::getMillisecondCounter() + 2500;
    repaint();
}

void KitPage::mouseUp (const juce::MouseEvent& e)
{
    if (e.eventComponent != this) return;
    if (rowBarDrag) { rowBarDrag = false; repaint(); return; }
    if (stripDrag) { stripDrag = false; manualUntil = juce::Time::getMillisecondCounter() + 4000; return; }
    auto& kit = proc.getKit (deck);
    if (drag == Drag::pad && padDownIdx >= 0) proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, deck, padDownIdx);
    if (drag == Drag::order && dragRow >= 0 && orderTo >= 0)
    {
        const int from = posOf (dragRow), to = orderTo > from ? orderTo - 1 : orderTo;
        if (to != from) { ui::prefs().moveRank (dragRow, to); ui::prefs().keep(); prefsChanged(); }
    }
    orderTo = -1;
    if (drag == Drag::rankName && dragRow >= 0)
    {
        // a click: the deck is paused -> play this rank once (again = stop); playing -> hear its chosen slice
        if (! proc.getDeck (deck).uiPlaying.load())
        {
            if (proc.uiRankPreview[deck].load() == dragRow) proc.stopRankPreview (deck);
            else proc.startRankPreview (deck, dragRow);
        }
        else setSel (dragRow, kit.rs[dragRow].sel.load(), true);
    }
    if (drag == Drag::whip && dragRow >= 0)
    {
        const int tr = rowAt (e.position.y);
        if (e.getDistanceFromDragStart() < 4) duckMenu (dragRow);   // a click: the menu
        else if (tr >= 0 && tr != dragRow) kit.rs[dragRow].duckSrc.store (tr);
        else if (tr != dragRow) kit.rs[dragRow].duckSrc.store (-1);   // dropped off the ranks: unhook
    }
    if (drag == Drag::cell && axis == 0)
    {
        if (hasSel) hasSel = false;   // PITCH: a click in the box only lets the box go
        else setNote (cellR, cellSt);   // a click picks the note (it stays); a double-click clears it
    }
    if (drag == Drag::marquee && selR0 == selR1 && selS0 == selS1 && ! selBtn.getToggleState()) hasSel = false;
    padDownIdx = -1;
    drag = Drag::none;
    dragInfo.clear();
    manualUntil = juce::Time::getMillisecondCounter() + 1500;
    repaint();
}

void KitPage::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.eventComponent != this) return;
    auto& kit = proc.getKit (deck);
    // over a pattern: its chain count
    for (int q = 0; q < bd::numPats; ++q)
        if (patRect (q).contains (e.position)) { kit.reps[q].store (juce::jlimit (0, 16, kit.reps[q].load() + (w.deltaY > 0 ? 1 : -1))); repaint(); return; }
    auto c = cols();
    // over the bar strip: either direction moves the view (the notes are never touched here)
    if (! padView && posStrip().expanded (0.f, 4.f).contains (e.position))
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY;
        if (const auto now = juce::Time::getMillisecondCounter(); now - swipeLast > 300) stepAcc = 0.f;
        swipeLast = juce::Time::getMillisecondCounter();
        stepAcc += d;
        if (std::abs (stepAcc) > 0.15f) { pageBy (stepAcc < 0 ? 1 : -1); stepAcc = 0.f; }
        return;
    }
    if (e.position.y < headH) return;
    // Cmd + wheel over the steps: zoom (like a pinch), for a mouse without a trackpad
    if (! padView && e.mods.isCommandDown() && e.position.x >= c.grid - 4.f && std::abs (w.deltaY) > 0.001f)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - pinchAt > 250) { zoomAround (w.deltaY > 0 ? zoomBars / 2 : zoomBars * 2, e.position.x); pinchAt = now; }
        return;
    }
    // one gesture, one direction: the first move of a gesture over the steps decides (side to side, or up / down)
    const bool overSteps = ! padView && e.position.x >= c.grid - 4.f;
    if (overSteps)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - wheelAt > 250 || wheelAxis == 0)
            wheelAxis = (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) ? 1 : (std::abs (w.deltaY) > 0.0001f ? 2 : 0);
        wheelAt = now;
    }
    // side to side (trackpad, or Shift + wheel) over the steps: the view moves by half of itself (2 of 4 bars)
    if (overSteps && wheelAxis == 1)
    {
        // only the side-to-side part (an up / down drift in the same gesture does not move the view back);
        // Shift + a plain mouse wheel has no side part: its up / down moves the view
        const float d = std::abs (w.deltaX) > 0.f ? -w.deltaX : (e.mods.isShiftDown() ? w.deltaY : 0.f);
        if (const auto now = juce::Time::getMillisecondCounter(); now - swipeLast > 300) stepAcc = 0.f;
        swipeLast = juce::Time::getMillisecondCounter();
        stepAcc += d;
        if (std::abs (stepAcc) > 0.15f) { pageBy (stepAcc < 0 ? 1 : -1); stepAcc = 0.f; }
        return;
    }
    // up / down (trackpad or wheel) over the rank names, the gaps, or the knobs: the rank list scrolls.
    // (Over the steps and the hit names the wheel still flips hits.)
    const bool swipeZone = ! padView && (e.position.x < c.hitL || (e.position.x >= c.hitR + 14.f && e.position.x < c.grid)
                                         || e.position.y > headH + (pageR1() - pageR0()) * rowH);
    if (swipeZone)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (std::abs (w.deltaY) < 0.002f) return;
        if (now - swipeLast > 300) swipeAcc = 0.f;   // a new gesture
        swipeLast = now;
        swipeAcc += w.deltaY;
        while (std::abs (swipeAcc) > 0.06f)          // one rank per notch
        {
            scrollRowsTo (rowTop + (swipeAcc < 0 ? 1 : -1));
            swipeAcc += swipeAcc < 0 ? 0.06f : -0.06f;
        }
        return;
    }
    const int r = rowAt (e.position.y);
    if (r < 0) return;
    const int delta = w.deltaY > 0 ? 1 : -1;
    juce::ignoreUnused (delta);
    // over a step: up / down changes the pitch of the note under the mouse (or of every note in the box), one
    // semitone a notch. It never changes the slice; the glide after you lift the fingers does nothing here.
    if (! padView && e.position.x >= c.grid && e.position.x < c.grid + c.gridW)
    {
        const int st = stepAt (e.position.x);
        if (wheelAxis != 2 || w.isInertial || st < 0 || st >= totalSteps()) return;
        const auto now = juce::Time::getMillisecondCounter();
        if (now - semisAt > 300) semisAcc = 0.f;
        semisAt = now;
        semisAcc += w.deltaY;
        if (std::abs (semisAcc) >= 0.06f)
        {
            if (kit.hitAt (kit.editPat.load(), r, st) > 0 || inBox (r, st)) { nudgeSemis (r, st, semisAcc > 0 ? 1 : -1); setNote (r, st); }
            semisAcc = 0.f;
        }
        return;
    }
    // over a hit name: flip through the row's hits (for new steps)
    if (e.position.x < c.hitL || e.position.x >= c.hitR + 14.f) return;
    setSel (r, kit.rs[r].sel.load() - delta, false);
}

//==============================================================================
// LOOP EQ screen
namespace
{
    const juce::Colour ruby (0xffa3243f), rubyHi (0xffd8475f), holo (0xff8fd8ff);
    juce::String eqId (int b, const char* what) { return "eq" + juce::String (b + 1) + what; }
    bool eqIsCut (int b) { return Params::eqBandType[b] == 3 || Params::eqBandType[b] == 4; }
    enum { tgBand = 200, tgOn = 0, tgFlat, tgFxLoop, tgFxKit, tgOut, tgLoopVol, tgKitVol, tgSmpRec, tgSmpTo, tgSmpBar, tgSmpMon, tgSmpSrc = 100 };
}

EqScreen::EqScreen (MeltdeckProcessor& p, int d) : proc (p), deck (d)
{
    rclick::flag (*this);
    setOpaque (false);
    addChildComponent (takeOut);
    takeOut.setTooltip ("The last recording: drag it onto any deck, or out to your DAW / Finder");
    takeOut.ready = [this] { return juce::File (proc.lastRecordedFile).existsAsFile(); };
    takeOut.makeFile = [this] { return juce::File (proc.lastRecordedFile); };
    startTimerHz (30);
}

juce::RangedAudioParameter* EqScreen::prm (const char* id) const { return proc.apvts.getParameter (Params::d (deck, id)); }
float EqScreen::val (const char* id) const { return proc.apvts.getRawParameterValue (Params::d (deck, id))->load(); }
float EqScreen::val0 (const char* id) const { return proc.apvts.getRawParameterValue (id)->load(); }
void EqScreen::setG (const char* id, float v)
{
    if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (v)));
}

void EqScreen::paintSampler (juce::Graphics& g, juce::Rectangle<float> f)
{
    using namespace ck;
    tags.clear();
    g.setFont (mono (8.5f));
    float x = f.getX() + 4.f, y = f.getY() + 2.f;
    const int src = (int) val0 ("recSource");
    if (bare)
    {
        const char* sn[8] { "APP IN", "EXT IN", "MASTER", "COMPUTER", "DECK 1", "DECK 2", "DECK 3", "DECK 4" };
        g.setColour (cyan.withAlpha (0.85f));
        fitText (g, "SAMPLER  <  " + juce::String (sn[juce::jlimit (0, 7, src)]), juce::Rectangle<float> (x, y, f.getWidth() - 8.f, 12.f), juce::Justification::centredLeft);
        if (val0 ("rec") > 0.5f) { g.setColour (rec); fitText (g, "REC " + juce::String (proc.uiRecSeconds.load(), 1) + "s", juce::Rectangle<float> (x, y, f.getWidth() - 12.f, 12.f), juce::Justification::centredRight); }
        y -= 12.f;
    }
    else
    {
    auto tag = [&] (int id, const juce::String& t, bool lit, juce::Colour c)
    {
        const float w = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) + 8.f;
        if (x + w > f.getRight() - 4.f) { x = f.getX() + 4.f; y += 15.f; }
        juce::Rectangle<float> tr (x, y, w, 12.f);
        g.setColour (lit ? c.withAlpha (0.25f) : juce::Colours::transparentBlack); g.fillRoundedRectangle (tr, 2.f);
        g.setColour (lit ? c : stencil.withAlpha (0.7f)); g.drawRoundedRectangle (tr, 2.f, 0.8f);
        fitText (g, t, tr, juce::Justification::centred);
        tags.push_back ({ tr, id });
        x += w + 3.f;
    };
    g.setColour (cyan.withAlpha (0.85f));
    fitText (g, "SAMPLER", juce::Rectangle<float> (x, y, 50.f, 12.f), juce::Justification::centredLeft);
    x += 52.f;
    const char* sn[8] { "APP IN", "EXT IN", "MASTER", "COMPUTER", "D1", "D2", "D3", "D4" };
    y += 15.f; x = f.getX() + 4.f;
    for (int k = 0; k < 8; ++k) tag (tgSmpSrc + k, sn[k], src == k, rubyHi);
    y += 15.f; x = f.getX() + 4.f;
    const int st = proc.uiRecState.load();
    const bool recOn = val0 ("rec") > 0.5f;
    tag (tgSmpRec, st == 1 ? "REC (WAIT BAR)" : (recOn ? "REC  " + juce::String (proc.uiRecSeconds.load(), 1) + "s" : juce::String ("REC")), recOn, rec);
    tag (tgSmpTo, "TO DECK " + juce::String ((int) val0 ("recTarget") + 1), true, deckCol[juce::jlimit (0, 3, (int) val0 ("recTarget"))]);
    tag (tgSmpBar, "BAR SYNC", val0 ("recQuant") > 0.5f, phos);
    tag (tgSmpMon, "MONITOR", val0 ("inMon") > 0.01f, orange);
    }

    // live oscilloscope of the record source
    auto sc = juce::Rectangle<float> (f.getX() + 6.f, y + 18.f, f.getWidth() - 12.f, f.getBottom() - y - 40.f);
    g.setColour (cyan.withAlpha (0.12f));
    g.drawHorizontalLine ((int) sc.getCentreY(), sc.getX(), sc.getRight());
    for (int k = 1; k < 8; ++k) g.drawVerticalLine ((int) (sc.getX() + sc.getWidth() * k / 8.f), sc.getY(), sc.getBottom());
    auto& sb = proc.recScope;
    const int w = sb.write.load();
    const int N = 1024;
    // start on a rising zero crossing so the trace stands still
    int start = (w - N - 512) & (ScopeBuffer::size - 1);
    for (int k = 0; k < 512; ++k)
    {
        const int a = (start + k) & (ScopeBuffer::size - 1), b = (a + 1) & (ScopeBuffer::size - 1);
        if (sb.data[(size_t) a] <= 0.f && sb.data[(size_t) b] > 0.f) { start = a; break; }
    }
    juce::Path p;
    float pk = 0.f;
    for (int k = 0; k < N; ++k)
    {
        const float v = sb.data[(size_t) ((start + k) & (ScopeBuffer::size - 1))];
        pk = juce::jmax (pk, std::abs (v));
        const float px = sc.getX() + sc.getWidth() * k / (float) (N - 1), py = sc.getCentreY() - juce::jlimit (-1.f, 1.f, v * 1.4f) * sc.getHeight() * 0.5f;
        if (k == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    g.setColour (ruby.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (4.f));
    g.setColour (rubyHi.withAlpha (0.9f)); g.strokePath (p, juce::PathStrokeType (1.4f));
    // level + status
    const float lv = juce::jlimit (0.f, 1.f, (juce::Decibels::gainToDecibels (pk, -60.f) + 60.f) / 60.f);
    auto meter = juce::Rectangle<float> (sc.getX(), f.getBottom() - 16.f, sc.getWidth() - 64.f, 4.f);
    g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (meter);
    g.setColour (lv > 0.97f ? rec : phos.withAlpha (0.8f)); g.fillRect (meter.withWidth (meter.getWidth() * lv));
    g.setFont (mono (8.f)); g.setColour (stencil);
    juce::String info = src == 3 ? proc.systemAudio.getStatus() : (src == 1 ? juce::String ("External input: pick the device in AUDIO") : juce::String ("Live: what REC will take"));
    fitText (g, info, juce::Rectangle<float> (sc.getX(), f.getBottom() - 12.f, sc.getWidth() - 64.f, 10.f), juce::Justification::centredLeft);
}

void EqScreen::set (const char* id, float v)
{
    if (auto* p = prm (id)) p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (v)));
}

juce::Rectangle<float> EqScreen::plot() const
{
    return getLocalBounds().toFloat().reduced (6.f).withTrimmedTop (16.f).withTrimmedBottom (14.f).withTrimmedLeft (18.f).withTrimmedRight (10.f);
}
float EqScreen::xOf (float hz) const { auto p = plot(); return p.getX() + p.getWidth() * (float) (std::log (juce::jlimit (20.f, 20000.f, hz) / 20.f) / std::log (1000.f)); }
float EqScreen::hzOf (float x) const { auto p = plot(); return 20.f * std::pow (1000.f, juce::jlimit (0.f, 1.f, (x - p.getX()) / p.getWidth())); }
float EqScreen::yOf (float db) const { auto p = plot(); return p.getCentreY() - p.getHeight() * 0.5f * juce::jlimit (-1.1f, 1.1f, db / 15.f); }
float EqScreen::dbOf (float y) const { auto p = plot(); return juce::jlimit (-15.f, 15.f, (p.getCentreY() - y) / (p.getHeight() * 0.5f) * 15.f); }
juce::Point<float> EqScreen::handle (int b) const
{
    return { xOf (val (eqId (b, "Hz").toRawUTF8())), eqIsCut (b) ? yOf (0.f) : yOf (val (eqId (b, "Db").toRawUTF8())) };
}
juce::Rectangle<float> EqScreen::modeTag (int m) const { auto r = getLocalBounds().toFloat().reduced (6.f); return { r.getRight() - 90.f + m * 30.f, r.getY() + 2.f, 28.f, 12.f }; }
void EqScreen::resized() { takeOut.setBounds (getWidth() - 62, getHeight() - 30, 52, 20); }

//==============================================================================
void StemSlide::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.f, 1.f);
    const bool muted = proc.apvts.getRawParameterValue (Params::d (deck, Params::stemMuteIDs[stem]))->load() > 0.5f;
    const float v = proc.apvts.getRawParameterValue (Params::d (deck, Params::stemVolIDs[stem]))->load();
    g.setColour (juce::Colour (0xff15181d)); g.fillRoundedRectangle (r, 4.f);
    auto fill = r.reduced (1.5f).withTrimmedTop ((r.getHeight() - 3.f) * (1.f - juce::jlimit (0.f, 1.f, v / 1.25f)));
    g.setColour (col.withAlpha (muted ? 0.18f : 0.85f)); g.fillRoundedRectangle (fill, 3.f);
    g.setColour (muted ? col.withAlpha (0.4f) : col); g.drawRoundedRectangle (r, 4.f, 1.2f);
    g.setColour (muted ? juce::Colours::white.withAlpha (0.4f) : juce::Colours::white);
    g.setFont (juce::FontOptions (11.f, juce::Font::bold));
    fitText (g, juce::String (Params::stemShort[stem]).toUpperCase() + (muted ? "  OFF" : "  " + juce::String (juce::roundToInt (v * 100.f)) + "%"), r, juce::Justification::centred);
}
void StemSlide::mouseDown (const juce::MouseEvent&)
{
    moved = false;
    if (auto* p = proc.apvts.getParameter (Params::d (deck, Params::stemVolIDs[stem]))) { startV = p->convertFrom0to1 (p->getValue()); p->beginChangeGesture(); }
}
void StemSlide::mouseDrag (const juce::MouseEvent& e)
{
    if (std::abs (e.getDistanceFromDragStartY()) < 3 && ! moved) return;
    moved = true;
    if (auto* p = proc.apvts.getParameter (Params::d (deck, Params::stemVolIDs[stem])))
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (0.f, 1.25f, startV - e.getDistanceFromDragStartY() * 0.01f)));
    repaint();
}
void StemSlide::mouseUp (const juce::MouseEvent&)
{
    if (auto* p = proc.apvts.getParameter (Params::d (deck, Params::stemVolIDs[stem]))) p->endChangeGesture();
    if (! moved)
        if (auto* m = proc.apvts.getParameter (Params::d (deck, Params::stemMuteIDs[stem]))) m->setValueNotifyingHost (m->getValue() > 0.5f ? 0.f : 1.f);
    repaint();
}
void StemSlide::mouseDoubleClick (const juce::MouseEvent&)
{
    if (auto* p = proc.apvts.getParameter (Params::d (deck, Params::stemVolIDs[stem]))) p->setValueNotifyingHost (p->getDefaultValue());
}

double EqScreen::response (double hz) const
{
    const double fs = 48000.0;
    const std::complex<double> z = std::polar (1.0, -juce::MathConstants<double>::twoPi * juce::jmin (hz, fs * 0.49) / fs), z2 = z * z;
    double db = val ("eqOut");
    for (int b = 0; b < Params::numEqBands; ++b)
    {
        if (val (eqId (b, "On").toRawUTF8()) < 0.5f) continue;
        bd::Biquad q;
        q.set (Params::eqBandType[b], fs, juce::jmin (val (eqId (b, "Hz").toRawUTF8()), (float) (fs * 0.45)), val (eqId (b, "Q").toRawUTF8()), val (eqId (b, "Db").toRawUTF8()));
        const auto num = (double) q.b0 + (double) q.b1 * z + (double) q.b2 * z2;
        const auto den = 1.0 + (double) q.a1 * z + (double) q.a2 * z2;
        db += 20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (num / den)));
    }
    return db;
}

void EqScreen::timerCallback()
{
    if (! isShowing() || mode == 2) return;
    takeOut.setVisible (mode == 1 && ! bare);
    if (mode == 1)
    {
        if (proc.uiRecState.load() != 0 || drawnSig != uiSig || uiMouseMoved || uiSigTick % 15 == 0) { drawnSig = uiSig; repaint(); }
        return;
    }
    // spectrum of the loop audio: 2048-point FFT (Hann), 64 log bands from 20 Hz to 20 kHz, fast up / slow down
    auto& sb = proc.getDeck (deck).loopScope;
    const int w = sb.write.load();
    const int N = 2048;
    for (int i = 0; i < N; ++i)
    {
        const float hann = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / (N - 1));
        fftBuf[(size_t) i] = sb.data[(size_t) ((w + i) & (ScopeBuffer::size - 1))] * hann;
    }
    std::fill (fftBuf.begin() + N, fftBuf.end(), 0.f);
    fft.performFrequencyOnlyForwardTransform (fftBuf.data());
    const double fs = juce::jmax (8000.0, proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0);
    for (int b = 0; b < (int) bars.size(); ++b)
    {
        const double f0 = 20.0 * std::pow (1000.0, b / (double) bars.size()), f1 = 20.0 * std::pow (1000.0, (b + 1) / (double) bars.size());
        int k0 = (int) (f0 / fs * N), k1 = juce::jmax (k0 + 1, (int) (f1 / fs * N));
        k0 = juce::jlimit (1, N / 2 - 1, k0); k1 = juce::jlimit (k0 + 1, N / 2, k1);
        float m = 0.f;
        for (int k = k0; k < k1; ++k) m = juce::jmax (m, fftBuf[(size_t) k]);
        const float db = juce::Decibels::gainToDecibels (m * 4.f / N, -90.f);
        const float lv = juce::jlimit (0.f, 1.f, (db + 72.f) / 66.f);
        bars[(size_t) b] = lv > bars[(size_t) b] ? lv : bars[(size_t) b] * 0.86f + lv * 0.14f;
        peaks[(size_t) b] = juce::jmax (bars[(size_t) b], peaks[(size_t) b] - 0.012f);
    }
    // redraw only while the spectrum moves (bars rise or fall) or a setting / the mouse changed
    float moved = 0.f;
    for (size_t b = 0; b < bars.size(); ++b) moved = juce::jmax (moved, std::abs (bars[b] - drawnBars[b]), std::abs (peaks[b] - drawnPeaks[b]));
    if (moved > 0.002f || drawnSig != uiSig || uiMouseMoved)
    {
        drawnBars = bars; drawnPeaks = peaks; drawnSig = uiSig;
        repaint();
    }
}

bool EqScreen::hitTest (int x, int y)
{
    if (mode != 2) return true;
    if (bare) return false;
    for (int m = 0; m < 3; ++m) if (modeTag (m).contains ((float) x, (float) y)) return true;
    return false;
}

void EqScreen::paint (juce::Graphics& g)
{
    using namespace ck;
    auto modeTabs = [&]
    {
        if (bare) return;   // the tabs and controls live outside the screen now
        const char* mn[3] { "EQ", "SMP", "VIS" };
        g.setFont (mono (8.f));
        for (int m = 0; m < 3; ++m)
        {
            auto tr = modeTag (m);
            g.setColour (juce::Colours::black.withAlpha (0.65f)); g.fillRoundedRectangle (tr, 2.f);
            g.setColour (mode == m ? rubyHi : cyan.withAlpha (0.7f)); g.drawRoundedRectangle (tr, 2.f, mode == m ? 1.2f : 0.8f);
            fitText (g, mn[m], tr, juce::Justification::centred);
        }
    };
    if (mode == 2) { modeTabs(); return; }
    auto r = getLocalBounds().toFloat();
    drawScreenBezel (g, r.reduced (5.5f), 4.f);
    auto f = r.reduced (5.5f);
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (f.toNearestInt());
    g.setColour (juce::Colour (0xff07090c)); g.fillRect (f);
    if (mode == 1) { paintSampler (g, f); modeTabs(); return; }
    auto pl = plot();
    const bool on = val ("eqOn") > 0.5f;
    const double beat = proc.uiBeat.load();

    // grid: frequency lines + labels (log), dB lines + labels (+-6, +-12)
    g.setFont (mono (7.5f));
    for (float hz : { 30.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f })
    {
        const float x = xOf (hz);
        const bool major = hz == 100.f || hz == 1000.f || hz == 10000.f;
        g.setColour (cyan.withAlpha (major ? 0.22f : 0.1f)); g.drawVerticalLine ((int) x, pl.getY(), pl.getBottom());
        if (hz != 30.f && hz != 20000.f)
        {
            g.setColour (cyan.withAlpha (0.6f));
            fitText (g, hz >= 1000.f ? juce::String ((int) (hz / 1000.f)) + "k" : juce::String ((int) hz), juce::Rectangle<float> (x - 14.f, pl.getBottom() + 2.f, 28.f, 9.f), juce::Justification::centred);
        }
    }
    for (float db : { -12.f, -6.f, 0.f, 6.f, 12.f })
    {
        const float y = yOf (db);
        g.setColour (cyan.withAlpha (db == 0.f ? 0.35f : 0.12f)); g.drawHorizontalLine ((int) y, pl.getX(), pl.getRight());
        g.setColour (cyan.withAlpha (0.6f));
        fitText (g, (db > 0 ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (f.getX() + 1.f, y - 5.f, 20.f, 10.f), juce::Justification::centredLeft);
    }

    // spectrum: ruby neon bars with a soft glow (kept low so the curve stays on top) ...
    const int nb = (int) bars.size();
    const float bw = pl.getWidth() / nb;
    for (int b = 0; b < nb; ++b)
    {
        const float lv = bars[(size_t) b];
        if (lv < 0.01f) continue;
        auto bar = juce::Rectangle<float> (pl.getX() + b * bw + 1.f, pl.getBottom() - pl.getHeight() * lv, bw - 2.f, pl.getHeight() * lv);
        g.setColour (ruby.withAlpha (0.10f)); g.fillRect (bar.expanded (2.5f, 2.f));   // the fog halo
        g.setColour (ruby.withAlpha (0.18f)); g.fillRect (bar.expanded (1.2f, 1.f));
        juce::ColourGradient cg (rubyHi.withAlpha (0.85f), 0.f, bar.getY(), ruby.withAlpha (0.55f), 0.f, bar.getBottom(), false);
        g.setGradientFill (cg); g.fillRect (bar);
        g.setColour (rubyHi.withAlpha (0.9f)); g.fillRect (bar.getX(), pl.getBottom() - pl.getHeight() * peaks[(size_t) b] - 1.f, bar.getWidth(), 1.5f);
    }
    // ... and a muted hologram layer over them: no glow, faded, flickering on the beat at about 33%
    {
        const float pulse = 0.5f + 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * beat * 2.0);
        const int tick = (int) (beat * 8.0);
        const float drop = hash (tick, deck * 7 + 3) > 0.86f ? 0.35f : 1.f;   // now and then it stutters
        const float a = 0.33f * (0.7f + 0.3f * pulse) * drop;
        for (int b = 0; b < nb; ++b)
        {
            const float lv = bars[(size_t) b] * 0.96f;
            if (lv < 0.01f) continue;
            auto bar = juce::Rectangle<float> (pl.getX() + b * bw + 1.f, pl.getBottom() - pl.getHeight() * lv, bw - 2.f, pl.getHeight() * lv);
            const float jx = (hash (tick, b) - 0.5f) * 1.2f;   // a little horizontal jitter, like a bad projection
            g.setColour (holo.withAlpha (a * 0.55f));
            for (float y = bar.getBottom() - 1.f; y > bar.getY(); y -= 2.f) g.fillRect (bar.getX() + jx, y, bar.getWidth(), 1.f);
            g.setColour (holo.withAlpha (a)); g.drawRect (bar.translated (jx, 0.f), 0.6f);
        }
    }

    // the EQ curve: continuous, bright, on top
    {
        juce::Path curve, fill;
        for (float x = pl.getX(); x <= pl.getRight(); x += 1.5f)
        {
            const float y = yOf ((float) response (hzOf (x)));
            if (x == pl.getX()) { curve.startNewSubPath (x, y); fill.startNewSubPath (x, yOf (0.f)); }
            else curve.lineTo (x, y);
            fill.lineTo (x, y);
        }
        fill.lineTo (pl.getRight(), yOf (0.f)); fill.closeSubPath();
        const juce::Colour cc = on ? phos : stencil.withAlpha (0.6f);
        g.setColour (cc.withAlpha (0.08f)); g.fillPath (fill);
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.strokePath (curve, juce::PathStrokeType (3.5f));
        g.setColour (cc.withAlpha (0.35f)); g.strokePath (curve, juce::PathStrokeType (3.f));
        g.setColour (cc); g.strokePath (curve, juce::PathStrokeType (1.6f));
    }
    // band handles 1-8 (hollow and dim = band off)
    for (int b = 0; b < Params::numEqBands; ++b)
    {
        auto h = handle (b);
        const bool bon = val (eqId (b, "On").toRawUTF8()) > 0.5f;
        const bool hot = dragBand == b || hover == b;
        auto hr = juce::Rectangle<float> (13.f, 13.f).withCentre (h);
        g.setColour (juce::Colours::black.withAlpha (bon ? 0.85f : 0.5f)); g.fillEllipse (hr.expanded (1.f));
        g.setColour ((on && bon) ? (hot ? paper : phos) : stencil.withAlpha (bon ? 0.8f : 0.45f));
        g.drawEllipse (hr.reduced (0.5f), hot ? 2.f : 1.3f);
        g.setFont (mono (8.f)); fitText (g, juce::String (b + 1), hr, juce::Justification::centred);
        if (hot)
        {
            const float hz = val (eqId (b, "Hz").toRawUTF8()), db = val (eqId (b, "Db").toRawUTF8());
            const char* tn[5] { "LOW SHELF", "BELL", "HIGH SHELF", "HIGH CUT", "LOW CUT" };
            juce::String t = juce::String (tn[Params::eqBandType[b]]) + " " + (hz >= 1000.f ? juce::String (hz / 1000.f, 2) + "k" : juce::String ((int) hz)) + "Hz";
            if (! eqIsCut (b)) t << " " << (db >= 0 ? "+" : "") << juce::String (db, 1) << "dB";
            t << " Q" << juce::String (val (eqId (b, "Q").toRawUTF8()), 1) << (bon ? "" : " OFF");
            auto tip = juce::Rectangle<float> (juce::jlimit (pl.getX(), pl.getRight() - 160.f, h.x - 80.f), h.y < pl.getCentreY() ? h.y + 10.f : h.y - 22.f, 160.f, 12.f);
            g.setColour (juce::Colours::black.withAlpha (0.85f)); g.fillRect (tip);
            g.setColour (paper); fitText (g, t, tip, juce::Justification::centred);
        }
    }
    // out meter (right edge): the loop's level after the EQ
    {
        auto& sb = proc.getDeck (deck).loopScope;
        float pk = 0.f;
        for (int i = 0; i < 512; ++i) pk = juce::jmax (pk, std::abs (sb.data[(size_t) ((sb.write.load() - 1 - i) & (ScopeBuffer::size - 1))]));
        const float lv = juce::jlimit (0.f, 1.f, (juce::Decibels::gainToDecibels (pk, -60.f) + 60.f) / 60.f);
        auto m = juce::Rectangle<float> (pl.getRight() + 3.f, pl.getY(), 4.f, pl.getHeight());
        g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (m);
        g.setColour (lv > 0.97f ? rec : phos.withAlpha (0.8f)); g.fillRect (m.withTop (m.getBottom() - m.getHeight() * lv));
    }

    tags.clear();
    if (! bare)
    {
    g.setFont (mono (8.5f));
    float x = f.getX() + 4.f;
    auto tag = [&] (int id, const juce::String& t, bool lit, juce::Colour c)
    {
        const float w = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) + 8.f;
        juce::Rectangle<float> tr (x, f.getY() + 2.f, w, 12.f);
        g.setColour (lit ? c.withAlpha (0.22f) : juce::Colours::transparentBlack); g.fillRoundedRectangle (tr, 2.f);
        g.setColour (lit ? c : stencil.withAlpha (0.7f)); g.drawRoundedRectangle (tr, 2.f, 0.8f);
        fitText (g, t, tr, juce::Justification::centred);
        tags.push_back ({ tr, id });
        x += w + 3.f;
    };
    g.setColour (cyan.withAlpha (0.85f));
    fitText (g, "TRACK EQ", juce::Rectangle<float> (x, f.getY() + 2.f, 52.f, 12.f), juce::Justification::centredLeft);
    x += 54.f;
    tag (tgOn, on ? "ON" : "BYP", on, phos);
    tag (tgFlat, "FLAT", false, phos);
    tag (tgFxLoop, "FX>LOOP", val ("loopFx") > 0.5f, orange);
    tag (tgFxKit, "FX>KIT", val ("kitFx") > 0.5f, orange);
    // bottom-right: output and the two volumes (drag up / down)
    {
        float bx = pl.getRight() - 4.f;
        auto btag = [&] (int id, const juce::String& t)
        {
            const float w = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) + 8.f;
            juce::Rectangle<float> tr (bx - w, pl.getY() + 2.f, w, 12.f);
            g.setColour (juce::Colours::black.withAlpha (0.7f)); g.fillRoundedRectangle (tr, 2.f);
            g.setColour (dragTag == id ? paper : cyan); g.drawRoundedRectangle (tr, 2.f, 0.8f);
            fitText (g, t, tr, juce::Justification::centred);
            tags.push_back ({ tr, id });
            bx -= w + 3.f;
        };
        btag (tgKitVol, "KIT " + juce::String (juce::roundToInt (val ("kitVol") * 100.f)) + "%");
        // band chips 1-8: click to switch a band on / off
        float cx = pl.getX() + 2.f;
        for (int b = 0; b < Params::numEqBands; ++b)
        {
            const bool bon = val (eqId (b, "On").toRawUTF8()) > 0.5f;
            juce::Rectangle<float> cr (cx, pl.getY() + 2.f, 13.f, 12.f);
            g.setColour (bon ? phos.withAlpha (0.25f) : juce::Colours::black.withAlpha (0.7f)); g.fillRoundedRectangle (cr, 2.f);
            g.setColour (bon ? phos : stencil.withAlpha (0.6f)); g.drawRoundedRectangle (cr, 2.f, 0.8f);
            fitText (g, juce::String (b + 1), cr, juce::Justification::centred);
            tags.push_back ({ cr, tgBand + b });
            cx += 15.f;
        }
        btag (tgLoopVol, "LOOP " + juce::String (juce::roundToInt (val ("loopVol") * 100.f)) + "%");
        const float o = val ("eqOut");
        btag (tgOut, "OUT " + juce::String (o >= 0 ? "+" : "") + juce::String (o, 1));
    }
    }
    else
    {
        g.setFont (mono (8.5f)); g.setColour (cyan.withAlpha (0.85f));
        fitText (g, "TRACK EQ", f.reduced (6.f, 3.f).removeFromTop (12.f), juce::Justification::centredLeft);
    }
    modeTabs();

    // CRT: scanlines and vignette, as on the other screens
    // made once per size into a picture at the screen's pixel scale (the radial shading cost a lot on every frame)
    const float ps = juce::jmax (1.f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int iw = juce::roundToInt (f.getWidth() * ps), ih = juce::roundToInt (f.getHeight() * ps);
    if (iw <= 0 || ih <= 0) return;
    if (! crtImg.isValid() || crtImg.getWidth() != iw || crtImg.getHeight() != ih)
    {
        crtImg = juce::Image (juce::Image::ARGB, iw, ih, true);
        juce::Graphics ig (crtImg);
        ig.addTransform (juce::AffineTransform::scale (ps));
        const auto lf = f.withZeroOrigin();
        ig.setColour (juce::Colours::black.withAlpha (0.14f));
        for (float y = 0.f; y < lf.getBottom(); y += 3.f) ig.fillRect (0.f, y, lf.getWidth(), 1.f);
        juce::ColourGradient vg (juce::Colours::transparentBlack, lf.getCentreX(), lf.getCentreY(), juce::Colours::black.withAlpha (0.4f), 0.f, 0.f, true);
        ig.setGradientFill (vg); ig.fillRect (lf);
    }
    g.drawImageTransformed (crtImg, juce::AffineTransform::scale (1.f / ps).translated (f.getX(), f.getY()));
}

void EqScreen::mouseMove (const juce::MouseEvent& e)
{
    int h = -1;
    float best = 10.f;
    for (int b = 0; b < Params::numEqBands && mode == 0; ++b) if (const float d = handle (b).getDistanceFrom (e.position); d < best) { best = d; h = b; }
    if (h != hover) { hover = h; repaint(); }
}

void EqScreen::mouseDown (const juce::MouseEvent& e)
{
    dragBand = -1; dragTag = -1;
    if (e.mods.isPopupMenu())
    {
        // right-click: menus only. A band's handle: the band's menu; the tabs, tags and the rest: the deck menu
        float best = 12.f; int b = -1;
        if (mode == 0)
        {
            bool onTag = false;
            for (int m = 0; m < 3; ++m) onTag |= modeTag (m).contains (e.position);
            for (auto& t : tags) onTag |= t.r.contains (e.position);
            if (! onTag) for (int q = 0; q < Params::numEqBands; ++q) if (const float d = handle (q).getDistanceFrom (e.position); d < best) { best = d; b = q; }
        }
        if (b < 0) { RightClickGuard::toParent (*this, e); return; }
        juce::PopupMenu m;
        m.addSectionHeader ("EQ BAND " + juce::String (b + 1));
        m.addItem (1, val (eqId (b, "On").toRawUTF8()) > 0.5f ? "Switch this band off" : "Switch this band on");
        juce::Component::SafePointer<EqScreen> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, b] (int res)
        {
            if (safe == nullptr || res != 1) return;
            const auto id = eqId (b, "On");
            safe->set (id.toRawUTF8(), safe->val (id.toRawUTF8()) > 0.5f ? 0.f : 1.f);
            safe->repaint();
        });
        return;
    }
    for (int m = 0; m < 3; ++m)
        if (modeTag (m).contains (e.position)) { mode = m; takeOut.setVisible (m == 1); if (onModeChange) onModeChange(); repaint(); return; }
    if (mode == 2) return;
    for (auto& t : tags)
        if (t.r.contains (e.position))
        {
            switch (t.id)
            {
                case tgOn:     set ("eqOn", val ("eqOn") > 0.5f ? 0.f : 1.f); break;
                case tgFxLoop: set ("loopFx", val ("loopFx") > 0.5f ? 0.f : 1.f); break;
                case tgFxKit:  set ("kitFx", val ("kitFx") > 0.5f ? 0.f : 1.f); break;
                case tgFlat:
                    for (int b = 0; b < Params::numEqBands; ++b)
                    {
                        set (eqId (b, "Db").toRawUTF8(), 0.f); set (eqId (b, "Hz").toRawUTF8(), Params::eqBandHz[b]);
                        set (eqId (b, "Q").toRawUTF8(), Params::eqBandQ[b]); set (eqId (b, "On").toRawUTF8(), Params::eqBandOn[b] ? 1.f : 0.f);
                    }
                    set ("eqOut", 0.f);
                    break;
                case tgSmpRec:  if (val0 ("rec") < 0.5f && onRecPress) onRecPress();
                                setG ("rec", val0 ("rec") > 0.5f ? 0.f : 1.f); break;
                case tgSmpTo:   if (onToPick) onToPick(); setG ("recTarget", (float) (((int) val0 ("recTarget") + 1) % Params::numDecks)); break;
                case tgSmpBar:  setG ("recQuant", val0 ("recQuant") > 0.5f ? 0.f : 1.f); break;
                case tgSmpMon:  setG ("inMon", val0 ("inMon") > 0.01f ? 0.f : 0.8f); break;
                default:
                    if (t.id >= tgBand) { const auto id = eqId (t.id - tgBand, "On"); set (id.toRawUTF8(), val (id.toRawUTF8()) > 0.5f ? 0.f : 1.f); break; }
                    if (t.id >= tgSmpSrc) { setG ("recSource", (float) (t.id - tgSmpSrc)); proc.updateComputerCapture(); break; }
                    dragTag = t.id; dragStartY = e.position.y;
                    dragStartV = val (t.id == tgOut ? "eqOut" : (t.id == tgLoopVol ? "loopVol" : "kitVol"));
                    break;
            }
            repaint();
            return;
        }
    float best = 12.f;
    for (int b = 0; b < Params::numEqBands; ++b) if (const float d = handle (b).getDistanceFrom (e.position); d < best) { best = d; dragBand = b; }
    if (dragBand >= 0)
    {
        const auto onId = eqId (dragBand, "On");
        if (val (onId.toRawUTF8()) < 0.5f) set (onId.toRawUTF8(), 1.f);   // grabbing an off band switches it on
        for (const char* w : { "Hz", "Db" }) if (auto* p = prm (eqId (dragBand, w).toRawUTF8())) p->beginChangeGesture();
    }
}

void EqScreen::mouseDrag (const juce::MouseEvent& e)
{
    if (dragTag >= 0)
    {
        const float dy = dragStartY - e.position.y;
        if (dragTag == tgOut) set ("eqOut", dragStartV + dy * 0.15f);
        else set (dragTag == tgLoopVol ? "loopVol" : "kitVol", dragStartV + dy * 0.01f);
        repaint();
        return;
    }
    if (dragBand < 0) return;
    if (! eqIsCut (dragBand)) set (eqId (dragBand, "Db").toRawUTF8(), dbOf (e.position.y));
    set (eqId (dragBand, "Hz").toRawUTF8(), hzOf (e.position.x));
    repaint();
}

void EqScreen::mouseUp (const juce::MouseEvent&)
{
    if (dragBand >= 0)
        for (const char* w : { "Hz", "Db" }) if (auto* p = prm (eqId (dragBand, w).toRawUTF8())) p->endChangeGesture();
    dragBand = -1; dragTag = -1;
    repaint();
}

void EqScreen::mouseDoubleClick (const juce::MouseEvent& e)
{
    // double-click a handle: that band back to 0 dB
    for (int b = 0; b < Params::numEqBands && mode == 0; ++b)
        if (handle (b).getDistanceFrom (e.position) < 10.f) { set (eqId (b, "Db").toRawUTF8(), 0.f); repaint(); break; }
}

void EqScreen::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (mode != 0) return;
    // the wheel over a handle sets that band's Q (width; resonance on the cuts)
    int b = hover;
    float best = 30.f;
    if (b < 0) for (int k = 0; k < Params::numEqBands; ++k) if (const float d = handle (k).getDistanceFrom (e.position); d < best) { best = d; b = k; }
    if (b >= 0) { const auto id = eqId (b, "Q"); set (id.toRawUTF8(), val (id.toRawUTF8()) * (w.deltaY > 0 ? 1.12f : 1.f / 1.12f)); repaint(); }
}

DeckStrip::DeckStrip (MeltdeckProcessor& p, int d, const SkinState& s)
    : Plate (s, deckCol[d], 11 + d * 17), proc (p), deck (d), col (deckCol[d]),
      art (p, d, s), scope (p.getDeck (d).scope, deckCol[d]), spec (p, d, deckCol[d]),
      bpm (p, d, deckCol[d]),
      playBtn (p, "PLAY", p.targetForPlay (d)), stopBtn (p, "STOP", -1), wave (p, d, s), vis (s, deckCol[d], 11 + d * 17), eq (p, d)
{
    rclick::flag (*this);
    addAndMakeVisible (vis);
    vis.setLabel ("VIS-" + juce::String (d + 1) + "  SIGNAL MONITOR");
    addAndMakeVisible (eq);
    eq.onModeChange = [this] { vis.setVisible (true); if (eq.mode == 1) { recToPicked = false; recToOwnDeck(); } };   // SAMPLER: records into this deck
    title.setText ("DECK " + juce::String (d + 1), juce::dontSendNotification);
    title.setFont (ck::serif (17.f));
    title.setJustificationType (juce::Justification::centred);
    title.setColour (juce::Label::textColourId, col);
    info.setFont (bold (10.f));
    info.setColour (juce::Label::textColourId, dim);
    info.setJustificationType (juce::Justification::centredRight);
    trackTitle.setFont (bold (14.f));
    trackArtist.setFont (juce::FontOptions (12.f));
    trackArtist.setColour (juce::Label::textColourId, dim);
    stemStatus.setFont (bold (9.5f));
    stemStatus.setColour (juce::Label::textColourId, dim);
    stemStatus.setJustificationType (juce::Justification::centred);
    for (auto* c : std::initializer_list<juce::Component*> { &title, &info, &trackTitle, &trackArtist, &stemStatus, &art, &scope, &spec,
                                                              &loadBtn, &stemsBtn, &gridBtn, &playBtn, &stopBtn, &wave, &bpm,
                                                              &zoomKnob, &zoomLabel })
        addAndMakeVisible (c);
    scope.toFront (false);   // scope overlays the bottom of the artwork

    gridBtn.setTooltip ("Press on a downbeat: lines this deck's beat grid up with that point");
    gridBtn.onClick = [this] { if (! proc.learnMode.load()) proc.sendCommand (MeltdeckProcessor::CmdType::SetGrid, deck); };

    // waveform zoom: whole track, 32, 16, 8, 4, 1 bar
    zoomKnob.setRange (0.0, 5.0, 1.0);
    zoomKnob.setVelocityBasedMode (false);
    zoomKnob.setMouseDragSensitivity (120);
    zoomKnob.setColour (juce::Slider::rotarySliderFillColourId, col);
    zoomKnob.textFromValueFunction = [] (double v) { const char* n[] { "ALL", "32B", "16B", "8B", "4B", "1B" }; return juce::String (n[juce::jlimit (0, 5, (int) v)]); };
    for (int z = 0; z < 6; ++z) { zoomKnob.detents.push_back (z); zoomKnob.majorDetent.push_back (true); }
    zoomKnob.setValue (std::round ((double) proc.apvts.state.getProperty ("zoom" + juce::String (d), 0)), juce::dontSendNotification);
    wave.zoom = juce::jlimit (0.0, 5.0, (double) proc.apvts.state.getProperty ("zoom" + juce::String (d), 0));
    wave.onZoom = [this]   // pinch / scroll over the waveform: the knob shows the nearest step
    {
        zoomKnob.setValue (std::round (wave.zoom), juce::dontSendNotification);
        proc.apvts.state.setProperty ("zoom" + juce::String (deck), wave.zoom, nullptr);
    };
    zoomKnob.onValueChange = [this]
    {
        wave.zoom = zoomKnob.getValue();
        proc.apvts.state.setProperty ("zoom" + juce::String (deck), wave.zoom, nullptr);
        wave.repaint();
    };
    zoomKnob.setTooltip ("Waveform zoom: whole track / 32 / 16 / 8 / 4 / 1 bar. Or pinch, or scroll up / down, over the waveform");
    zoomLabel.setText ("ZOOM", juce::dontSendNotification);
    zoomLabel.setFont (bold (9.f));
    zoomLabel.setColour (juce::Label::textColourId, dim);
    zoomLabel.setJustificationType (juce::Justification::centred);

    playBtn.setColour (juce::TextButton::buttonOnColourId, col);
    stemsBtn.setColour (juce::TextButton::buttonOnColourId, stemCol[0]);
    loadBtn.onClick = [this] { chooseFile(); };
    addAndMakeVisible (deckMenuBtn);
    deckMenuBtn.setTooltip ("Deck menu: load a track, start a fresh deck, export loops / MIDI / stems");
    deckMenuBtn.onClick = [this] { showDeckMenu(); };
    playBtn.onClick = [this] { if (! proc.learnMode.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, deck); };
    stopBtn.onClick = [this] { if (! proc.learnMode.load()) proc.sendCommand (MeltdeckProcessor::CmdType::Stop, deck); };
    stemsBtn.onClick = [this] { proc.requestStems (deck); };
    stemsBtn.setTooltip ("Separate this track into Vocals / Drums / Bass (<230 Hz) / Music (230 Hz-20 kHz)");

    for (int c = 0; c < Params::numCues; ++c) addAndMakeVisible (pads.add (new CuePad (p, d, c)));

    auto add = [&] (juce::OwnedArray<ParamControl>& arr, const char* id, const char* label, juce::Colour c)
    { return addAndMakeVisible (arr.add (new ParamControl (p, Params::d (d, id), label, c))), arr.getLast(); };

    // Tab row: clicking a tab only SHOWS that effect's page (nothing switches on or off, so a running loop keeps
    // its start point). Each page has its own ON switch. A tab is lit while its effect is on.
    // Shift-click a tab to switch its effect on/off without leaving the page you're on.
    const char* tabIds[] { "loop", "repeat", "stutter", "chop", "glitch", "tdist", "seq", "pads", "kit" };
    const char* tabNames[] { "Loop", "Repeat", "Stutter", "Chop", "Glitch", "Time", "Seq", "Pads", "Kit" };
    for (int t = 0; t < pgMore; ++t)
    {
        auto* b = tabs.add (new juce::TextButton (juce::String (tabNames[t]).toUpperCase()));
        addAndMakeVisible (b);
        b->setColour (juce::TextButton::buttonOnColourId, col);
        b->setColour (juce::TextButton::textColourOnId, ink);
        b->setTooltip ("Show the " + juce::String (tabNames[t]) + " page (lit = " + tabNames[t] + " is on). Shift-click: switch it on/off from anywhere.");
        tabParam[t] = p.apvts.getRawParameterValue (Params::d (d, tabIds[t]));
        b->onClick = [this, t, id = juce::String (tabIds[t])]
        {
            if (juce::ModifierKeys::currentModifiers.isShiftDown())
            {
                if (auto* prm = proc.apvts.getParameter (Params::d (deck, id.toRawUTF8())))
                    prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.f : 1.f);
                return;
            }
            setFocus (t);
        };
        // the effect's own ON switch, first on its page (the KIT page has its own header)
        if (t != pgKit && t != pgPads) add (pageCtrls[t], tabIds[t], (juce::String (tabNames[t]) + " On").toRawUTF8(), col);
        if (t == pgSeq || t == pgPads) b->setVisible (false);   // no SEQ / PADS tabs: the sequencer is under the waveform, slice pads are in MORE
        if (t >= pgRepeat && t <= pgTime)   // EFFECTS: their own group and colour (LOOP and KIT are the main tabs)
        {
            b->setColour (juce::TextButton::buttonOnColourId, ck::orange);
            b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1c2027));
        }
    }
    addAndMakeVisible (moreTab);
    moreTab.onClick = [this] { setFocus (pgMore); };
    moreTab.setTooltip ("Cue mode, sample wrap, hit velocity");
    add (sideToggles, "keylock", "Key", col)->getButton()->setTooltip ("Keylock (master tempo): change tempo without changing pitch");
    add (sideToggles, "rev", "Rev", col);
    add (sideToggles, "quant", "Quant", deckCol[1])->getButton()->setTooltip ("Grid lock: jumps land on the grid and a synced deck is held on the master beat");
    stretchBox = std::make_unique<ParamControl> (p, Params::d (d, "stretch"), "Stretch", col);
    stretchBox->setLabelVisible (false);
    addAndMakeVisible (*stretchBox);

    // Mixer: always visible
    add (mixKnobs, "gain", "Volume", col); add (mixKnobs, "pan", "Pan", col); add (mixKnobs, "pitch", "Pitch", col);
    add (mixKnobs, "filter", "Filter", col); add (mixKnobs, "rate", "Rate", col); add (mixKnobs, "jumpQ", "Jump Grid", deckCol[1]);
    trimKnob = std::make_unique<ParamControl> (p, Params::d (d, "trim"), "Gain dB", col);
    addAndMakeVisible (*trimKnob);

    // Pages
    auto page = [&] (int pg, const char* id, const char* label) { add (pageCtrls[pg], id, label, col); };
    page (pgLoop, "loopAud", "Loop Audio");
    pageCtrls[pgLoop].getLast()->getButton()->setTooltip ("LOOP AUDIO: the track's sound on / off (one click; LOOP VOL stays where it is). LOOP ON is the repeat mode, not the sound");
    page (pgLoop, "loopLen", "Loop Len");
    pageHelp[pgLoop] = "LOOP ON: repeats the next Loop Len from the grid point at the playhead. LOOP AUDIO: the track's sound on / off.";
    page (pgRepeat, "repLen", "Repeat Len"); page (pgRepeat, "repKit", "Kit Too");
    pageHelp[pgRepeat] = "REPEAT: beat-repeats Repeat Len; the track keeps running underneath (slip). Kit Too: the kit repeats with it.";
    page (pgStutter, "stutRate", "Rate"); page (pgStutter, "stutRoll", "Roll"); page (pgStutter, "stutDecay", "Decay"); page (pgStutter, "stutKit", "Kit Too");
    pageHelp[pgStutter] = "STUTTER: retriggers a grid slice of Rate. Roll speeds it up while held, Decay fades each hit. Kit Too: the kit stutters with it.";
    page (pgChop, "chopRate", "Step"); page (pgChop, "chopLen", "Len"); page (pgChop, "chopPos", "Pos"); page (pgChop, "chopKit", "Kit Too");
    pageHelp[pgChop] = "CHOP: every Step, plays a grid slice picked from a Len-long window placed by Pos. Kit Too: the kit is chopped with it.";
    page (pgGlitch, "glitchGrid", "Step"); page (pgGlitch, "glitchLen", "Len"); page (pgGlitch, "glitchPos", "Pos");
    page (pgGlitch, "glitchAmt", "Chance"); page (pgGlitch, "glitchSize", "Size"); page (pgGlitch, "mash", "Mash");
    page (pgGlitch, "glitchMode", "Mode"); page (pgGlitch, "glitchKit", "Kit Too");
    pageHelp[pgGlitch] = "GLITCH: like Chop, but each Step rolls Chance and plays a glitch (Mode). Mash corrupts it. Kit Too: the kit glitches with it.";
    page (pgTime, "tdDepth", "Depth"); page (pgTime, "tdMode", "Mode");
    pageHelp[pgTime] = "TIME bends the track speed while ON. Tape Stop: slows to a stop (Depth = how long). Wobble: speed swings each beat. Half Time: half speed. Warp: speed drifts. Rewind: plays back fast.";
    page (pgSeq, "seqRate", "Step");
    pageHelp[pgSeq] = "";   // the SEQ page shows the six effect lanes; the sequencer itself is under the waveform
    page (pgMore, "cueMode", "Cue Mode"); page (pgMore, "wrap", "Wrap"); page (pgMore, "hitVel", "Velocity");
    // slice pads (MIDI ch 2-5 and KEYS) live here now: the PADS tab is gone
    page (pgMore, "hitLen", "Length"); page (pgMore, "hitMode", "Trigger"); page (pgMore, "hitVoices", "Voices");
    pageHelp[pgMore] = "Cue Mode: Trigger or Gate. Wrap: loop the sample. Length / Trigger / Voices: how slice hits play (slices are set on the LOOP tab).";
    // slices live on the LOOP tab
    add (sliceCtrls, "pads", "Slices On", col);
    add (sliceCtrls, "sliceMode", "Slice By", col);
    add (sliceCtrls, "slices", "Cuts", col);
    add (sliceCtrls, "hitQ", "Hit Quant", deckCol[1]);
    add (sliceCtrls, "sliceSnap", "Snap", col);
    add (sliceCtrls, "sliceRange", "Range", col);
    add (sliceCtrls, "sliceGrid", "Space", col);
    for (auto* b : { &sliceHereBtn, &sliceResetBtn }) addChildComponent (*b);
    sliceHereBtn.setTooltip ("Move the slices so slice 1 starts at the playhead: slice anywhere in the track, not only from cue 1");
    sliceResetBtn.setTooltip ("Back to the slices from Slice By (drops any lines you moved)");
    sliceHereBtn.onClick = [this] { auto& dd = proc.getDeck (deck); dd.sliceHere (dd.uiPos.load()); wave.repaint(); };
    sliceResetBtn.onClick = [this] { proc.getDeck (deck).resetSlices(); wave.repaint(); };
    pageHelp[pgLoop] = "LOOP: repeats Loop Len from the playhead. SLICES: drag a slice line on the waveform to move it (Shift = all). Hit Quant times hot cues and slice hits.";

    auto& dk = proc.getDeck (d);
    juce::ignoreUnused (dk);
    // the sequencer lives under the waveform; the SEQ page shows all six effect lanes for the same steps
    seqStrip = std::make_unique<SeqStrip> (p, d, col, s);
    addAndMakeVisible (*seqStrip);
    seqGrid = std::make_unique<DeckLaneGrid> (p, d, *seqStrip, col, s);
    addChildComponent (*seqGrid);
    seqStrip->onEdit = [this] { if (seqGrid->isVisible()) seqGrid->repaint(); };
    addChildComponent (seqClear);
    seqClear.setTooltip ("Clear all six effect lanes (the slice lane stays)");
    seqClear.onClick = [this] { proc.getDeck (deck).clearSeq (false, true); seqGrid->repaint(); seqStrip->repaint(); };
    kitPage = std::make_unique<KitPage> (p, d, col, s);
    addChildComponent (*kitPage);
    outJack.col = col;
    outJack.setTooltip ("OUT: drag a cable onto another deck to feed this deck into it (its inserts, mute, volume), "
                        "or onto the top bar for master. Click to send it back to master.");
    addAndMakeVisible (outJack);
    takeDrag.col = col;
    takeDrag.setTooltip ("EXP: drag this deck's file from the last TAKE into your DAW (arm the deck and record a TAKE first)");
    takeDrag.ready = [this] { return proc.lastTakeFile (deck + 1).existsAsFile(); };
    takeDrag.makeFile = [this] { return proc.lastTakeFile (deck + 1); };
    addAndMakeVisible (takeDrag);
    // LOOP tab: DRAG LOOP, its length and the effect printed on it
    loopDrag.col = col;
    loopDrag.setTooltip ("DRAG LOOP: drag the loop into your DAW or a folder as a WAV. It starts at the bar the playhead is in, "
                         "at the track's own tempo. The boxes beside it set the length and the effect printed on top.");
    loopDrag.ready = [this] { return proc.getDeck (deck).getSampleForGui() != nullptr; };
    loopDrag.makeFiles = [this]
    {
        const int bars = 1 << juce::jlimit (0, 4, loopBarsBox.getSelectedId() - 1);
        return proc.exportLoop (deck, bars, loopFxBox.getSelectedId() - 2);
    };
    addChildComponent (loopDrag);
    addChildComponent (loopTakesBtn);
    loopTakesBtn.setTooltip ("TAKE LANES: build the running loop from takes of the track, stem by stem (for example the drums of bar 5 under the bass of bar 1). Needs LOOP ON and stems. Every loop place keeps its own takes");
    loopTakesBtn.onClick = [this]
    {
        juce::CallOutBox::launchAsynchronously (std::make_unique<TakeLanesPanel> (proc, deck, -1, 0, deckCol[deck]), loopTakesBtn.getScreenBounds(), nullptr);
    };
    for (int b = 0; b < 5; ++b) loopBarsBox.addItem (juce::String (1 << b) + ((1 << b) == 1 ? " bar" : " bars"), b + 1);
    loopBarsBox.setSelectedId ((int) proc.apvts.state.getProperty ("loopDragBars" + juce::String (d), 3), juce::dontSendNotification);
    loopBarsBox.onChange = [this] { proc.apvts.state.setProperty ("loopDragBars" + juce::String (deck), loopBarsBox.getSelectedId(), nullptr); };
    loopBarsBox.setTooltip ("How long the dragged loop is");
    addChildComponent (loopBarsBox);
    {
        const char* fx[] { "+ FX as set", "Dry", "+ Repeat", "+ Stutter", "+ Chop", "+ Glitch", "+ Time" };
        for (int k = 0; k < 7; ++k) loopFxBox.addItem (fx[k], k + 1);
    }
    loopFxBox.setSelectedId ((int) proc.apvts.state.getProperty ("loopDragFx" + juce::String (d), 2), juce::dontSendNotification);
    loopFxBox.onChange = [this] { proc.apvts.state.setProperty ("loopDragFx" + juce::String (deck), loopFxBox.getSelectedId(), nullptr); };
    loopFxBox.setTooltip ("What is printed on the dragged loop. FX as set: the deck's effects and their SEQ lanes as they are now. "
                          "Dry: no effects. + Repeat / Stutter / Chop / Glitch / Time: only that effect, on all the way (with its settings)");
    addChildComponent (loopFxBox);
    muteBtn = std::make_unique<ParamControl> (p, Params::d (d, "mute"), "M", rec);
    soloBtn = std::make_unique<ParamControl> (p, Params::d (d, "solo"), "S", learn);
    armBtn = std::make_unique<ParamControl> (p, Params::d (d, "arm"), "Arm", rec);
    armBtn->getButton()->setTooltip ("Arm: this deck gets its own file when you record a TAKE (top bar)");
    addAndMakeVisible (*armBtn);
    muteBtn->getButton()->setTooltip ("Mute this deck");
    soloBtn->getButton()->setTooltip ("Solo: only soloed decks are heard");
    addAndMakeVisible (*muteBtn);
    addAndMakeVisible (*soloBtn);
    addChildComponent (expandBtn);
    expandBtn.setColour (juce::TextButton::buttonColourId, col.withAlpha (0.35f));
    expandBtn.setTooltip ("Open this deck (or click anywhere on the card)");
    expandBtn.onClick = [this] { if (onSelect != nullptr) onSelect(); };
    helpLabel.setFont (juce::FontOptions (11.f));
    helpLabel.setColour (juce::Label::textColourId, dim);
    helpLabel.setJustificationType (juce::Justification::centredLeft);
    helpLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (helpLabel);

    for (int st = 0; st < Params::numStems; ++st)
    {
        add (stemKnobs, Params::stemVolIDs[st], Params::stemShort[st], stemCol[st])->setLabelVisible (false);
        auto* m = add (stemMutes, Params::stemMuteIDs[st], Params::stemShort[st], panel2);
        // lit as liquid glass in the stem's colour while the stem plays; click = off (dark), click again = on
        m->getButton()->getProperties().set ("glass", (juce::int64) stemCol[st].getARGB());
        m->getButton()->getProperties().set ("glassInv", true);
        m->getButton()->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0a0c12));
        m->getButton()->setColour (juce::TextButton::textColourOnId, stemCol[st].withAlpha (0.8f));
        m->getButton()->setTooltip (juce::String (Params::stemNames[st]) + ": click to turn the stem off (dark key), click again to turn it on (lit key)");
    }
    // stems: slide buttons in the row under the sequencer (click = mute, drag = volume)
    for (int st = 0; st < Params::numStems; ++st)
    {
        auto* ss = stemSlides.add (new StemSlide (p, d, st, stemCol[st]));
        addAndMakeVisible (ss);
        ss->setTooltip (juce::String (Params::stemNames[st]) + ": click = mute / unmute, drag up / down = volume, double-click = 100%");
        stemKnobs[st]->setVisible (false); stemMutes[st]->setVisible (false);
    }
    // KIT / LOOP / MORE: tall tabs left of the pages (KIT on top)
    {
        const int pgs[3] { pgKit, pgLoop, pgMore };
        const char* nm[3] { "KIT", "LOOP", "MORE" };
        for (int k = 0; k < 3; ++k)
        {
            auto* vt = vTabs.add (new VertTab (nm[k], col));
            addAndMakeVisible (vt);
            vt->onClick = [this, pg = pgs[k]] { setFocus (pg); };
        }
        for (auto* t : tabs) t->setVisible (false);
        moreTab.setVisible (false);
    }
    // the screen section: EQ / SMP / VIS above the screen
    {
        const char* sn[3] { "EQ", "SAMPLER", "VIS + MACROS" };
        for (int k = 0; k < 3; ++k)
        {
            addAndMakeVisible (scrTabs[k]);
            scrTabs[k].setButtonText (sn[k]);
            scrTabs[k].setColour (juce::TextButton::buttonOnColourId, col);
            scrTabs[k].setColour (juce::TextButton::textColourOnId, ink);
            scrTabs[k].onClick = [this, k] { if (k == 1) { recToPicked = false; recToOwnDeck(); } setScreenMode (k); };
        }
        const char* gn[2] { "CHOP  STUTTER  REPEAT", "GLITCH  TIME" };
        for (int k = 0; k < 2; ++k)
        {
            addAndMakeVisible (fxGroupTabs[k]);
            fxGroupTabs[k].setButtonText (gn[k]);
            fxGroupTabs[k].setColour (juce::TextButton::buttonOnColourId, ck::orange);
            fxGroupTabs[k].setColour (juce::TextButton::textColourOnId, ink);
            fxGroupTabs[k].onClick = [this, k] { fxGroup = k; setScreenMode (eq.mode); };
        }
        auto addG = [&] (juce::OwnedArray<ParamControl>& arr, const juce::String& id, const char* label, juce::Colour c)
        { auto* pc = arr.add (new ParamControl (p, id, label, c)); addAndMakeVisible (pc); return pc; };
        addG (eqCtrls, Params::d (d, "eqOn"), "EQ On", col);
        addG (eqCtrls, Params::d (d, "loopFx"), "FX > Loop", ck::orange);
        addG (eqCtrls, Params::d (d, "kitFx"), "FX > Kit", ck::orange);
        addG (msCtrls, Params::d (d, "loopFxM"), "Loop M", ck::orange);
        addG (msCtrls, Params::d (d, "loopFxS"), "Loop S", ck::orange);
        addG (msCtrls, Params::d (d, "kitFxM"), "Kit M", ck::orange);
        addG (msCtrls, Params::d (d, "kitFxS"), "Kit S", ck::orange);
        // LOOP / KIT audio on / off, under EQ ON (one click, the volumes stay)
        addG (msCtrls, Params::d (d, "loopAud"), "Loop", col)->getButton()->setTooltip ("LOOP: the loop (track) audio on / off. LOOP VOL stays where it is");
        addG (msCtrls, Params::d (d, "kit"), "Kit", col)->getButton()->setTooltip ("KIT: the kit on / off (the same as KIT ON)");
        addG (eqCtrls, Params::d (d, "lkDuck"), "Duck", col);
        addG (eqCtrls, Params::d (d, "eqOut"), "EQ Out", col);
        addG (eqCtrls, Params::d (d, "loopVol"), "Loop Vol", col);
        addG (eqCtrls, Params::d (d, "kitVol"), "Kit Vol", col);
        addG (eqCtrls, Params::d (d, "lkDuckAmt"), "Duck Amt", col);
        addChildComponent (duckShapeBtn);
        duckShapeBtn.setTooltip ("Duck shape: attack, hold, release and knee (for the LOOP / KIT duck and the cable duck)");
        duckShapeBtn.onClick = [this] { showDuckShape (false, &duckShapeBtn); };
        for (int b = 0; b < Params::numEqBands; ++b)
        {
            auto* bb = addG (eqBandBtns, Params::d (d, ("eq" + juce::String (b + 1) + "On").toRawUTF8()), "", col);
            if (auto* btn = bb->getButton()) { btn->setButtonText (juce::String (b + 1)); btn->setTooltip ("EQ band " + juce::String (b + 1) + " on / off"); }
            bb->setLabelVisible (false);
        }
        addG (smpCtrls, "recSource", "Source", col);
        addG (smpCtrls, "rec", "REC", rec);
        addG (smpCtrls, "recTarget", "To Deck", col);
        addG (smpCtrls, "recQuant", "Bar Sync", ck::phos);
        recHook.f = [this] { if (! recToPicked && proc.apvts.getRawParameterValue ("rec")->load() < 0.5f) recToOwnDeck(); };
        eq.onRecPress = [this] { if (! recToPicked) recToOwnDeck(); };
        eq.onToPick = [this] { recToPicked = true; };
        toHook.f = [this] { recToPicked = true; };
        smpCtrls[1]->addMouseListener (&recHook, true);
        smpCtrls[2]->addMouseListener (&toHook, true);
        addG (smpCtrls, "inMon", "Monitor", col);
        addChildComponent (smpWav);
        smpWav.setTooltip ("The last recording: drag it onto any deck, or out to your DAW / Finder");
        smpWav.ready = [this] { return juce::File (proc.lastRecordedFile).existsAsFile(); };
        smpWav.makeFile = [this] { return juce::File (proc.lastRecordedFile); };
    }
    eq.bare = true;
    // MACROS: where the CHOP / STUTTER / REPEAT / GLITCH / TIME controls were (those are on macros 1-12 now)
    macros = std::make_unique<MacroPanel> (p, d, col);
    addChildComponent (*macros);
    macros->onOpenRack = [this]
    {
        if (auto* ed = findParentComponentOfClass<MeltdeckEditor>())
        { if (auto* rd = ed->getRackDrawer()) rd->setBus (deck + 1); ed->setRackOpen (true); }
    };
    setScreenMode ((int) proc.apvts.state.getProperty ("scr" + juce::String (d), 2));
    setFocus ((int) proc.apvts.state.getProperty ("focus" + juce::String (d), (int) pgLoop));
}

void DeckStrip::setFocus (int pg)
{
    focus = juce::jlimit (0, (int) numPages - 1, pg);
    if (focus == pgSeq || focus == pgPads) focus = pgKit;
    if (focus >= pgRepeat && focus <= pgTime) { fxGroup = focus >= pgGlitch ? 1 : 0; focus = pgLoop; setScreenMode (2); }   // effects: under the VIS screen
    proc.apvts.state.setProperty ("focus" + juce::String (deck), focus, nullptr);
    for (int p = 0; p < numPages; ++p)
        if (p < pgRepeat || p > pgTime)
            for (auto* c : pageCtrls[p]) c->setVisible (p == focus && ! collapsed);
    for (int k = 0; k < vTabs.size(); ++k) vTabs[k]->setToggleState ((k == 0 && focus == pgKit) || (k == 1 && focus == pgLoop) || (k == 2 && focus == pgMore), juce::dontSendNotification);
    for (int k = 1; k < mixKnobs.size(); ++k)
        if (k != 3) mixKnobs[k]->setVisible (focus == pgLoop && ! collapsed);   // pan .. jump grid: on the LOOP page (Filter lives in the EQ section)
    seqGrid->setVisible (focus == pgSeq && ! collapsed);
    seqClear.setVisible (focus == pgSeq && ! collapsed);
    kitPage->setVisible (focus == pgKit && ! collapsed);
    wave.kitTab = focus == pgKit && ! collapsed;
    wave.repaint();
    seqStrip->setVisible (focus != pgKit && ! collapsed);
    for (auto* pd : pads) pd->setVisible (true);   // open deck: above the waveform on every tab
    // stem volume: slide bars with the KIT in view, knobs (and mute keys) under the LOOP / MORE tabs
    for (auto* ss : stemSlides) ss->setVisible (! collapsed && focus == pgKit);
    for (auto* k : stemKnobs) k->setVisible (! collapsed && focus != pgKit);
    for (auto* m : stemMutes) m->setVisible (! collapsed && focus != pgKit);
    for (auto* c : std::initializer_list<juce::Component*> { &loopDrag, &loopTakesBtn, &loopBarsBox, &loopFxBox, &sliceHereBtn, &sliceResetBtn }) c->setVisible (! collapsed && focus == pgLoop);
    for (auto* c : sliceCtrls) c->setVisible (! collapsed && focus == pgLoop);
    helpLabel.setText (pageHelp[focus], juce::dontSendNotification);
    helpLabel.setVisible (focus != pgSeq && focus != pgKit && ! collapsed);
    resized();
    repaint();
}

void DeckStrip::paintOverChildren (juce::Graphics& g)
{
    if (dragOver)
    {
        g.setColour (col);
        g.drawRoundedRectangle (body().reduced (2.f), 8.f, 3.f);
    }
}

void DeckStrip::applyCardMode()
{
    if (cardModeBtn.getParentComponent() == nullptr)
    {
        cardSeq = (bool) proc.apvts.state.getProperty ("cardSeq" + juce::String (deck), false);
        addChildComponent (cardModeBtn);
        cardModeBtn.setColour (juce::TextButton::buttonOnColourId, col);
        cardModeBtn.setTooltip ("Switch the pad row between the 8 HOT CUES and the kit's SEQUENCE tabs A - D");
        cardModeBtn.onClick = [this]
        {
            cardSeq = ! cardSeq;
            proc.apvts.state.setProperty ("cardSeq" + juce::String (deck), cardSeq, nullptr);
            applyCardMode();
        };
        for (int q = 0; q < bd::numPats; ++q)
        {
            auto& b = seqTabs[q];
            b.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + q)));
            b.setColour (juce::TextButton::buttonOnColourId, col);
            b.setColour (juce::TextButton::textColourOnId, ck::inkC);
            b.setTooltip ("Sequence " + b.getButtonText() + ": click to play it (KIT ON if it was off). While the kit plays it takes over at the CUE timing. "
                          "Right-click: CUE timing (END, 1 BAR .. 1/16, NOW). Lit = playing, blinking = cued, dim = empty");
            b.onClick = [this, q] { playSequence (proc, deck, q); refresh(); };
            b.onRight = [this, q] { showCueMenu (proc, deck, &seqTabs[q]); };
            addChildComponent (b);
        }
    }
    const bool seq = collapsed && cardSeq;
    cardModeBtn.setVisible (collapsed);
    cardModeBtn.setButtonText (cardSeq ? "SEQ" : "CUES");
    cardModeBtn.setToggleState (cardSeq, juce::dontSendNotification);
    for (auto* p : pads) p->setVisible (! seq);
    for (auto& b : seqTabs) b.setVisible (seq);
    resized();
}

void DeckStrip::setCollapsed (bool c)
{
    collapsed = c;
    moveToHosts();
    for (auto* comp : std::initializer_list<juce::Component*> { &info, &trackArtist, &stemStatus, &stemsBtn, &gridBtn, &zoomKnob, &zoomLabel,
                                                               &loadBtn, &deckMenuBtn, stretchBox.get(), seqStrip.get(), armBtn.get(), &takeDrag })
        comp->setVisible (! c);
    for (auto* t : tabs) t->setVisible (false);   // the old tab row: replaced by KIT / LOOP / MORE and the screen section
    moreTab.setVisible (false);
    for (auto* t : vTabs) t->setVisible (! c);
    for (auto* ss : stemSlides) ss->setVisible (! c);
    expandBtn.setVisible (c);
    // a card opens on a click anywhere that isn't a control
    for (auto* comp : std::initializer_list<juce::Component*> { &title, &trackTitle, &art, &scope, &wave, &vis })
        comp->setInterceptsMouseClicks (! c, ! c);
    for (auto* t : sideToggles) t->setVisible (! c);
    for (auto* k : mixKnobs) k->setVisible (! c);
    trimKnob->setVisible (! c);
    mixKnobs[0]->setVisible (true);          // Volume stays on the compact card, so every deck can be mixed without opening it
    mixKnobs[0]->setLabelVisible (! c);
    for (auto* k : stemKnobs) k->setVisible (false);
    for (auto* k : stemMutes) k->setVisible (false);
    vis.compact = c;
    vis.setLabel (c ? juce::String() : "VIS-" + juce::String (deck + 1) + "  SIGNAL MONITOR");
    applyCardMode();
    setFocus (focus);   // page controls follow, and relayout
    setScreenMode (eq.mode);
}

void DeckStrip::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showDeckMenu(); return; }   // right-click anywhere on a deck: the deck menu
    if (collapsed && onSelect != nullptr && ! proc.learnMode.load()) onSelect();
}

// Screen bezels and the deck's name tag, drawn on the plate under the controls
void DeckStrip::paint (juce::Graphics& g)
{
    Plate::paint (g);
    if (! deckStripe.isEmpty())
    {
        // the deck's colour in place of a "DECK n" tag (hover the track name for the deck number)
        g.setColour (deckCol[deck].withAlpha (0.95f));
        g.fillRoundedRectangle (deckStripe.toFloat(), 2.f);
        g.setColour (deckCol[deck].withAlpha (0.25f));
        g.fillRoundedRectangle (deckStripe.toFloat().expanded (2.f, 1.f), 3.f);
    }
    if (skin.skin != cockpit) return;
    drawScreenBezel (g, wave.getBounds().toFloat(), 3.f);
    drawScreenBezel (g, art.getBounds().toFloat(), 3.f);
    // name tag: black stencil plate behind the title, like the map labels
    if (! title.getBounds().isEmpty())
    {
        auto t = title.getBounds().toFloat().reduced (1.f, 2.f);
        juce::Path tag;
        tag.addQuadrilateral (t.getX() + 6.f, t.getY(), t.getRight(), t.getY(), t.getRight() - 6.f, t.getBottom(), t.getX(), t.getBottom());
        g.setColour (ck::inkC); g.fillPath (tag);
        g.setColour (col.withAlpha (0.6f)); g.strokePath (tag, juce::PathStrokeType (1.f));
    }
    if (collapsed)
    {
        // stacked-card edges peeking out under the card
        auto b = body();
        g.setColour (ck::inkC.withAlpha (0.8f));
        g.drawHorizontalLine ((int) b.getBottom() + 2, b.getX() + 14.f, b.getRight() - 18.f);
        g.setColour (ck::slateHi.withAlpha (0.5f));
        g.drawHorizontalLine ((int) b.getBottom() + 3, b.getX() + 16.f, b.getRight() - 20.f);
    }
}

void DeckStrip::resized()
{
    if (collapsed)
    {
        if (getWidth() >= 1000) layoutCard (body().toNearestInt().reduced (14, 8));
        else                    layoutSmallCard (body().toNearestInt().reduced (10, 6));
    }
    else for (int z : { (int) zDeck, (int) zWave, (int) zScreen, (int) zKit }) layoutZone (z);
}

// Slim card: art, name, transport + mute/solo, waveform, the 8 pads, tempo, mini screen
void DeckStrip::showDuckShape (bool cable, juce::Component* near)
{
    auto P = [this] (const char* id) { return proc.apvts.getParameter (Params::d (deck, id)); };
    auto row = [&] (const char* name, const char* id, std::function<juce::String (float)> fmt) -> DuckPanel::Row
    {
        auto* p = P (id);
        return { name, [p] { return p != nullptr ? p->getValue() : 0.f; },
                 [p] (float v) { if (p != nullptr) p->setValueNotifyingHost (v); },
                 [p, fmt] { return p != nullptr ? fmt (p->convertFrom0to1 (p->getValue())) : juce::String(); } };
    };
    auto ms = [] (float v) { return juce::String (v, v < 10.f ? 1 : 0) + " ms"; };
    const char* depthId = cable ? "duck" : "lkDuckAmt";
    std::vector<DuckPanel::Row> rows {
        row ("DEPTH", depthId, [] (float v) { return juce::String (juce::roundToInt (v * 100.f)) + "%"; }),
        row ("ATTACK", "dkAtk", ms), row ("HOLD", "dkHold", ms), row ("RELEASE", "dkRel", ms),
        row ("KNEE", "dkKnee", [] (float v) { return v < 0.05f ? juce::String ("HARD") : juce::String (v, 1) + " dB"; }) };
    auto shape = [this, depthId]
    {
        auto v = [this] (const char* id) { return proc.apvts.getRawParameterValue (Params::d (deck, id))->load(); };
        return DuckPanel::Shape { v (depthId), v ("dkAtk"), v ("dkHold"), v ("dkRel"), v ("dkKnee") / 24.f };
    };
    auto panel = std::make_unique<DuckPanel> ((cable ? "DUCK UNDER CABLE TARGET  DECK " : "LOOP / KIT DUCK  DECK ") + juce::String (deck + 1)
                                              + "   (shape is shared)", std::move (rows), shape, col);
    auto& box = juce::CallOutBox::launchAsynchronously (guardedPopup (std::move (panel)), near->getScreenBounds(), nullptr);
    box.setDismissalMouseClicksAreAlwaysConsumed (false);
}

void DeckStrip::showDeckMenu()
{
    juce::PopupMenu m, ex;
    const bool hasTrack = proc.getDeck (deck).getSampleForGui() != nullptr;
    const bool hasKit = proc.getKit (deck).getKitForGui() != nullptr;
    m.addSectionHeader ("DECK " + juce::String (deck + 1));
    m.addItem ("Load track...", [this] { chooseFile(); });
    m.addItem ("Fresh deck (clear track, kit, patterns, settings)", hasTrack || hasKit, false, [this]
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Fresh deck " + juce::String (deck + 1) + "?",
            "Unloads the track and clears this deck's kit, patterns and settings. The session is saved first, so you can get it back "
            "from MENU > Recent sessions.", "Clear deck", "Cancel", this,
            juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) { proc.autosave (true); proc.backup ("before fresh deck " + juce::String (deck + 1)); proc.freshDeck (deck); repaint(); } }));
    });
    {
        // pickwhip duck: how hard this deck is pressed under the deck its cable goes into (3-band sidechain)
        juce::PopupMenu duck;
        const float cur = proc.apvts.getRawParameterValue (Params::d (deck, "duck"))->load();
        const std::pair<const char*, float> amts[] { { "Off", 0.f }, { "Light", 0.3f }, { "Medium", 0.6f }, { "Hard", 0.85f }, { "Full", 1.f } };
        for (auto& [nm, v] : amts)
            duck.addItem (nm, true, std::abs (cur - v) < 0.05f, [this, v = v]
            { if (auto* prm = proc.apvts.getParameter (Params::d (deck, "duck"))) prm->setValueNotifyingHost (prm->convertTo0to1 (v)); });
        duck.addSeparator();
        duck.addItem ("Shape: attack, hold, release, knee...", [this] { showDuckShape (true, this); });
        m.addSubMenu ("Duck under cable target", duck);
    }
    m.addSeparator();
    for (int k = 0; k < (int) MeltdeckProcessor::ExportKind::numKinds; ++k)
    {
        const bool trackKind = k >= (int) MeltdeckProcessor::ExportKind::trackWav;
        ex.addItem (juce::CharPointer_UTF8 (MeltdeckProcessor::exportNames[k]), trackKind ? hasTrack : hasKit, false, [this, k]
        {
            auto files = proc.exportDeck (deck, (MeltdeckProcessor::ExportKind) k);
            if (files.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Nothing to export",
                    "This needs a kit with notes in the pattern, or a track (stems: separated stems).");
            else juce::File (files[0]).revealToUser();
        });
    }
    m.addSubMenu ("Export to folder", ex, hasTrack || hasKit);
    m.addItem ("Open export folder", [this] { auto f = proc.getRecordingsFolder().getChildFile ("Breakdown"); f.createDirectory(); f.revealToUser(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (deckMenuBtn.isVisible() ? (juce::Component*) &deckMenuBtn : (juce::Component*) this));
}

void DeckStrip::layoutCard (juce::Rectangle<int> r)
{
    const int h = r.getHeight();
    // PLAY / STOP first, in the same column as the open deck's PLAY / STOP, so every transport sits on one line down the window
    {
        auto tc = r.removeFromLeft (122).withTrimmedLeft (2);
        // deck VOLUME in the left corner, like the open deck (every deck's volume sits on the left side)
        mixKnobs[0]->setBounds (tc.removeFromLeft (48).withSizeKeepingCentre (48, juce::jmin (h, 52)));
        const int ph = juce::jmax (20, h * 11 / 20);
        playBtn.setBounds (tc.removeFromTop (ph).withSizeKeepingCentre (tc.getWidth() - 4, ph - 2));
        stopBtn.setBounds (tc.withSizeKeepingCentre (tc.getWidth() - 4, juce::jmax (16, tc.getHeight() - 2)));
    }
    r.removeFromLeft (10);
    title.setBounds ({});
    deckStripe = {};
    auto infoCol = r.removeFromLeft (150);
    auto row1 = infoCol.removeFromTop (h / 2 + 2);
    muteBtn->setBounds (row1.removeFromLeft (30).reduced (1));
    soloBtn->setBounds (row1.removeFromLeft (30).reduced (1));
    row1.removeFromLeft (6);
    expandBtn.setBounds (row1.removeFromLeft (60).reduced (1));
    trackTitle.setBounds (infoCol);
    r.removeFromLeft (8);
    // art and tempo sit right beside the waveform
    auto artBox = r.removeFromLeft (h).reduced (2);
    art.setBounds (artBox);
    scope.setBounds (artBox.reduced (3, 0).removeFromBottom (14).translated (0, -3));
    r.removeFromLeft (6);
    bpm.setBounds (r.removeFromLeft (100).reduced (0, 1));
    r.removeFromLeft (10);
    vis.setBounds ({});   // the card's mini screen is the LOOP CLOCK now
    spec.setBounds (r.removeFromRight (150).expanded (0, 4));
    eq.setVisible (false);
    r.removeFromRight (6);
    outJack.setBounds (r.removeFromRight (46).withSizeKeepingCentre (46, 24));
    r.removeFromRight (6);
    // the cues (or SEQ tabs) in a row above the waveform, the CUES / SEQ key at its left
    auto padRow = r.removeFromTop (juce::jlimit (18, 30, h * 2 / 5));
    cardModeBtn.setBounds (padRow.removeFromLeft (44).reduced (0, 1));
    padRow.removeFromLeft (4);
    {
        auto sr = padRow;
        const int tw = sr.getWidth() / bd::numPats;
        for (auto& b : seqTabs) b.setBounds (sr.removeFromLeft (tw).reduced (3, 1));
    }
    {
        const int pw = padRow.getWidth() / Params::numCues;
        for (auto* p : pads) p->setBounds (padRow.removeFromLeft (pw).reduced (1, 1));
    }
    r.removeFromTop (2);
    wave.setBounds (r.reduced (2, 1));
}

// a card in a third of the window's width: volume | play / stop | the track, its wave, and the cues or sequence tabs
void DeckStrip::layoutSmallCard (juce::Rectangle<int> r)
{
    title.setBounds ({}); deckStripe = {}; vis.setBounds ({}); spec.setBounds ({});
    eq.setVisible (false);
    const int h = r.getHeight();
    mixKnobs[0]->setBounds (r.removeFromLeft (48).withSizeKeepingCentre (48, juce::jmin (h, 52)));
    r.removeFromLeft (2);
    auto tc = r.removeFromLeft (62);
    playBtn.setBounds (tc.removeFromTop (h * 11 / 20).reduced (1));
    stopBtn.setBounds (tc.reduced (1));
    r.removeFromLeft (6);
    const int lh = juce::jlimit (20, 26, h * 3 / 10);
    auto top = r.removeFromTop (lh);
    muteBtn->setBounds (top.removeFromLeft (26).reduced (1));
    soloBtn->setBounds (top.removeFromLeft (26).reduced (1));
    top.removeFromLeft (4);
    expandBtn.setBounds (top.removeFromRight (58).reduced (1));
    outJack.setBounds (top.removeFromRight (46).withSizeKeepingCentre (46, 22));
    trackTitle.setBounds (top.withTrimmedRight (4));
    auto bot = r.removeFromTop (lh + 2).withTrimmedBottom (2);   // the cues (or SEQ tabs): above the waveform
    cardModeBtn.setBounds (bot.removeFromLeft (44).reduced (1, 0));
    bot.removeFromLeft (4);
    for (int q = 0; q < bd::numPats; ++q) { auto b2 = bot; seqTabs[q].setBounds (b2.withX (bot.getX() + q * bot.getWidth() / bd::numPats).withWidth (bot.getWidth() / bd::numPats).reduced (2, 0)); }
    for (int q = 0; q < pads.size(); ++q) pads[q]->setBounds (bot.withX (bot.getX() + q * bot.getWidth() / pads.size()).withWidth (bot.getWidth() / pads.size()));
    r = r.reduced (0, 3);
    auto artBox = r.removeFromLeft (juce::jmin (r.getHeight(), 46));
    art.setBounds (artBox); scope.setBounds ({});
    r.removeFromLeft (5);
    bpm.setBounds (r.removeFromRight (78));
    r.removeFromRight (5);
    wave.setBounds (r.reduced (1));
}

int DeckStrip::zoneOf (juce::Component* c) const
{
    auto in = [c] (const auto& arr) { for (auto* x : arr) if (static_cast<const juce::Component*> (x) == c) return true; return false; };
    for (const juce::Component* x : std::initializer_list<const juce::Component*> { &art, &scope, &bpm, &zoomKnob, &zoomLabel, &playBtn, &stopBtn, muteBtn.get(), soloBtn.get(), mixKnobs[0], trimKnob.get() })
        if (x == c) return zDeck;
    for (const juce::Component* x : std::initializer_list<const juce::Component*> { &wave, &spec, &info, stretchBox.get(), &takeDrag, armBtn.get(), &gridBtn, &stemsBtn, &loadBtn, &deckMenuBtn,
                                                                                     &trackTitle, &trackArtist, &title, &expandBtn, &cardModeBtn })
        if (x == c) return zWave;
    if (in (sideToggles) || in (stemSlides) || in (pads)) return zWave;   // the hot cues sit above the waveform
    if (c == &outJack) return zScreen;   // the pickwhip socket: on the SCREEN (EQ) container, on every tab
    for (const juce::Component* x : std::initializer_list<const juce::Component*> { &vis, &eq, &scrTabs[0], &scrTabs[1], &scrTabs[2], &fxGroupTabs[0], &fxGroupTabs[1], &smpWav, &duckShapeBtn, &stemStatus, macros.get(), mixKnobs[3] })
        if (x == c) return zScreen;
    if (in (eqCtrls) || in (msCtrls) || in (eqBandBtns) || in (smpCtrls)) return zScreen;
    return zKit;
}

// open: each control goes into its container. Closed: all of them come back onto the card
void DeckStrip::moveToHosts()
{
    if (zoneHost == nullptr) return;
    std::vector<juce::Component*> all (getChildren().begin(), getChildren().end());
    if (collapsed)
    {
        for (int z : { (int) zDeck, (int) zWave, (int) zScreen, (int) zKit }) if (auto* h = zoneHost (z)) for (auto* c : h->getChildren()) if (c->getProperties().getWithDefault ("deckPart", -1).equals (deck)) all.push_back (c);
        for (auto* c : all) if (c->getParentComponent() != this) addChildComponent (c);
        return;
    }
    for (auto* c : all) { c->getProperties().set ("deckPart", deck); if (auto* h = zoneHost (zoneOf (c))) h->addChildComponent (c); }
}

bool DeckStrip::hovered()
{
    if (collapsed || zoneHost == nullptr) return isMouseOver (true);
    for (int z : { (int) zDeck, (int) zWave, (int) zScreen, (int) zKit }) if (auto* h = zoneHost (z)) if (h->isMouseOver (true)) return true;
    return false;
}

void DeckStrip::paintZone (juce::Graphics& g, int z)
{
    if (z == zWave && ! deckStripe.isEmpty())
    {
        // the deck's colour in place of a "DECK n" tag (hover the track name for the deck number)
        g.setColour (deckCol[deck].withAlpha (0.95f));
        g.fillRoundedRectangle (deckStripe.toFloat(), 2.f);
        g.setColour (deckCol[deck].withAlpha (0.25f));
        g.fillRoundedRectangle (deckStripe.toFloat().expanded (2.f, 1.f), 3.f);
    }
    if (skin.skin != cockpit) return;
    if (z == zWave) drawScreenBezel (g, wave.getBounds().toFloat(), 5.f);
    if (z == zDeck) drawScreenBezel (g, art.getBounds().toFloat(), 4.f);
}

void DeckStrip::layoutZone (int z)
{
    auto* host = zoneHost != nullptr ? dynamic_cast<Plate*> (zoneHost (z)) : nullptr;
    if (collapsed || host == nullptr || host->getWidth() < 20) return;
    const bool kitView = focus == pgKit;
    auto r = host->body().toNearestInt().reduced (z == zKit ? 8 : 12, 8);
    if (z == zDeck)
    {
        const auto ms = [this] (juce::Rectangle<int> a) { muteBtn->setBounds (a.removeFromLeft (a.getWidth() / 2).reduced (1, 0)); soloBtn->setBounds (a.reduced (1, 0)); };
        const auto zoomAt = [this] (juce::Rectangle<int> a) { zoomLabel.setBounds (a.removeFromBottom (12)); zoomKnob.setBounds (a); };
        if (r.getWidth() >= 180 && r.getHeight() < 560)
        {
            // two columns: art, play, stop, M / S  |  tempo, volume, gain + zoom
            auto a = r.removeFromLeft (r.getWidth() / 2 - 4);
            r.removeFromLeft (8);
            const int artH = juce::jlimit (60, 190, juce::jmin (a.getWidth(), a.getHeight() - 112));
            auto artBox = a.removeFromTop (artH).withSizeKeepingCentre (artH, artH);
            art.setBounds (artBox);
            scope.setBounds (artBox.reduced (6, 0).removeFromBottom (22).translated (0, -6));
            a.removeFromTop (8);
            const int left = juce::jmin (a.getHeight(), 150);
            playBtn.setBounds (a.removeFromTop (left * 45 / 104).reduced (1));
            a.removeFromTop (3);
            stopBtn.setBounds (a.removeFromTop (left * 28 / 104).reduced (1));
            a.removeFromTop (4);
            ms (a.removeFromTop (juce::jmin (24, a.getHeight())));
            bpm.setBounds (r.removeFromTop (juce::jlimit (70, 110, r.getHeight() * 38 / 100)));
            r.removeFromTop (4);
            auto low = r.removeFromBottom (juce::jlimit (50, 70, r.getHeight() * 45 / 100));
            mixKnobs[0]->setBounds (r.withSizeKeepingCentre (juce::jmin (90, r.getWidth()), juce::jmin (90, r.getHeight())));
            trimKnob->setBounds (low.removeFromLeft (low.getWidth() / 2));
            zoomAt (low.withTrimmedBottom (2));
            return;
        }
        // one column, top to bottom
        auto artBox = r.removeFromTop (juce::jmin (112, r.getWidth())).withSizeKeepingCentre (juce::jmin (108, r.getWidth()), juce::jmin (108, r.getWidth()));
        art.setBounds (artBox);
        scope.setBounds (artBox.reduced (6, 0).removeFromBottom (24).translated (0, -6));
        r.removeFromTop (8);
        const int cw = juce::jmin (r.getWidth(), 130);
        bpm.setBounds (r.removeFromTop (96).withSizeKeepingCentre (cw, 96));
        r.removeFromTop (6);
        zoomAt (r.removeFromTop (56).withSizeKeepingCentre (56, 56));
        r.removeFromTop (6);
        playBtn.setBounds (r.removeFromTop (40).withSizeKeepingCentre (cw - 4, 40));
        r.removeFromTop (4);
        stopBtn.setBounds (r.removeFromTop (26).withSizeKeepingCentre (cw - 4, 26));
        r.removeFromTop (4);
        ms (r.removeFromTop (24).withSizeKeepingCentre (cw - 4, 24));
        r.removeFromTop (6);
        mixKnobs[0]->setBounds (r.removeFromTop (84).withSizeKeepingCentre (84, 84));
        trimKnob->setBounds (r.removeFromTop (juce::jlimit (0, 62, r.getHeight())).withSizeKeepingCentre (62, juce::jlimit (0, 62, r.getHeight())));
        return;
    }
    if (z == zWave)
    {
        // the track's name on its own line when the container is narrow
        auto row1 = r.removeFromTop (24);
        auto names = row1;
        const bool two = r.getWidth() < 960;
        if (two) { r.removeFromTop (4); row1 = r.removeFromTop (24); }
        title.setBounds ({});   // no "DECK n" tag: the deck colour (stripe by the title, waveform, pads) says which deck it is
        auto& nameRow = two ? names : row1;
        deckStripe = nameRow.removeFromLeft (6).reduced (0, 3);
        nameRow.removeFromLeft (8);
        deckMenuBtn.setBounds (nameRow.removeFromRight (26).reduced (1));
        info.setBounds (nameRow.removeFromRight (74));
        auto side = row1.removeFromRight (3 * 54 + 64);
        stretchBox->setBounds (side.removeFromLeft (64).reduced (1, 0));
        for (auto* t : sideToggles) t->setBounds (side.removeFromLeft (54).reduced (1, 0));
        row1.removeFromRight (8);
        takeDrag.setBounds (row1.removeFromRight (60).reduced (1));
        armBtn->setBounds (row1.removeFromRight (50).reduced (1));
        gridBtn.setBounds (row1.removeFromRight (54).reduced (1));
        stemsBtn.setBounds (row1.removeFromRight (juce::jmin (92, two ? row1.getWidth() : 92)).reduced (1));
        loadBtn.setBounds ({});   // load is in the deck menu (and drag and drop)
        auto& nm = two ? names : row1;
        trackTitle.setBounds (nm.removeFromLeft (nm.getWidth() * 2 / 3));
        trackArtist.setBounds (nm);
        r.removeFromTop (9);
        {
            // the 8 HOT CUES: a row above the waveform (on the KIT and LOOP tabs alike)
            auto padRow = r.removeFromTop (30);
            const int pw = padRow.getWidth() / Params::numCues;
            for (auto* p : pads) p->setBounds (padRow.removeFromLeft (pw).reduced (2, 0));
            r.removeFromTop (6);
        }
        if (kitView)
        {
            // stems with the KIT in view: slide bars (click = mute, drag = volume)
            auto sRow = r.removeFromBottom (26);
            r.removeFromBottom (9);
            const int sw = sRow.getWidth() / Params::numStems;
            for (auto* ss : stemSlides) ss->setBounds (sRow.removeFromLeft (sw).reduced (2, 0));
        }
        spec.setBounds (r.removeFromRight (juce::jmin (260, r.getWidth() / 4)).reduced (2, 0));
        r.removeFromRight (4);
        wave.setBounds (r.reduced (4, 0));
        return;
    }
    if (z == zScreen)
    {
        // tabs (EQ / SAMPLER / VIS + MACROS), the screen, and its controls: beside it when wide, under it when tall
        auto st = r.removeFromTop (24);
        // OUT: the pickwhip socket. Here on the screen's tab row it is in view on EQ, SAMPLER and VIS alike
        outJack.setBounds (st.removeFromRight (52).reduced (0, 1));
        st.removeFromRight (6);
        const int tw = st.getWidth() / 3;
        for (int k = 0; k < 3; ++k) scrTabs[k].setBounds (st.removeFromLeft (tw).reduced (2, 0));
        r.removeFromTop (8);
        if (r.getWidth() >= 500 && r.getHeight() < 420)
        {
            auto right = r.removeFromRight (juce::jlimit (290, 400, r.getWidth() * 57 / 100));
            r.removeFromRight (12);
            stemStatus.setBounds (right.removeFromBottom (14));
            vis.setBounds (r.reduced (3, 2));
            scrCtrlArea = right;
        }
        else
        {
            stemStatus.setBounds (r.removeFromBottom (14));
            vis.setBounds (r.removeFromTop (juce::jmax (90, juce::jmin (r.getHeight() - 178, r.getWidth() * 3 / 4))).reduced (3, 2));
            r.removeFromTop (10);
            scrCtrlArea = r;
        }
        eq.setBounds (vis.getBounds());
        layoutScreenControls();
        return;
    }
    // KIT (top), LOOP, MORE: tall tabs down the left
    auto vt = r.removeFromLeft (26);
    r.removeFromLeft (6);
    const int kh = (int) (vt.getHeight() * 0.42f), lh = (int) (vt.getHeight() * 0.38f);
    vTabs[0]->setBounds (vt.removeFromTop (kh).reduced (0, 2));
    vTabs[1]->setBounds (vt.removeFromTop (lh).reduced (0, 2));
    vTabs[2]->setBounds (vt.reduced (0, 2));
    if (! kitView)
    {
        seqStrip->setBounds (r.removeFromTop (52));
        r.removeFromTop (10);
        // a knob over a mute key per stem; LOOP tab: DRAG LOOP on the right, its length and effect under it
        auto sRow = r.removeFromTop (74);
        auto dr = sRow.removeFromRight (220).withTrimmedLeft (12).reduced (0, 6);
        auto dTop = dr.removeFromTop (28);
        loopTakesBtn.setBounds (dTop.removeFromRight (94).reduced (1));
        loopDrag.setBounds (dTop.reduced (1));
        dr.removeFromTop (4);
        loopBarsBox.setBounds (dr.removeFromLeft (dr.getWidth() * 2 / 5).reduced (1));
        loopFxBox.setBounds (dr.reduced (1));
        const int sw = juce::jmin (150, sRow.getWidth() / Params::numStems);
        for (int st = 0; st < Params::numStems; ++st)
        {
            auto cell = sRow.removeFromLeft (sw);
            stemMutes[st]->setBounds (cell.removeFromBottom (20).reduced (6, 1));
            stemKnobs[st]->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth(), 60), cell.getHeight()));
        }
        r.removeFromTop (8);
    }
    layoutPage (r);
}

// the page of the KIT container: the kit grid, the LOOP controls or MORE
void DeckStrip::layoutPage (juce::Rectangle<int> r)
{
    const bool kitView = focus == pgKit;
    pageArea = r;
    if (kitView)
        kitPage->setBounds (r);
    else if (focus == pgSeq)
    {
        auto head = r.removeFromLeft (70);
        if (auto* onSw = pageCtrls[pgSeq][0]) onSw->setBounds (head.removeFromTop (26).reduced (2, 0));
        head.removeFromTop (4);
        if (auto* rate = pageCtrls[pgSeq][1]) rate->setBounds (head.removeFromTop (40).reduced (2, 0));
        head.removeFromTop (6);
        seqClear.setBounds (head.removeFromTop (24).reduced (4, 0));
        seqGrid->setBounds (r);
    }
    else if (focus == pgLoop)
    {
        helpLabel.setBounds (r.removeFromBottom (16));
        auto row = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 96));
        juce::Array<ParamControl*> cs;
        for (auto* c : pageCtrls[pgLoop]) cs.add (c);
        for (int k = 1; k < mixKnobs.size(); ++k) if (k != 3) cs.add (mixKnobs[k]);
        // the slice group takes the right part: Range / Space knobs, then two lines of keys and menus
        auto sg = row.removeFromRight (juce::jmin (row.getWidth() / 2, 430));
        row.removeFromRight (12);
        const int cw = juce::jmin (84, row.getWidth() / juce::jmax (1, cs.size()));
        for (auto* c : cs)
        {
            auto cell = row.removeFromLeft (cw);
            c->setBounds (c->isToggle() ? cell.withSizeKeepingCentre (cw - 6, 44) : cell);
        }
        sliceArea = sg;
        auto knobs = sg.removeFromLeft (112);
        sliceCtrls[5]->setBounds (knobs.removeFromLeft (56));
        sliceCtrls[6]->setBounds (knobs);
        sg.removeFromLeft (6);
        auto l1 = sg.removeFromTop (sg.getHeight() / 2), l2 = sg;
        auto fit = [] (ParamControl* pc, juce::Rectangle<int> cell)
        { pc->setBounds (pc->isToggle() ? cell.withSizeKeepingCentre (cell.getWidth() - 4, juce::jmin (26, cell.getHeight() - 4)) : cell.reduced (2, 0)); };
        const int u = l1.getWidth() / 10;
        fit (sliceCtrls[0], l1.removeFromLeft (u * 3));
        fit (sliceCtrls[1], l1.removeFromLeft (u * 3));
        fit (sliceCtrls[2], l1.removeFromLeft (u * 2));
        fit (sliceCtrls[3], l1);
        fit (sliceCtrls[4], l2.removeFromLeft (u * 2));
        sliceHereBtn.setBounds (l2.removeFromLeft (u * 4).withSizeKeepingCentre (u * 4 - 4, juce::jmin (26, l2.getHeight() - 4)));
        sliceResetBtn.setBounds (l2.removeFromLeft (u * 3).withSizeKeepingCentre (u * 3 - 4, juce::jmin (26, l2.getHeight() - 4)));
    }
    else
    {
        helpLabel.setBounds (r.removeFromBottom (16));
        auto& pc = pageCtrls[focus];
        const int n = pc.size();
        const int cw = juce::jmin (92, r.getWidth() / juce::jmax (1, n));
        auto row = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 96));
        for (int k = 0; k < n; ++k)
        {
            auto cell = row.withX (row.getX() + k * cw).withWidth (cw);
            pc[k]->setBounds (pc[k]->isToggle() || dynamic_cast<juce::AudioParameterChoice*> (pc[k]->param) != nullptr
                                  ? cell.withSizeKeepingCentre (cw - 6, 44) : cell);
        }
    }
}

void DeckStrip::recToOwnDeck()
{
    if (auto* prm = proc.apvts.getParameter ("recTarget"))
        if (juce::roundToInt (prm->convertFrom0to1 (prm->getValue())) != deck) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) deck));
}

void DeckStrip::setScreenMode (int m)
{
    m = juce::jlimit (0, 2, m);
    eq.mode = m;
    proc.apvts.state.setProperty ("scr" + juce::String (deck), m, nullptr);
    const bool open = ! collapsed;
    for (int k = 0; k < 3; ++k) { scrTabs[k].setToggleState (k == m, juce::dontSendNotification); scrTabs[k].setVisible (open); }
    for (int k = 0; k < 2; ++k) { fxGroupTabs[k].setToggleState (k == fxGroup, juce::dontSendNotification); fxGroupTabs[k].setVisible (false); }
    if (macros != nullptr) macros->setVisible (open && m == 2);
    for (auto* c : eqCtrls) c->setVisible (open && m == 0);
    for (auto* c : msCtrls) c->setVisible (open && m == 0);
    duckShapeBtn.setVisible (open && m == 0);
    mixKnobs[3]->setVisible (open && m == 0);   // FILTER sits with the EQ knobs
    for (auto* c : eqBandBtns) c->setVisible (open && m == 0);
    for (auto* c : smpCtrls) c->setVisible (open && m == 1);
    smpWav.setVisible (open && m == 1);
    for (int p = pgRepeat; p <= pgTime; ++p)
        for (auto* c : pageCtrls[p]) c->setVisible (false);   // (on the macros now)
    eq.setVisible (open && m != 2);
    vis.setVisible (true);
    layoutScreenControls();
    repaint();
}

//==============================================================================
// MACROS (on the open deck, under the VIS screen)
namespace
{
// the parameters a macro can link to: the deck's effects and mixer, every device knob in its FX RACK chains (TRACK,
// KIT A-D) and in MAIN. ids gets each item's parameter (item id = base + index + 1)
void macroLinkMenu (MeltdeckProcessor& proc, int deck, int m, juce::PopupMenu& root, std::vector<juce::String>& ids, int base)
{
    const auto def = proc.macroDef (deck, m);
    auto linked = [&def] (const juce::String& pid) { for (auto& l : def.links) if (l.pid == pid) return true; return false; };
    auto add = [&] (juce::PopupMenu& pm, const juce::String& pid, const juce::String& label)
    {
        if (proc.apvts.getParameter (pid) == nullptr) return;
        ids.push_back (pid);
        pm.addItem (base + (int) ids.size(), label, true, linked (pid));
    };
    {
        juce::PopupMenu fxm;
        struct G { const char* name; std::vector<const char*> ids; };
        const G groups[] { { "LOOP", { "loop", "loopLen", "loopAud" } }, { "REPEAT", { "repeat", "repLen", "repKit" } },
                           { "STUTTER", { "stutter", "stutRate", "stutRoll", "stutDecay", "stutKit" } },
                           { "CHOP", { "chop", "chopRate", "chopLen", "chopPos", "chopKit" } },
                           { "GLITCH", { "glitch", "glitchGrid", "glitchLen", "glitchPos", "glitchAmt", "glitchSize", "mash", "glitchMode", "glitchKit" } },
                           { "TIME", { "tdist", "tdDepth", "tdMode" } } };
        for (auto& g : groups)
        {
            juce::PopupMenu gm;
            for (auto* id : g.ids) add (gm, Params::d (deck, id), proc.linkLabel (Params::d (deck, id)));
            fxm.addSubMenu (g.name, gm);
        }
        root.addSubMenu ("DECK EFFECTS", fxm);
    }
    {
        juce::PopupMenu mx;
        for (auto* id : { "gain", "pan", "pitch", "filter", "rate", "trim", "loopVol", "kitVol", "eqOut", "kit", "lkDuckAmt" })
            add (mx, Params::d (deck, id), proc.linkLabel (Params::d (deck, id)));
        root.addSubMenu ("DECK MIXER", mx);
    }
    root.addSeparator();
    std::vector<int> buses { deck + 1 };
    for (int k = 0; k < rk::kitBusesPerDeck; ++k) buses.push_back (rk::kitBus (deck, k));
    buses.push_back (0);
    for (int b : buses)
    {
        juce::PopupMenu bm;
        bool any = false;
        for (int q = 0; q < rk::numSlots; ++q)
        {
            const int t = proc.rack.typeAt (b, q);
            if (t < 0) continue;
            any = true;
            juce::PopupMenu sm;
            add (sm, rk::id (b, q, "on"), "ON");
            for (int k = 0; k < rk::numKnobs; ++k)
                if (juce::String (rk::types[t].knob[k]).isNotEmpty()) add (sm, rk::id (b, q, ("k" + juce::String (k + 1)).toRawUTF8()), rk::types[t].knob[k]);
            add (sm, rk::id (b, q, "mix"), t == rk::delay || t == rk::reverb ? "SEND" : "MIX");
            bm.addSubMenu (juce::String (q + 1) + "  " + rk::types[t].name, sm);
        }
        if (! any) bm.addItem (base + 999, "(empty: add devices in the FX RACK)", false, false);
        root.addSubMenu ((b == deck + 1 ? juce::String ("TRACK") : rk::busName (b)) + " RACK", bm);
    }
}

float macroRackAct (MeltdeckProcessor& proc, const juce::String& pid)
{
    if (! pid.startsWith ("rk")) return -1.f;
    const int b = pid.substring (2).getIntValue(), q = pid.fromFirstOccurrenceOf ("_", false, false).getIntValue();
    if (b < 0 || b >= rk::numBuses || q < 0 || q >= rk::numSlots) return 0.f;
    return proc.rack.uiLevel[b][q].load();
}
}

MacroPanel::Cell::Cell (MacroPanel& o, int mm) : owner (o), m (mm)
{
    knob.setScrollWheelEnabled (false);   // the wheel scrolls the macros
    knob.setColour (juce::Slider::rotarySliderFillColourId, owner.col);
    sa = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (owner.proc.apvts, Params::macroID (owner.deck, m), knob);
    knob.getProperties().set ("pid", Params::macroID (owner.deck, m));
    knob.defaultValue = 0.0;
    knob.textFromValueFunction = [this] (double v)
    {
        const auto d = owner.proc.macroDef (owner.deck, m);
        if (d.links.empty()) return juce::String (juce::roundToInt (v * 100.0)) + "%";
        if (auto* tp = owner.proc.apvts.getParameter (d.links[0].pid))
            return tp->getText (juce::jlimit (0.f, 1.f, d.links[0].lo + (d.links[0].hi - d.links[0].lo) * (float) v), 24);
        return juce::String (juce::roundToInt (v * 100.0)) + "%";
    };
    addAndMakeVisible (knob);
    toggle.setColour (juce::TextButton::buttonOnColourId, owner.col);
    toggle.onClick = [this]
    {
        if (auto* p = owner.proc.apvts.getParameter (Params::macroID (owner.deck, m)))
        { p->beginChangeGesture(); p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.f : 1.f); p->endChangeGesture(); }
        sync();
    };
    addChildComponent (toggle);
    linkBtn.setTooltip ("EDIT this macro: its name, the effect it plays (a deck effect, a mixer control or a device in the FX RACK), "
                        "what the knob turns, its range, and LOOP / KIT / BOTH. Right-click the macro for more links");
    linkBtn.setColour (juce::TextButton::buttonOnColourId, owner.col);
    linkBtn.onClick = [this] { owner.showEdit (m, &linkBtn); };
    addAndMakeVisible (linkBtn);
    keyBtn.setColour (juce::TextButton::buttonOnColourId, owner.col);
    keyBtn.onClick = [this] { owner.proc.macroPress (owner.deck, m); sync(); };
    addAndMakeVisible (keyBtn);
    for (juce::Component* c : { (juce::Component*) this, (juce::Component*) &knob, (juce::Component*) &toggle, (juce::Component*) &linkBtn, (juce::Component*) &keyBtn })
        rclick::setMenu (*c, [this] { owner.showMacroMenu (m, this); });
    sync();
}

void MacroPanel::Cell::sync()
{
    const auto d = owner.proc.macroDef (owner.deck, m);
    const float v = owner.proc.apvts.getRawParameterValue (Params::macroID (owner.deck, m))->load();
    float a = 0.f;
    for (auto& l : d.links)
    {
        const float ra = macroRackAct (owner.proc, l.pid);
        a = juce::jmax (a, ra >= 0.f ? ra : (d.toggle ? (v > 0.5f ? 0.6f : 0.f) : 0.25f * v));
    }
    const bool changed = d.name != name || d.toggle != isToggle || (int) d.links.size() != numLinks || std::abs (a - act) > 0.03f;
    name = d.name; isToggle = d.toggle; numLinks = (int) d.links.size(); act = a;
    {
        // MACRO: the pop-up says what it moves
        juce::StringArray to;
        for (size_t i = 0; i < d.links.size() && i < 3; ++i) to.add (owner.proc.linkLabel (d.links[i].pid).toUpperCase());
        knob.popupName = name + (to.isEmpty() ? juce::String (" (NO LINK)") : " > " + to.joinIntoString (", ") + (d.links.size() > 3 ? " +" + juce::String ((int) d.links.size() - 3) : juce::String()));
    }
    knob.setVisible (! isToggle);
    toggle.setVisible (isToggle);
    {
        // the ON / OFF key under the knob: the effect's own on / off, or a bypass of what the knob moves
        const bool has = ! isToggle && owner.proc.macroHasKey (owner.deck, m), on = has && owner.proc.macroIsOn (owner.deck, m);
        keyBtn.setVisible (! isToggle);
        keyBtn.setEnabled (has);
        keyBtn.setToggleState (on, juce::dontSendNotification);
        keyBtn.setButtonText (on ? "ON" : "OFF");
        keyBtn.setTooltip (! has ? juce::String ("Nothing to switch yet: press EDIT and pick an effect")
                         : ! d.sw.empty() ? name + " on / off" : name + ": ON = the knob works, OFF = what it moves goes back to its default");
    }
    toggle.setToggleState (v > 0.5f, juce::dontSendNotification);
    toggle.setButtonText (v > 0.5f ? "ON" : "OFF");
    knob.setTooltip (name + (numLinks == 0 ? juce::String (": nothing linked yet (press +)") : ": " + juce::String (numLinks) + (numLinks == 1 ? " link" : " links")));
    toggle.setTooltip (knob.getTooltip());
    if (changed) { resized(); repaint(); }
}

void MacroPanel::Cell::resized()
{
    // top: number, name, EDIT  /  the knob  /  ON / OFF under it
    auto r = getLocalBounds().reduced (3);
    auto top = r.removeFromTop (14);
    linkBtn.setBounds (top.removeFromRight (30));
    r.removeFromTop (12);   // the name (paint)
    auto key = r.removeFromBottom (juce::jlimit (12, 16, r.getHeight() / 4));
    keyBtn.setBounds (key.withSizeKeepingCentre (juce::jmin (key.getWidth() - 6, 56), key.getHeight()));
    r.removeFromBottom (1);
    const int ks = juce::jmax (8, juce::jmin (r.getWidth(), r.getHeight()));
    knob.setBounds (r.withSizeKeepingCentre (ks, ks));
    toggle.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 8, 64), juce::jmin (24, r.getHeight())));
}

void MacroPanel::Cell::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    const auto c = owner.col.interpolatedWith (crt::phos, 0.35f);
    g.setColour (c.withAlpha (0.05f + 0.22f * act)); g.fillRoundedRectangle (r, 7.f);
    g.setColour (c.withAlpha (numLinks > 0 ? 0.35f + 0.5f * act : 0.15f)); g.drawRoundedRectangle (r, 7.f, 1.f);
    g.setColour (crt::phosDim.brighter (0.5f));
    g.setFont (ck::mono (8.f));
    fitText (g, juce::String (m + 1), juce::Rectangle<float> (5.f, 3.f, 16.f, 14.f), juce::Justification::centredLeft);
    g.setFont (ck::mono (9.f));
    g.setColour (numLinks > 0 ? c : crt::phosDim.brighter (0.3f));
    fitText (g, name, juce::Rectangle<float> (4.f, 17.f, (float) getWidth() - 8.f, 12.f), juce::Justification::centred);
    if (numLinks == 0 && ! isToggle) { g.setFont (ck::mono (8.f)); fitText (g, "EDIT: PICK AN EFFECT", getLocalBounds().toFloat().reduced (4.f).withTrimmedTop (28.f).withTrimmedBottom (18.f), juce::Justification::centred); }
}

MacroPanel::MacroPanel (MeltdeckProcessor& p, int d, juce::Colour c) : proc (p), deck (d), col (c)
{
    setLookAndFeel (&crtLook);
    addAndMakeVisible (grid);
    grid.setInterceptsMouseClicks (false, true);
    for (int m = 0; m < Params::numMacros; ++m) grid.addAndMakeVisible (cells.add (new Cell (*this, m)));
    axisBtn.setTooltip ("How the macros scroll: SIDE (macros 9-16 sit to the right of 1-8) or UP / DOWN (9-16 sit under 1-8). "
                        "The wheel, a swipe or the bar moves them that way only");
    axisBtn.onClick = [this] { setAxis (1 - axis); };
    rackBtn.setTooltip ("Open this deck's FX RACK chains (TRACK, KIT A - D)");
    rackBtn.setColour (juce::TextButton::buttonOnColourId, col);
    rackBtn.onClick = [this] { if (onOpenRack) onOpenRack(); };
    for (auto* b : { &axisBtn, &rackBtn }) addAndMakeVisible (b);
    setAxis ((int) proc.apvts.state.getProperty ("macroAxis" + juce::String (deck), 0));
}

MacroPanel::~MacroPanel() { setLookAndFeel (nullptr); }

void MacroPanel::setAxis (int a)
{
    axis = juce::jlimit (0, 1, a);
    proc.apvts.state.setProperty ("macroAxis" + juce::String (deck), axis, nullptr);
    axisBtn.setButtonText (axis == 0 ? juce::String (juce::CharPointer_UTF8 ("SCROLL \xe2\x87\x86")) : juce::String (juce::CharPointer_UTF8 ("SCROLL \xe2\x87\x85")));
    target = juce::jlimit (0, maxStep(), target);
    pos = (float) target;
    resized();
    repaint();
}

juce::Rectangle<int> MacroPanel::cellRect (int m) const
{
    const float cw = grid.getWidth() / 4.f, ch = grid.getHeight() / 2.f;
    int c, r;
    if (axis == 0) { const int k = m % 8; c = (m / 8) * 4 + k % 4; r = k / 4; }   // 1-8 on the left, 9-16 to the right
    else { c = m % 4; r = m / 4; }                                                 // 1-8 on top, 9-16 under them
    const float x = (c - (axis == 0 ? pos : 0.f)) * cw, y = (r - (axis == 1 ? pos : 0.f)) * ch;
    return juce::Rectangle<float> (x, y, cw, ch).reduced (3.f).toNearestInt();
}

bool MacroPanel::isMacroShown (int m) const { return grid.getLocalBounds().contains (cellRect (m)); }

juce::Rectangle<float> MacroPanel::barRect() const
{
    const auto gb = grid.getBounds().toFloat();
    return axis == 0 ? juce::Rectangle<float> (gb.getX(), gb.getBottom() + 3.f, gb.getWidth(), 5.f)
                     : juce::Rectangle<float> (gb.getRight() + 3.f, gb.getY(), 5.f, gb.getHeight());
}

void MacroPanel::resized()
{
    auto r = getLocalBounds();
    head = r.removeFromTop (22);
    auto h = head;
    rackBtn.setBounds (h.removeFromRight (52).reduced (1));
    h.removeFromRight (4);
    axisBtn.setBounds (h.removeFromRight (92).reduced (1));
    r.removeFromTop (4);
    if (axis == 0) r.removeFromBottom (10); else r.removeFromRight (10);
    grid.setBounds (r);
    for (auto* c : cells)
    {
        const auto cr = cellRect (c->m);
        c->setBounds (cr);
        c->setVisible (cr.intersects (grid.getLocalBounds()));
    }
}

void MacroPanel::scrollTo (int step, bool animate)
{
    target = juce::jlimit (0, maxStep(), step);
    if (! animate) { pos = (float) target; resized(); }
    repaint();
}

void MacroPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) { wheel (w.deltaX, w.deltaY); }

void MacroPanel::wheel (float dx, float dy)
{
    // one axis only: SIDE takes either wheel direction as sideways; UP / DOWN takes only the up / down wheel
    const float dv = axis == 0 ? (std::abs (dx) > std::abs (dy) ? -dx : -dy) : -dy;
    wheelAcc += dv;
    if (wheelAcc > 0.12f) { scrollTo (target + 1); wheelAcc = 0.f; }
    else if (wheelAcc < -0.12f) { scrollTo (target - 1); wheelAcc = 0.f; }
}

void MacroPanel::mouseDown (const juce::MouseEvent& e) { mouseDrag (e); }

void MacroPanel::mouseDrag (const juce::MouseEvent& e)
{
    const auto b = barRect().expanded (4.f);
    if (! b.contains (e.mouseDownPosition)) return;
    const float t = axis == 0 ? (e.position.x - b.getX()) / b.getWidth() : (e.position.y - b.getY()) / b.getHeight();
    scrollTo (juce::roundToInt (juce::jlimit (0.f, 1.f, t) * maxStep()));
}

void MacroPanel::tick()
{
    if (std::abs (pos - (float) target) > 0.001f)
    {
        pos += ((float) target - pos) * 0.35f;
        if (std::abs (pos - (float) target) < 0.01f) pos = (float) target;
        resized();
        repaint();
    }
    for (auto* c : cells) if (c->isVisible()) c->sync();
}

void MacroPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (crt::glass); g.fillRoundedRectangle (r, 8.f);
    g.setColour (col.interpolatedWith (crt::phos, 0.4f).withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), 8.f, 1.f);
    g.setFont (ck::mono (10.f));
    g.setColour (crt::phos.withAlpha (0.85f));
    juce::String shown;
    {
        int lo = 99, hi = 0;
        for (int m = 0; m < Params::numMacros; ++m)
            if (grid.getLocalBounds().contains (cellRect (m).withSizeKeepingCentre (2, 2))) { lo = juce::jmin (lo, m + 1); hi = juce::jmax (hi, m + 1); }
        shown = lo <= hi ? juce::String (lo) + "-" + juce::String (hi) : juce::String();
    }
    fitText (g, "MACROS " + shown, head.toFloat().reduced (8.f, 0.f).withTrimmedRight (150.f), juce::Justification::centredLeft);
    // the scroll bar: where the 8 on screen sit in the 16
    const auto b = barRect();
    g.setColour (crt::phos.withAlpha (0.12f)); g.fillRoundedRectangle (b, 2.5f);
    const float frac = 0.5f, off = maxStep() > 0 ? pos / (float) maxStep() : 0.f;
    const auto th = axis == 0 ? b.withWidth (b.getWidth() * frac).withX (b.getX() + off * b.getWidth() * (1.f - frac))
                              : b.withHeight (b.getHeight() * frac).withY (b.getY() + off * b.getHeight() * (1.f - frac));
    g.setColour (col.interpolatedWith (crt::phos, 0.4f)); g.fillRoundedRectangle (th, 2.5f);
}

void MacroPanel::paintOverChildren (juce::Graphics& g)
{
    crt::glassOver (g, getLocalBounds().toFloat(), 0.f, 8.f);
}

std::vector<MacroFx> ui::macroFxList (MeltdeckProcessor& proc, int deck)
{
    std::vector<MacroFx> out;
    auto D = [deck] (const char* id) { return Params::d (deck, id); };
    struct E { const char* key; const char* name; const char* on; std::vector<std::pair<const char*, const char*>> knobs; const char* loop; const char* kit; const char* note; const char* group; };
    const E es[] {
        { "repeat",  "REPEAT",  "repeat",  { { "repLen", "LENGTH" } }, "repLoop", "repKit", "", "DECK EFFECTS" },
        { "stutter", "STUTTER", "stutter", { { "stutRate", "RATE" }, { "stutRoll", "ROLL" }, { "stutDecay", "DECAY" } }, "stutLoop", "stutKit", "", "DECK EFFECTS" },
        { "chop",    "CHOP",    "chop",    { { "chopRate", "STEP" }, { "chopLen", "LENGTH" }, { "chopPos", "POSITION" } }, "chopLoop", "chopKit", "", "DECK EFFECTS" },
        { "glitch",  "GLITCH",  "glitch",  { { "glitchAmt", "CHANCE" }, { "glitchSize", "SIZE" }, { "glitchLen", "LENGTH" }, { "glitchPos", "POSITION" },
                                             { "glitchGrid", "GRID" }, { "mash", "MASH" }, { "glitchMode", "MODE" } }, "glitchLoop", "glitchKit", "", "DECK EFFECTS" },
        { "tdist",   "TIME",    "tdist",   { { "tdDepth", "DEPTH" }, { "tdMode", "MODE" } }, "", "", "TIME bends the loop only", "DECK EFFECTS" },
        { "loop",    "LOOP",    "loop",    { { "loopLen", "LENGTH" } }, "", "", "LOOP loops the track (the loop audio)", "DECK EFFECTS" },
        { "mash",    "MASH",    "",        { { "mash", "AMOUNT" } }, "", "", "MASH works on the loop only", "DECK EFFECTS" },
        { "filter",  "FILTER",  "",        { { "filter", "CUTOFF" } }, "", "", "On all of this deck's sound", "DECK MIXER" },
        { "pitch",   "PITCH",   "",        { { "pitch", "PITCH" } }, "", "", "On all of this deck's sound", "DECK MIXER" },
        { "gain",    "GAIN",    "",        { { "gain", "GAIN" } }, "", "", "On all of this deck's sound", "DECK MIXER" },
        { "pan",     "PAN",     "",        { { "pan", "PAN" } }, "", "", "On all of this deck's sound", "DECK MIXER" },
        { "loopVol", "LOOP VOL","loopAud", { { "loopVol", "LEVEL" } }, "", "", "The loop audio only", "DECK MIXER" },
        { "kitVol",  "KIT VOL", "kit",     { { "kitVol", "LEVEL" } }, "", "", "The kit audio only", "DECK MIXER" },
    };
    for (auto& e : es)
    {
        MacroFx f;
        f.key = e.key; f.name = e.name; f.group = e.group; f.audioNote = e.note;
        if (*e.on) f.onPid = D (e.on);
        for (auto& k : e.knobs) if (proc.apvts.getParameter (D (k.first)) != nullptr) f.knobs.push_back ({ D (k.first), k.second });
        if (*e.loop) { f.loopPid = D (e.loop); f.kitPid = D (e.kit); }
        if (! f.knobs.empty()) out.push_back (f);
    }
    // the devices in this deck's FX RACK chains: TRACK (the loop, and the kit with FX > KIT on) and KIT A - D (kit ranks)
    std::vector<int> buses { deck + 1 };
    for (int k = 0; k < rk::kitBusesPerDeck; ++k) buses.push_back (rk::kitBus (deck, k));
    buses.push_back (0);
    for (int b : buses)
        for (int q = 0; q < rk::numSlots; ++q)
        {
            const int t = proc.rack.typeAt (b, q);
            if (t < 0) continue;
            MacroFx f;
            const juce::String bus = b == deck + 1 ? juce::String ("TRACK") : rk::busName (b);
            f.key = "rk:" + juce::String (b) + ":" + juce::String (q);
            f.name = juce::String (rk::types[t].name);
            f.group = "FX RACK";
            f.onPid = rk::id (b, q, "on");
            for (int k = 0; k < rk::numKnobs; ++k)
                if (juce::String (rk::types[t].knob[k]).isNotEmpty()) f.knobs.push_back ({ rk::id (b, q, ("k" + juce::String (k + 1)).toRawUTF8()), rk::types[t].knob[k] });
            f.knobs.push_back ({ rk::id (b, q, "mix"), t == rk::delay || t == rk::reverb ? "SEND" : "MIX" });
            f.audioNote = b == deck + 1 ? "On the TRACK chain: the loop (and the kit, with FX > KIT on). Move it in the FX RACK to change"
                        : b == 0 ? "On the MAIN chain: all decks" : "On the " + bus + " chain: the kit ranks sent to it";
            f.name = bus + " " + juce::String (q + 1) + " " + f.name;
            out.push_back (f);
        }
    return out;
}

MacroEditPanel::MacroEditPanel (MeltdeckProcessor& p, int d, int mm, juce::Colour c) : proc (p), deck (d), m (mm), col (c)
{
    rclick::flag (*this);
    fxList = ui::macroFxList (proc, deck);
    for (auto* cb : { &fxBox, &knobBox }) addAndMakeVisible (cb);
    nameEd.setFont (ck::mono (12.f));
    nameEd.setInputRestrictions (16);
    nameEd.onTextChange = [this] { proc.macroSetName (deck, m, nameEd.getText().toUpperCase()); if (onChange) onChange(); };
    addAndMakeVisible (nameEd);
    fxBox.onChange = [this] { const int id = fxBox.getSelectedId(); if (id >= 1 && id <= (int) fxList.size() && id - 1 != fxIndex()) pickFx (id - 1); };
    knobBox.onChange = [this] { if (knobBox.getSelectedId() >= 1) pickKnob (knobBox.getSelectedId() - 1); };
    for (int a = 0; a < 3; ++a)
    {
        audB[a].setClickingTogglesState (false);
        audB[a].setColour (juce::TextButton::buttonOnColourId, col);
        audB[a].onClick = [this, a] { setAudio (a); };
        addAndMakeVisible (audB[a]);
    }
    audB[0].setTooltip ("The effect cuts the loop (track) audio only; the kit plays on");
    audB[1].setTooltip ("The effect cuts the kit only; the loop plays on");
    audB[2].setTooltip ("The effect cuts the loop and the kit");
    for (auto* sl : { &minS, &maxS })
    {
        sl->setSliderStyle (juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 16);
        sl->setRange (0.0, 100.0, 1.0);
        sl->setTextValueSuffix ("%");
        sl->setColour (juce::Slider::trackColourId, col);
        sl->onValueChange = [this]
        {
            const auto dd = proc.macroDef (deck, m);
            if (dd.links.empty()) return;
            proc.macroSetRange (deck, m, 0, (float) minS.getValue() / 100.f, (float) maxS.getValue() / 100.f);
            if (onChange) onChange();
        };
        addAndMakeVisible (sl);
    }
    minS.setTooltip ("Where the knob's control sits with the knob all the way left");
    maxS.setTooltip ("Where it sits with the knob all the way right (MAX under MIN turns it backwards)");
    moreB.setTooltip ("More links: one macro can move several controls at once, each over its own range");
    moreB.onClick = [this] { if (onMoreLinks) onMoreLinks(); };
    clearB.setTooltip ("Empty this macro (pick a new effect for it)");
    clearB.onClick = [this] { proc.macroClear (deck, m); sync(); if (onChange) onChange(); };
    for (auto* b : { &moreB, &clearB }) addAndMakeVisible (b);
    setSize (380, 252);
    sync();
}

int MacroEditPanel::fxIndex() const
{
    const auto d = proc.macroDef (deck, m);
    for (int i = 0; i < (int) fxList.size(); ++i)
    {
        if (d.fx.isNotEmpty() && fxList[(size_t) i].key == d.fx) return i;
        if (d.fx.isEmpty() && ! d.links.empty())   // (macros made before EDIT): the effect its first link belongs to
            for (auto& k : fxList[(size_t) i].knobs) if (k.first == d.links[0].pid && (d.sw.empty() || d.sw[0].pid == fxList[(size_t) i].onPid)) return i;
    }
    return -1;
}

void MacroEditPanel::sync()
{
    const auto d = proc.macroDef (deck, m);
    if (! nameEd.hasKeyboardFocus (true)) nameEd.setText (d.name, juce::dontSendNotification);
    fxBox.clear (juce::dontSendNotification);
    juce::String grp;
    for (int i = 0; i < (int) fxList.size(); ++i)
    {
        if (fxList[(size_t) i].group != grp) { grp = fxList[(size_t) i].group; fxBox.addSectionHeading (grp); }
        fxBox.addItem (fxList[(size_t) i].name, i + 1);
    }
    const int fi = fxIndex();
    if (fi >= 0) fxBox.setSelectedId (fi + 1, juce::dontSendNotification);
    else fxBox.setText (d.links.empty() ? juce::String ("(pick an effect)") : juce::String ("CUSTOM LINKS"), juce::dontSendNotification);
    knobBox.clear (juce::dontSendNotification);
    knobBox.setEnabled (fi >= 0);
    if (fi >= 0)
    {
        const auto& f = fxList[(size_t) fi];
        for (int k = 0; k < (int) f.knobs.size(); ++k) knobBox.addItem (f.knobs[(size_t) k].second, k + 1);
        for (int k = 0; k < (int) f.knobs.size(); ++k) if (! d.links.empty() && f.knobs[(size_t) k].first == d.links[0].pid) knobBox.setSelectedId (k + 1, juce::dontSendNotification);
        keyText = f.onPid.isNotEmpty() ? f.name.fromLastOccurrenceOf (" ", false, false) + " on / off" : juce::String ("bypass (OFF = back to its default)");
        if (! d.sw.empty() && f.onPid.isEmpty()) keyText = proc.linkLabel (d.sw[0].pid) + " on / off";
    }
    else keyText = d.sw.empty() ? (d.links.empty() ? juce::String ("-") : juce::String ("bypass (OFF = back to its default)")) : proc.linkLabel (d.sw[0].pid) + " on / off";
    const int au = audioNow();
    for (int a = 0; a < 3; ++a) { audB[a].setVisible (au >= 0); audB[a].setToggleState (a == au, juce::dontSendNotification); }
    audText = fi >= 0 && au < 0 ? fxList[(size_t) fi].audioNote : juce::String();
    const bool hasL = ! d.links.empty();
    minS.setEnabled (hasL); maxS.setEnabled (hasL);
    minS.setValue (hasL ? juce::roundToInt (d.links[0].lo * 100.f) : 0, juce::dontSendNotification);
    maxS.setValue (hasL ? juce::roundToInt (d.links[0].hi * 100.f) : 100, juce::dontSendNotification);
    repaint();
}

void MacroEditPanel::pickFx (int index)
{
    if (index < 0 || index >= (int) fxList.size()) return;
    const auto& f = fxList[(size_t) index];
    const auto d = proc.macroDef (deck, m);
    // a new name only if the old one was the default or the old effect's own
    const int old = fxIndex();
    const bool rename = d.name.startsWith ("MACRO ") || (old >= 0 && d.name == fxList[(size_t) old].name) || d.links.empty();
    proc.macroClearLinks (deck, m);
    proc.macroSetFx (deck, m, f.key);
    if (rename) proc.macroSetName (deck, m, f.name.fromLastOccurrenceOf (" ", false, false).isNotEmpty() && f.group == "FX RACK" ? f.name.fromLastOccurrenceOf (" ", false, false) : f.name);
    proc.macroAddLink (deck, m, f.knobs[0].first);
    if (f.onPid.isNotEmpty()) proc.macroAddSwitch (deck, m, f.onPid);
    sync();
    if (onChange) onChange();
}

void MacroEditPanel::pickKnob (int index)
{
    const int fi = fxIndex();
    if (fi < 0 || index < 0 || index >= (int) fxList[(size_t) fi].knobs.size()) return;
    const auto d = proc.macroDef (deck, m);
    if (! d.links.empty() && d.links[0].pid == fxList[(size_t) fi].knobs[(size_t) index].first) return;
    for (int i = (int) d.links.size(); --i >= 0;) proc.macroRemoveLink (deck, m, i);
    proc.macroAddLink (deck, m, fxList[(size_t) fi].knobs[(size_t) index].first);
    sync();
    if (onChange) onChange();
}

int MacroEditPanel::audioNow() const
{
    const int fi = fxIndex();
    if (fi < 0 || fxList[(size_t) fi].loopPid.isEmpty()) return -1;
    auto P = [this] (const juce::String& id) { auto* v = proc.apvts.getRawParameterValue (id); return v != nullptr && v->load() > 0.5f; };
    const bool l = P (fxList[(size_t) fi].loopPid), k = P (fxList[(size_t) fi].kitPid);
    return l && k ? 2 : k ? 1 : 0;
}

void MacroEditPanel::setAudio (int which)
{
    const int fi = fxIndex();
    if (fi < 0 || fxList[(size_t) fi].loopPid.isEmpty()) return;
    auto set = [this] (const juce::String& id, bool on)
    { if (auto* prm = proc.apvts.getParameter (id)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (on ? 1.f : 0.f); prm->endChangeGesture(); } };
    set (fxList[(size_t) fi].loopPid, which != 1);
    set (fxList[(size_t) fi].kitPid, which != 0);
    sync();
    if (onChange) onChange();
}

void MacroEditPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    r.removeFromTop (20);
    auto row = [&r] (int h) { auto x = r.removeFromTop (h); r.removeFromTop (6); return x.withTrimmedLeft (70); };
    nameEd.setBounds (row (22));
    fxBox.setBounds (row (22));
    knobBox.setBounds (row (22));
    row (16);   // the key's text (paint)
    {
        auto a = row (22);
        const int w = a.getWidth() / 3;
        for (int i = 0; i < 3; ++i) audB[i].setBounds (a.removeFromLeft (w).reduced (2, 0));
    }
    minS.setBounds (row (20));
    maxS.setBounds (row (20));
    auto b = r.removeFromBottom (24);
    clearB.setBounds (b.removeFromRight (80));
    b.removeFromRight (6);
    moreB.setBounds (b.removeFromRight (130));
}

void MacroEditPanel::paint (juce::Graphics& g)
{
    g.fillAll (ck::screen);
    auto r = getLocalBounds().reduced (10);
    g.setColour (col); g.setFont (ck::mono (11.f));
    g.drawText ("EDIT MACRO " + juce::String (m + 1), r.removeFromTop (20), juce::Justification::centredLeft);
    g.setFont (ck::mono (10.f));
    const char* labels[] { "NAME", "EFFECT", "KNOB", "ON / OFF", "AUDIO", "MIN", "MAX" };
    const int hs[] { 22, 22, 22, 16, 22, 20, 20 };
    for (int i = 0; i < 7; ++i)
    {
        auto x = r.removeFromTop (hs[i]); r.removeFromTop (6);
        g.setColour (ck::stencil.withAlpha (0.8f));
        g.drawText (labels[i], x.removeFromLeft (70), juce::Justification::centredLeft);
        if (i == 3) { g.setColour (ck::paper.withAlpha (0.85f)); g.drawText (keyText, x, juce::Justification::centredLeft); }
        if (i == 4 && audText.isNotEmpty()) { g.setColour (ck::paper.withAlpha (0.7f)); g.setFont (ck::mono (9.f)); g.drawFittedText (audText, x, juce::Justification::centredLeft, 2); g.setFont (ck::mono (10.f)); }
    }
}

void MacroPanel::showEdit (int m, juce::Component* at)
{
    auto panel = std::make_unique<MacroEditPanel> (proc, deck, m, col);
    panel->onChange = [safe = juce::Component::SafePointer<MacroPanel> (this), m] { if (safe != nullptr) safe->cells[m]->sync(); };
    panel->onMoreLinks = [safe = juce::Component::SafePointer<MacroPanel> (this), m] { if (safe != nullptr) safe->showMacroMenu (m, safe->cells[m]); };
    juce::CallOutBox::launchAsynchronously (guardedPopup (std::move (panel)), at->getScreenBounds(), nullptr);
}

void MacroPanel::showLinkMenu (int m, juce::Component* at)
{
    juce::PopupMenu root;
    auto ids = std::make_shared<std::vector<juce::String>>();
    root.addSectionHeader ("MACRO " + juce::String (m + 1) + "  " + proc.macroDef (deck, m).name + ": link (or unlink)");
    macroLinkMenu (proc, deck, m, root, *ids, 0);
    root.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at),
                        [safe = juce::Component::SafePointer<MacroPanel> (this), m, ids] (int r)
                        {
                            if (safe == nullptr || r <= 0 || r > (int) ids->size()) return;
                            auto& pr = safe->proc;
                            const auto pid = (*ids)[(size_t) r - 1];
                            const auto d = pr.macroDef (safe->deck, m);
                            for (int i = 0; i < (int) d.links.size(); ++i)
                                if (d.links[(size_t) i].pid == pid) { pr.macroRemoveLink (safe->deck, m, i); safe->cells[m]->sync(); return; }
                            pr.macroAddLink (safe->deck, m, pid);
                            // a fresh macro takes the name of what it moves
                            if (d.links.empty() && d.name.startsWith ("MACRO ")) pr.macroSetName (safe->deck, m, pr.linkLabel (pid).fromLastOccurrenceOf (" ", false, false));
                            safe->cells[m]->sync();
                        });
}

void MacroPanel::showMacroMenu (int m, juce::Component* at)
{
    const auto d = proc.macroDef (deck, m);
    juce::PopupMenu root;
    root.addSectionHeader ("MACRO " + juce::String (m + 1) + "  " + d.name);
    root.addItem (1, "Rename...");
    root.addItem (2, "Knob (sweeps each range)", true, ! d.toggle);
    root.addItem (3, "Toggle (jumps between each MIN and MAX)", true, d.toggle);
    auto ids = std::make_shared<std::vector<juce::String>>();
    {
        juce::PopupMenu lm;
        macroLinkMenu (proc, deck, m, lm, *ids, 1000);
        root.addSubMenu ("Link / unlink a parameter", lm);
    }
    if (! d.links.empty())
    {
        root.addSeparator();
        root.addSectionHeader ("LINKS: each moves from MIN to MAX as the macro turns");
        for (int i = 0; i < (int) d.links.size(); ++i)
        {
            const auto& l = d.links[(size_t) i];
            juce::PopupMenu sm;
            sm.addItem (2000 + i * 10 + 0, "MIN = where it is now");
            sm.addItem (2000 + i * 10 + 1, "MAX = where it is now");
            sm.addItem (2000 + i * 10 + 2, "Invert (swap MIN and MAX)");
            sm.addItem (2000 + i * 10 + 3, "Full range (0 - 100%)");
            sm.addSeparator();
            sm.addItem (2000 + i * 10 + 4, "Unlink");
            root.addSubMenu (proc.linkLabel (l.pid) + "   " + juce::String (juce::roundToInt (l.lo * 100.f)) + "% > " + juce::String (juce::roundToInt (l.hi * 100.f)) + "%", sm);
        }
        root.addItem (50, "Unlink all");
    }
    root.addSeparator();
    root.addItem (51, "Back to the default macros (all 16 of this deck)");
    root.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at),
                        [safe = juce::Component::SafePointer<MacroPanel> (this), m, ids, d] (int r)
                        {
                            if (safe == nullptr || r <= 0) return;
                            auto& pr = safe->proc;
                            const int dk = safe->deck;
                            if (r == 1)
                            {
                                auto* w = new juce::AlertWindow ("Rename macro " + juce::String (m + 1), "A short name (16 letters at most).", juce::MessageBoxIconType::NoIcon, safe.getComponent());
                                w->addTextEditor ("name", d.name, {});
                                w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
                                w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                                w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, m] (int res)
                                {
                                    if (safe != nullptr && res == 1) { safe->proc.macroSetName (safe->deck, m, w->getTextEditorContents ("name").toUpperCase()); safe->cells[m]->sync(); }
                                }), true);
                                return;
                            }
                            if (r == 2 || r == 3) pr.macroSetToggle (dk, m, r == 3);
                            else if (r > 1000 && r <= 1000 + (int) ids->size())
                            {
                                const auto pid = (*ids)[(size_t) r - 1001];
                                bool was = false;
                                for (int i = 0; i < (int) d.links.size() && ! was; ++i) if (d.links[(size_t) i].pid == pid) { pr.macroRemoveLink (dk, m, i); was = true; }
                                if (! was) pr.macroAddLink (dk, m, pid);
                            }
                            else if (r >= 2000 && r < 2000 + 10 * (int) d.links.size())
                            {
                                const int i = (r - 2000) / 10, op = (r - 2000) % 10;
                                const auto& l = d.links[(size_t) i];
                                const float now = pr.apvts.getParameter (l.pid) != nullptr ? pr.apvts.getParameter (l.pid)->getValue() : 0.f;
                                if (op == 0) pr.macroSetRange (dk, m, i, now, l.hi);
                                else if (op == 1) pr.macroSetRange (dk, m, i, l.lo, now);
                                else if (op == 2) pr.macroSetRange (dk, m, i, l.hi, l.lo);
                                else if (op == 3) pr.macroSetRange (dk, m, i, 0.f, 1.f);
                                else pr.macroRemoveLink (dk, m, i);
                            }
                            else if (r == 50) for (int i = (int) d.links.size() - 1; i >= 0; --i) pr.macroRemoveLink (dk, m, i);
                            else if (r == 51) { pr.macroDefaults (dk); pr.macroResync(); }
                            for (auto* c : safe->cells) c->sync();
                        });
}

void DeckStrip::layoutScreenControls()
{
    auto r = scrCtrlArea;
    if (r.isEmpty() || collapsed) return;
    const int m = eq.mode;
    auto place = [] (ParamControl* pc, juce::Rectangle<int> cell)
    {
        pc->setBounds (pc->isToggle() || dynamic_cast<juce::AudioParameterChoice*> (pc->param) != nullptr ? cell.withSizeKeepingCentre (cell.getWidth() - 4, 26) : cell);
    };
    if (m == 0)
    {
        // EQ: switches, band 1-8 on / off, then the knobs
        auto row = r.removeFromTop (30);
        const int w4 = row.getWidth() / 4;
        for (int k = 0; k < 3; ++k) place (eqCtrls[k], row.removeFromLeft (w4));
        duckShapeBtn.setBounds (row.removeFromRight (50).withSizeKeepingCentre (48, 24));
        place (eqCtrls[3], row);   // Duck (LOOP / KIT) + its SHAPE
        r.removeFromTop (2);
        {
            // FX M / S: under FX > Loop and FX > Kit
            auto ms = r.removeFromTop (26);
            const int hw = w4 / 2;
            {
                auto onOff = ms.removeFromLeft (w4);   // LOOP / KIT audio on / off, under EQ ON
                msCtrls[4]->setBounds (onOff.removeFromLeft (hw).withSizeKeepingCentre (hw - 2, 22));
                msCtrls[5]->setBounds (onOff.withSizeKeepingCentre (hw - 2, 22));
            }
            for (int k = 0; k < 4; ++k) msCtrls[k]->setBounds (ms.removeFromLeft (hw).withSizeKeepingCentre (hw - 2, 22));
        }
        r.removeFromTop (2);
        auto bands = r.removeFromTop (26);
        const int bw = bands.getWidth() / Params::numEqBands;
        for (auto* b : eqBandBtns) b->setBounds (bands.removeFromLeft (bw).reduced (2, 0));
        r.removeFromTop (6);
        auto knobs = r.removeFromTop (juce::jmin (76, r.getHeight()));
        const int kw = r.getWidth() / 5;
        mixKnobs[3]->setBounds (knobs.removeFromLeft (kw));   // FILTER first, then EQ Out, Loop Vol, Kit Vol, Duck Amt
        for (int k = 4; k < eqCtrls.size(); ++k) eqCtrls[k]->setBounds (knobs.removeFromLeft (kw));
    }
    else if (m == 1)
    {
        auto row = r.removeFromTop (30);
        const int w3 = row.getWidth() / 3;
        place (smpCtrls[0], row.removeFromLeft (w3 + 20));
        place (smpCtrls[1], row.removeFromLeft (w3 - 20));
        place (smpCtrls[2], row);
        r.removeFromTop (6);
        auto row2 = r.removeFromTop (juce::jmin (76, r.getHeight()));
        const int w = row2.getWidth() / 3;
        place (smpCtrls[3], row2.removeFromLeft (w));
        smpCtrls[4]->setBounds (row2.removeFromLeft (w));
        smpWav.setBounds (row2.withSizeKeepingCentre (juce::jmin (90, row2.getWidth()), 28));
    }
    else if (macros != nullptr)
    {
        fxLabelRows.clear();
        macros->setBounds (r);
    }
    else
    {
        // VIS + EFFECTS: two groups; one row per effect, its name at the left
        auto gt = r.removeFromTop (24);
        fxGroupTabs[0].setBounds (gt.removeFromLeft (gt.getWidth() * 3 / 5).reduced (2, 0));
        fxGroupTabs[1].setBounds (gt.reduced (2, 0));
        r.removeFromTop (6);
        const int first = fxGroup == 0 ? pgRepeat : pgGlitch, last = fxGroup == 0 ? pgChop : pgTime;
        int rows = 0;
        for (int p = first; p <= last; ++p) rows += (pageCtrls[p].size() + 4) / 5;
        const int rh = juce::jmin (62, r.getHeight() / juce::jmax (1, rows));
        fxLabelRows.clear();
        for (int p = (fxGroup == 0 ? pgChop : pgGlitch); fxGroup == 0 ? p >= pgRepeat : p <= pgTime; p += (fxGroup == 0 ? -1 : 1))
        {
            auto& pc = pageCtrls[p];
            for (int k = 0; k < pc.size(); k += 5)
            {
                auto row = r.removeFromTop (rh);
                if (k == 0) fxLabelRows.add ({ p, row.removeFromLeft (54) }); else row.removeFromLeft (54);
                const int cw = row.getWidth() / 5;
                for (int j = k; j < juce::jmin (k + 5, pc.size()); ++j) place (pc[j], row.removeFromLeft (cw));
            }
        }
    }
}

void DeckStrip::refresh()
{
    vis.setLook (getLook());
    if (macros != nullptr && macros->isVisible()) macros->tick();
    auto& d = proc.getDeck (deck);
    auto s = d.getSampleForGui();
    info.setText (s ? juce::String (s->length() / s->sampleRate, 1) + "s " + s->file.getFileExtension().substring (1).toUpperCase() : "EMPTY", juce::dontSendNotification);
    // "Artist – Title" on the main line; album on the dim line beside it
    trackTitle.setText (s ? (s->info.artist.isNotEmpty() ? s->info.artist + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 ")) : juce::String())
                              + s->info.title : juce::String(), juce::dontSendNotification);
    trackTitle.setTooltip ("Deck " + juce::String (deck + 1) + ": " + trackTitle.getText());
    trackArtist.setText (s ? s->info.album : juce::String(), juce::dontSendNotification);
    playBtn.setToggleState (d.uiPlaying.load(), juce::dontSendNotification);
    for (int t = 0; t < tabs.size(); ++t)
        if (tabParam[t] != nullptr) tabs[t]->setToggleState (tabParam[t]->load() > 0.5f, juce::dontSendNotification);
    playBtn.setButtonText (d.uiPlaying.load() ? "PAUSE" : (d.uiPending.load() ? ((juce::Time::getMillisecondCounter() / 200) % 2 ? "WAIT" : "") : "PLAY"));
    {
        const int dest = proc.routeOf (deck);
        const juce::String lbl = dest >= 0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92")) + "D" + juce::String (dest + 1) : "OUT";
        if (lbl != outJack.label || (dest >= 0) != outJack.plugged) { outJack.label = lbl; outJack.plugged = dest >= 0; outJack.repaint(); }
        takeDrag.repaint();
    }

    auto& sep = proc.getStemSeparator();
    const int st = sep.getState (deck);
    juce::String btn = "STEMS", stat;
    if (s != nullptr && s->hasStems && s->stemProgress.load() < 0.999f)
    { btn = "STEMS " + juce::String (juce::roundToInt (s->stemProgress.load() * 100.f)) + "%"; stat = "STEM MIXER (live, splitting)"; }
    else if (s != nullptr && s->hasStems) { btn = "STEMS OK"; stat = "STEM MIXER"; }
    else if (st == StemSeparator::queued) { btn = "QUEUED"; stat = "Waiting..."; }
    else if (st == StemSeparator::running) { btn = "SPLIT " + juce::String (juce::roundToInt (sep.getProgress (deck) * 100.f)) + "%"; stat = "Separating on device"; }
    else if (st == StemSeparator::building) { btn = "BUILDING"; stat = "Crossover @230 Hz"; }
    else if (st == StemSeparator::failed) { btn = "RETRY"; stat = sep.getMessage (deck); }
    else stat = s != nullptr ? "Stems not split yet: press STEMS" : "Load a track: stems split on their own";
    stemsBtn.setButtonText (btn);
    {
        // stems are the default: the key only shows while you need it (split by hand, retry) and never says "OK"
        const bool needsYou = ! collapsed && s != nullptr && ! s->hasStems
                              && st != StemSeparator::running && st != StemSeparator::building && st != StemSeparator::queued;
        if (stemsBtn.isVisible() != needsYou) stemsBtn.setVisible (needsYou);
    }
    stemsBtn.setToggleState (s != nullptr && s->hasStems, juce::dontSendNotification);
    stemsBtn.setEnabled (s != nullptr && ! s->hasStems && st != StemSeparator::running && st != StemSeparator::building);
    stemStatus.setText (stat, juce::dontSendNotification);
    stemStatus.setTooltip (stat);
    const bool hasStems = s != nullptr && s->hasStems;
    // stem controls are grey until the stems are ready; hover says why
    const juce::String why = hasStems ? juce::String() : (s == nullptr ? juce::String ("Stems: no track loaded") : "Stems not ready: " + stat);
    for (auto* k : stemKnobs) { k->setAlpha (hasStems ? 1.f : 0.35f); k->setEnabled (hasStems); }
    if (why != stemWhy)
    {
        stemWhy = why;
        for (int st2 = 0; st2 < stemMutes.size(); ++st2)
            if (auto* b = stemMutes[st2]->getButton())
                b->setTooltip (hasStems ? juce::String (Params::stemNames[st2]) + ": click to turn the stem off (dark key), click again to turn it on (lit key)" : why);
    }
    mixKnobs[4]->setAlpha (proc.apvts.getRawParameterValue (Params::d (deck, "sync"))->load() > 0.5f ? 0.35f : 1.f);   // Rate only matters with Sync off
    for (auto* m : stemMutes) { m->setAlpha (hasStems ? 1.f : 0.35f); m->setEnabled (hasStems); }
    for (auto* ss : stemSlides) { ss->setAlpha (hasStems ? 1.f : 0.35f); ss->setEnabled (hasStems); }

    // redraw the screens only while something changes: playing, sound (kit, hits, tails), a setting, the position, the
    // stems, or the mouse over this deck. A slow pass every 0.5 s catches anything else.
    const double pos = d.uiPos.load();
    const float stemP = s != nullptr ? s->stemProgress.load() : -1.f;
    const bool live = d.uiPlaying.load() || d.uiPending.load() || d.uiPeak.load() > 1.0e-4f
                      || proc.apvts.getRawParameterValue (Params::d (deck, "kit"))->load() > 0.5f
                      || drawnSig != uiSig || pos != drawnPos || s.get() != drawnSample || stemP != drawnStem
                      || (uiMouseMoved && hovered());
    quietTicks = live ? 0 : quietTicks + 1;
    drawnSig = uiSig; drawnPos = pos; drawnSample = s.get(); drawnStem = stemP;
    if (quietTicks < 15 || quietTicks % 15 == 0)   // keep drawing 0.5 s after the last change (fades, decays)
    {
        if (focus == pgSeq) seqGrid->repaint();
        if (focus == pgKit && ! collapsed) kitPage->tick();
        else seqStrip->tick();
        wave.repaint();
        scope.repaint();
    }
    {
        // the art and the BPM readout change only with the track, a setting, the tempo or MIDI learn
        juce::uint64 k = uiSig ^ (juce::uint64) (juce::pointer_sized_uint) s.get();
        k = k * 31 + (juce::uint64) juce::roundToInt (proc.uiBpm.load() * 100.0);
        k = k * 31 + (proc.learnMode.load() ? 1u : 0u) + (d.beatMapActive() ? 2u : 0u);
        if (k != bpmKey) { bpmKey = k; bpm.repaint(); art.repaint(); }
        else if (uiMouseMoved && art.isMouseOver (true)) art.repaint();
    }
    for (auto* p : pads) p->tick();
    spec.tick();
    if (collapsed && cardSeq)
    {
        // sequence tabs: lit = playing, blinking = cued, dim = empty
        auto& kit = proc.getKit (deck);
        const bool running = kit.uiStep.load() >= 0;
        const int playing = running ? kit.uiPat.load() : kit.playPat.load(), cued = kit.cuedPat.load();
        const bool blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
        for (int q = 0; q < bd::numPats; ++q)
        {
            auto& b = seqTabs[q];
            const bool on = q == playing || (q == cued && blink);
            if (b.getToggleState() != on) b.setToggleState (on, juce::dontSendNotification);
            const float a = kit.patternHasNotes (q) ? 1.f : 0.45f;
            if (std::abs (b.getAlpha() - a) > 0.01f) b.setAlpha (a);
        }
    }
}

void DeckStrip::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load sample into deck " + juce::String (deck + 1), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f.existsAsFile()) proc.backup ("before load deck " + juce::String (deck + 1));
        if (f.existsAsFile() && ! proc.loadFile (deck, f))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "SIIIIQ", "Couldn't read " + f.getFileName());
    });
}

void DeckStrip::itemDropped (const SourceDetails& sd)
{
    dragOver = false;
    const int from = sd.description.toString().getTrailingIntValue();
    if (proc.duplicateDeck (from, deck)) { if (collapsed && onSelect != nullptr) onSelect(); }
    repaint();
}

void DeckStrip::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();
    if (! files.isEmpty()) { proc.backup ("before load deck " + juce::String (deck + 1)); proc.loadFile (deck, juce::File (files[0])); }
    if (collapsed && onSelect != nullptr) onSelect();   // dropping a track on a card opens that deck
}

//==============================================================================
FxUnit::FxUnit (MeltdeckProcessor& p, int u, const juce::StringArray& ids, const juce::StringArray& labels, juce::Colour c, const SkinState& s, int seed)
    : Plate (s, c, seed), proc (p), unit (u), vis (s, c, seed), xy (p, u, ids, labels, c)
{
    vis.compact = true;
    addAndMakeVisible (vis);
    addChildComponent (xy);
    outJack.col = c;
    outJack.setTooltip ("Pickwhip: drag onto a deck to switch this effect on / off there, or onto the top bar for master");
    addAndMakeVisible (outJack);
    for (int i = 0; i < ids.size(); ++i) addAndMakeVisible (controls.add (new ParamControl (p, ids[i], labels[i], c)));
    // Targets: M = master bus (every deck), 1-4 = insert on that deck. Any combination.
    for (int t = 0; t < Params::numFxTargets; ++t)
    {
        auto* pc = targets.add (new ParamControl (p, Params::targetID (u, t), Params::fxTargetShort[t], t == 0 ? fxCol : deckCol[t - 1]));
        pc->getButton()->setTooltip (t == 0 ? juce::String ("Run on the master bus (all decks). Switches the deck buttons off; turning M off brings them back.")
                                            : "Run as an insert on deck " + juce::String (t));
        addAndMakeVisible (pc);
    }
    // M is exclusive: switching it on remembers and clears the deck targets, switching it off restores them.
    // Picking a deck while M is on switches M off.
    const juce::Identifier prevKey ("fxPrev" + juce::String (u));
    auto setTarget = [this] (int t, bool v)
    {
        if (auto* prm = proc.apvts.getParameter (Params::targetID (unit, t))) prm->setValueNotifyingHost (v ? 1.f : 0.f);
    };
    targets[0]->getButton()->onClick = [this, prevKey, setTarget]
    {
        if (targets[0]->getButton()->getToggleState())
        {
            int mask = 0;
            for (int t = 1; t < Params::numFxTargets; ++t)
                if (targets[t]->getButton()->getToggleState()) mask |= 1 << t;
            proc.apvts.state.setProperty (prevKey, mask, nullptr);
            for (int t = 1; t < Params::numFxTargets; ++t) setTarget (t, false);
        }
        else
        {
            const int mask = (int) proc.apvts.state.getProperty (prevKey, 0);
            for (int t = 1; t < Params::numFxTargets; ++t) setTarget (t, (mask >> t) & 1);
        }
    };
    for (int t = 1; t < Params::numFxTargets; ++t)
        targets[t]->getButton()->onClick = [this, t, prevKey, setTarget]
        {
            if (targets[t]->getButton()->getToggleState() && targets[0]->getButton()->getToggleState())
            {
                proc.apvts.state.setProperty (prevKey, 0, nullptr);
                setTarget (0, false);
            }
        };
    seqBtn = std::make_unique<ParamControl> (p, Params::fxSeqID (u), "Seq", c);
    seqBtn->getButton()->setTooltip ("Step-gate this unit with its 16-step lane (rate: FX STEP in the top bar)");
    addAndMakeVisible (*seqBtn);
    static const char* const noName[] { "" };
    lane = std::make_unique<SeqGrid> (&p.fxSeqMask[u], 1, noName, p.uiFxStep, c, s);
    lane->labelW = 0;
    addAndMakeVisible (*lane);
}

//==============================================================================
XyPad::XyPad (MeltdeckProcessor& p, int u, juce::StringArray i, juce::StringArray l, juce::Colour c)
    : proc (p), unit (u), ids (std::move (i)), labels (std::move (l)), col (c)
{
    rclick::flag (*this);
    pressure::start();
    getProperties().set ("overlay", true);   // it lies over the unit's screen on purpose
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
    usePressure = (bool) proc.apvts.state.getProperty ("xyPress" + juce::String (unit), true);
}

XyPad::~XyPad() { stopTimer(); }

juce::RangedAudioParameter* XyPad::prm (int i) const { return i < ids.size() ? proc.apvts.getParameter (ids[i]) : nullptr; }
void XyPad::refresh()
{
    // a MIDI controller (or automation) moved the knobs: move the dot
    juce::uint64 k = 1469598103934665603ull;
    for (int i = 0; i < 3; ++i) if (auto* p = prm (i)) k = (k ^ (juce::uint64) (p->getValue() * 4096.f)) * 1099511628211ull;
    if (k != drawnKey && isShowing()) { drawnKey = k; repaint(); }
}

bool XyPad::latch() const { return (bool) proc.apvts.state.getProperty ("xyLatch" + juce::String (unit), false); }

void XyPad::setFrom (juce::Point<float> pt, float pres)
{
    auto r = getLocalBounds().toFloat().reduced (3.f);
    const float x = juce::jlimit (0.f, 1.f, (pt.x - r.getX()) / juce::jmax (1.f, r.getWidth()));
    const float y = juce::jlimit (0.f, 1.f, 1.f - (pt.y - r.getY()) / juce::jmax (1.f, r.getHeight()));
    if (auto* p = prm (1)) p->setValueNotifyingHost (x);
    if (auto* p = prm (2)) p->setValueNotifyingHost (y);
    if (pres >= 0.f && usePressure)
    {
        zNow = pres;
        // pressure takes the 3rd knob from where it was up to full
        if (auto* p = prm (3)) p->setValueNotifyingHost (prev[3] + (1.f - prev[3]) * pres);
    }
    for (int k = trailN < 12 ? trailN++ : 11; k > 0; --k) trail[k] = trail[k - 1];
    trail[0] = { x, y };
    repaint();
}

void XyPad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showMenu(); return; }
    if (proc.learnMode.load())
    {
        // MIDI: learn the X knob, then (when it is learned) the Y knob
        learnStep = 1;
        learnSeen = proc.lastLearnedTarget.load();
        proc.setLearnTarget (proc.targetForParam (ids[1]));
        startTimerHz (15);
        repaint();
        return;
    }
    holding = true;
    for (int i = 0; i < 4; ++i)
        if (auto* p = prm (i)) { prev[i] = p->getValue(); if (i > 0) p->beginChangeGesture(); }
    turnedOn = false;
    if (auto* on = prm (0); on != nullptr && on->getValue() < 0.5f) { on->setValueNotifyingHost (1.f); turnedOn = true; }
    downMs = juce::Time::getMillisecondCounterHiRes();
    pressAtDown = pressure::lastChangeMs();
    trailN = 0;
    zNow = 0.f;
    setFrom (e.position, e.isPressureValid() ? e.pressure : -1.f);
    startTimerHz (60);
}

void XyPad::mouseDrag (const juce::MouseEvent& e)
{
    if (! holding) return;
    setFrom (e.position, e.isPressureValid() ? e.pressure : -1.f);
}

void XyPad::mouseUp (const juce::MouseEvent&)
{
    if (! holding) return;
    holding = false;
    stopTimer();
    if (! latch())
    {
        // let go: the knobs and the on switch go back to where they were
        for (int i = 1; i < 4; ++i) if (auto* p = prm (i)) p->setValueNotifyingHost (prev[i]);
        if (turnedOn) if (auto* on = prm (0)) on->setValueNotifyingHost (0.f);
    }
    for (int i = 1; i < 4; ++i) if (auto* p = prm (i)) p->endChangeGesture();
    trailN = 0;
    zNow = 0.f;
    repaint();
}

void XyPad::timerCallback()
{
    if (learnStep > 0)
    {
        const int ll = proc.lastLearnedTarget.load();
        if (! proc.learnMode.load()) { learnStep = 0; stopTimer(); repaint(); return; }
        if (ll != learnSeen)
        {
            learnSeen = ll;
            if (learnStep == 1) { learnStep = 2; proc.setLearnTarget (proc.targetForParam (ids[2])); }
            else { learnStep = 0; stopTimer(); }
            repaint();
        }
        return;
    }
    if (! holding) { stopTimer(); return; }
    // the trackpad's pressure while the finger stays still (JUCE only sends it with a move)
    if (usePressure && pressure::lastChangeMs() > pressAtDown && pressure::now() >= 0.f)
    {
        const float pz = pressure::now();
        if (std::abs (pz - zNow) > 0.004f)
        {
            zNow = pz;
            if (auto* p = prm (3)) p->setValueNotifyingHost (prev[3] + (1.f - prev[3]) * pz);
            repaint();
        }
    }
}

void XyPad::showMenu()
{
    juce::PopupMenu m;
    const auto n = [this] (int i) { return i < labels.size() ? labels[i] : juce::String(); };
    m.addSectionHeader ("XY PAD  " + n (0).toUpperCase());
    m.addItem (1, "Latch: keep the values when you let go", true, latch());
    m.addItem (2, "Pressure (Force Touch trackpad) moves " + n (3), true, usePressure);
    m.addSeparator();
    m.addItem (3, "MIDI: learn X (" + n (1) + ") then Y (" + n (2) + ")");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                     [safe = juce::Component::SafePointer<XyPad> (this)] (int res)
                     {
                         if (safe == nullptr || res <= 0) return;
                         auto& st = safe->proc.apvts.state;
                         const auto u = juce::String (safe->unit);
                         if (res == 1) st.setProperty ("xyLatch" + u, ! safe->latch(), nullptr);
                         else if (res == 2) { safe->usePressure = ! safe->usePressure; st.setProperty ("xyPress" + u, safe->usePressure, nullptr); }
                         else if (res == 3)
                         {
                             safe->proc.learnMode = true;
                             safe->learnStep = 1;
                             safe->learnSeen = safe->proc.lastLearnedTarget.load();
                             safe->proc.setLearnTarget (safe->proc.targetForParam (safe->ids[1]));
                             safe->startTimerHz (15);
                         }
                         safe->repaint();
                     });
}

void XyPad::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.f);
    g.setColour (ck::screen.withAlpha (holding ? 0.25f : 0.45f));   // a veil over the visual, so the dot and names read
    g.fillRect (r);
    const float x = prm (1) != nullptr ? prm (1)->getValue() : 0.5f, y = prm (2) != nullptr ? prm (2)->getValue() : 0.5f;
    const bool on = prm (0) != nullptr && prm (0)->getValue() > 0.5f;
    const auto pt = juce::Point<float> (r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight());
    // a faint grid (quarters) so the pad reads as a surface you can touch
    g.setColour (col.withAlpha (0.10f));
    for (int k = 1; k < 4; ++k)
    {
        g.drawVerticalLine ((int) (r.getX() + r.getWidth() * k / 4.f), r.getY(), r.getBottom());
        g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * k / 4.f), r.getX(), r.getRight());
    }
    // the trail while held
    for (int k = trailN - 1; k > 0; --k)
    {
        const auto a = juce::Point<float> (r.getX() + trail[k].x * r.getWidth(), r.getBottom() - trail[k].y * r.getHeight());
        const auto b = juce::Point<float> (r.getX() + trail[k - 1].x * r.getWidth(), r.getBottom() - trail[k - 1].y * r.getHeight());
        g.setColour (col.withAlpha (0.5f * (1.f - k / 12.f)));
        g.drawLine ({ a, b }, 2.f);
    }
    // the dot: the knobs' values now (a MIDI controller moves it too); the ring grows with pressure
    const float d = holding ? 9.f : 6.f;
    if (holding && zNow > 0.01f) { g.setColour (col.withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (d + 22.f * zNow, d + 22.f * zNow).withCentre (pt)); }
    g.setColour (holding ? col.brighter (0.5f) : (on ? col : col.withAlpha (0.55f)));
    g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (pt));
    if (holding) { g.setColour (col.withAlpha (0.6f)); g.drawEllipse (juce::Rectangle<float> (d + 6.f, d + 6.f).withCentre (pt), 1.2f); }
    // axis names: X along the bottom, Y up the left
    g.setFont (ck::mono (8.5f));
    g.setColour (ck::stencil.withAlpha (0.8f));
    const auto n = [this] (int i) { return i < labels.size() ? labels[i].toUpperCase() : juce::String(); };
    fitText (g, n (1) + " >", r.removeFromBottom (11.f).reduced (3.f, 0.f), juce::Justification::centredRight);
    {
        juce::Graphics::ScopedSaveState ss (g);
        auto lr = getLocalBounds().toFloat().reduced (3.f);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, lr.getX() + 6.f, lr.getY() + 6.f));
        fitText (g, n (2) + " >", juce::Rectangle<float> (lr.getX() + 6.f - lr.getHeight() + 12.f, lr.getY(), lr.getHeight() - 12.f, 11.f), juce::Justification::centredRight);
    }
    auto top = getLocalBounds().toFloat().reduced (5.f, 3.f).removeFromTop (11.f);
    if (learnStep > 0) { g.setColour (ck::lime); fitText (g, learnStep == 1 ? "MIDI: MOVE X" : "MIDI: MOVE Y", top, juce::Justification::centredRight); }
    else if (latch()) { g.setColour (col); fitText (g, "LATCH", top, juce::Justification::centredRight); }
    else if (! holding) { g.setColour (ck::stencil.withAlpha (0.55f)); fitText (g, "HOLD", top, juce::Justification::centredRight); }
}

void FxUnit::refresh()
{
    vis.setLook (getLook());
    xy.refresh();
    const bool sq = proc.apvts.getRawParameterValue (Params::fxSeqID (unit))->load() > 0.5f;
    lane->setAlpha (sq ? 1.f : 0.35f);
    lane->repaint();
    // while M is on the deck targets don't apply (they come back when M goes off): show them greyed
    const bool master = proc.apvts.getRawParameterValue (Params::targetID (unit, 0))->load() > 0.5f;
    for (int t = 1; t < targets.size(); ++t) targets[t]->setAlpha (master ? 0.35f : 1.f);
}

// The drawer's pull tab: a small grip with an arrow (down = tuck away, up = pull out)
static void drawPullTab (juce::Graphics& g, juce::Rectangle<float> t, juce::Colour c, bool open, bool hot)
{
    if (t.isEmpty()) return;
    g.setColour (ck::inkC.withAlpha (hot ? 0.95f : 0.7f));
    g.fillRoundedRectangle (t, 4.f);
    g.setColour (c.withAlpha (hot ? 0.95f : 0.55f));
    g.drawRoundedRectangle (t.reduced (0.5f), 4.f, 1.f);
    juce::Path a;
    const auto ctr = t.getCentre();
    const float w = juce::jmin (t.getWidth(), t.getHeight()) * 0.22f;
    if (open) a.addTriangle (ctr.x - w, ctr.y - w * 0.5f, ctr.x + w, ctr.y - w * 0.5f, ctr.x, ctr.y + w * 0.6f);
    else      a.addTriangle (ctr.x - w, ctr.y + w * 0.5f, ctr.x + w, ctr.y + w * 0.5f, ctr.x, ctr.y - w * 0.6f);
    g.fillPath (a);
}

// A closed drawer in the tall row: a narrow spine. Pickwhip on top, the name running up the spine, an on lamp at the
// bottom (click it to switch the effect on / off), the rest of the spine pulls the drawer out.
static void drawSpine (juce::Graphics& g, juce::Rectangle<float> body, const juce::String& name, juce::Colour c, bool on,
                       juce::Rectangle<float> lamp, bool hot)
{
    auto txt = body.withTrimmedTop (30.f).withTrimmedBottom (lamp.getHeight() + 10.f);
    g.saveState();
    g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, txt.getCentreX(), txt.getCentreY()));
    const auto rt = juce::Rectangle<float> (txt.getHeight(), txt.getWidth()).withCentre (txt.getCentre());
    g.setFont (ck::mono (11.f));
    g.setColour (on ? c.brighter (0.3f) : (hot ? ck::phos : ck::stencil));
    g.drawFittedText (name.toUpperCase(), rt.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    g.restoreState();
    g.setColour (on ? c : ck::inkC);
    g.fillEllipse (lamp);
    g.setColour (on ? c.brighter (0.6f) : c.withAlpha (0.4f));
    g.drawEllipse (lamp, 1.2f);
    if (on) { g.setColour (c.withAlpha (0.25f)); g.fillEllipse (lamp.expanded (3.f)); }
}

static void toggleParam (MeltdeckProcessor& proc, const juce::String& id)
{
    if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.f : 1.f);
}

void FxUnit::setDrawerOpen (bool o)
{
    if (o == drawerOpen) return;
    drawerOpen = o;
    for (int i = 1; i < controls.size(); ++i) controls[i]->setVisible (o);
    for (auto* t : targets) t->setVisible (o);
    xy.setVisible (o);
    seqBtn->setVisible (o);
    lane->setVisible (o);
    for (int i = 1; i < controls.size(); ++i) controls[i]->setLabelSize (o ? 11.f : 9.f);
    resized();
    repaint();
}

void FxUnit::mouseMove (const juce::MouseEvent& e)
{
    const bool hot = drawerOpen ? pullTab.contains (e.position) : true;
    setMouseCursor (hot ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint (pullTab.getSmallestIntegerContainer().expanded (2));
}

void FxUnit::mouseUp (const juce::MouseEvent& e)
{
    if (proc.learnMode.load() || e.mouseWasDraggedSinceMouseDown()) return;
    if (spine() && onLamp.expanded (4.f).contains (e.position)) { toggleParam (proc, controls[0]->pid); repaint(); return; }
    if ((! drawerOpen || pullTab.contains (e.position)) && onPull) onPull();
}

void FxUnit::paintOverChildren (juce::Graphics& g)
{
    if (spine())
    {
        const bool on = proc.apvts.getRawParameterValue (controls[0]->pid)->load() > 0.5f;
        drawSpine (g, body(), controls[0]->getButton() != nullptr ? controls[0]->getButton()->getButtonText() : juce::String(), accent, on, onLamp, isMouseOver (true));
        return;
    }
    const bool hot = isMouseOver (true) && (! drawerOpen || pullTab.contains (getMouseXYRelative().toFloat()));
    drawPullTab (g, pullTab, accent, drawerOpen, hot);
    if (drawerOpen || lampArea.isEmpty()) return;
    // closed: where the effect runs, as lamps (M = master, 1-4 = decks)
    const float d = juce::jmin (9.f, lampArea.getHeight() - 1.f, lampArea.getWidth() / 5.f - 2.f);
    for (int t = 0; t < Params::numFxTargets; ++t)
    {
        const bool lit = proc.apvts.getRawParameterValue (Params::targetID (unit, t))->load() > 0.5f;
        const juce::Colour c = t == 0 ? fxCol : deckCol[t - 1];
        const juce::Rectangle<float> dot (lampArea.getX() + t * (d + 3.f), lampArea.getCentreY() - d * 0.5f, d, d);
        g.setColour (lit ? c : ck::inkC);
        g.fillEllipse (dot);
        g.setColour (lit ? c.brighter (0.5f) : c.withAlpha (0.35f));
        g.drawEllipse (dot, 1.f);
    }
}

void FxUnit::resized()
{
    auto r = body().toNearestInt().reduced (12, 8);
    xy.setVisible (drawerOpen && ! spine());
    if (spine())
    {
        auto sp = body().toNearestInt().reduced (4, 6);
        controls[0]->setVisible (false);
        vis.setBounds ({});
        lampArea = pullTab = {};
        outJack.setBounds (sp.removeFromTop (22).withSizeKeepingCentre (20, 20));
        onLamp = sp.removeFromBottom (16).withSizeKeepingCentre (14, 14).toFloat();
        return;
    }
    controls[0]->setVisible (true);
    onLamp = {};
    if (! drawerOpen)
    {
        // the closed front: [on key with the name] [where it runs] [pickwhip] [pull tab]
        auto head = r.removeFromTop (juce::jmin (26, r.getHeight()));
        pullTab = head.removeFromRight (22).toFloat().reduced (1.f, 2.f);
        head.removeFromRight (3);
        outJack.setBounds (head.removeFromRight (20));
        head.removeFromRight (4);
        lampArea = head.getWidth() > 120 ? head.removeFromRight (5 * 12).toFloat() : juce::Rectangle<float>();
        if (! lampArea.isEmpty()) head.removeFromRight (4);
        controls[0]->setBounds (head);
        if (lampArea.isEmpty() && r.getHeight() >= 12)   // narrow front with room below: lamps under the name
            lampArea = r.removeFromTop (12).withSizeKeepingCentre (5 * 12, 12).toFloat();
        // tall row (another drawer is out): the unit's live screen fills the front
        r.removeFromTop (6);
        vis.setBounds (r.getHeight() >= 36 ? r.withTrimmedBottom (10) : juce::Rectangle<int>());
        return;
    }
    lampArea = {};
    // lay out at the full open width: while the drawer slides out, the rack is revealed from the left
    r.setWidth (juce::jmin (1000, juce::jmax (r.getWidth(), openW - (getWidth() - r.getWidth()))));   // a rack, not a stretched row
    // open: a wide, readable rack. Head: [on key] [M 1 2 3 4] ... [SEQ] [pickwhip] [pull tab]; the XY PAD (the unit's
    // screen) is a tall column at the right
    auto padCol = r.removeFromRight (juce::jlimit (120, 240, r.getWidth() / 4));
    r.removeFromRight (10);
    auto head = r.removeFromTop (24);
    pullTab = head.removeFromRight (24).toFloat().reduced (1.f, 1.f);
    head.removeFromRight (4);
    outJack.setBounds (head.removeFromRight (22));
    head.removeFromRight (4);
    seqBtn->setBounds (head.removeFromRight (52).reduced (1, 0));
    head.removeFromRight (8);
    controls[0]->setBounds (head.removeFromLeft (juce::jmin (150, head.getWidth() / 2)));
    head.removeFromLeft (10);
    const int tw = juce::jmin (32, head.getWidth() / Params::numFxTargets);
    for (auto* t : targets) t->setBounds (head.removeFromLeft (tw).reduced (1, 1));
    r.removeFromTop (6);
    auto laneRow = r.removeFromBottom (13);
    lane->setBounds (laneRow);
    r.removeFromBottom (4);
    vis.setBounds (padCol);
    xy.setBounds (padCol);
    const int w = r.getWidth() / juce::jmax (1, controls.size() - 1);
    for (int i = 1; i < controls.size(); ++i) controls[i]->setBounds (r.removeFromLeft (w).reduced (3, 0));
}

//==============================================================================
void SeqGrid::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float lh = r.getHeight() / (float) lanes;
    const float cw = (r.getWidth() - (float) labelW) / (float) Params::numSteps;
    const int playing = step.load();
    const bool light = skin.lightUi();
    for (int ln = 0; ln < lanes; ++ln)
    {
        const float y = r.getY() + ln * lh;
        if (labelW > 0)
        {
            g.setColour (light ? juce::Colour (0xff5b5248) : dim);
            g.setFont (bold (juce::jmin (10.f, lh * 0.62f)));
            fitText (g, names[ln], juce::Rectangle<float> (r.getX(), y, (float) labelW - 4.f, lh), juce::Justification::centredRight);
        }
        const uint32_t m = masks[ln].load();
        for (int st = 0; st < Params::numSteps; ++st)
        {
            auto cell = juce::Rectangle<float> (r.getX() + labelW + st * cw, y, cw, lh).reduced (1.f, lh > 12.f ? 1.5f : 1.f);
            const bool on = ((m >> st) & 1u) != 0u;
            const bool beatStart = st % 4 == 0;
            juce::Colour off = light ? juce::Colour (0xffe9e1d3) : (beatStart ? juce::Colour (0xff2e323b) : juce::Colour (0xff23262d));
            if (skin.skin == cockpit) { drawCockpitStep (g, cell, on, col, beatStart, st == playing); continue; }
            g.setColour (on ? col : off);
            g.fillRoundedRectangle (cell, 2.5f);
            if (on)
            {
                // a little gloss so lit steps read as physical pads
                g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.35f), cell.getX(), cell.getY(),
                                                         juce::Colours::transparentWhite, cell.getX(), cell.getCentreY(), false));
                g.fillRoundedRectangle (cell.withHeight (cell.getHeight() * 0.55f), 2.5f);
            }
            if (st == playing)
            {
                g.setColour ((on ? juce::Colours::white : col).withAlpha (on ? 0.85f : 0.5f));
                g.drawRoundedRectangle (cell.expanded (0.5f), 2.5f, 1.4f);
            }
        }
    }
}

bool SeqGrid::cellAt (juce::Point<float> p, int& ln, int& st) const
{
    const float lh = (float) getHeight() / (float) lanes;
    const float cw = ((float) getWidth() - (float) labelW) / (float) Params::numSteps;
    ln = juce::jlimit (0, lanes - 1, (int) (p.y / lh));
    if (p.x < labelW) { st = -1; return true; }
    st = juce::jlimit (0, Params::numSteps - 1, (int) ((p.x - labelW) / cw));
    return true;
}

void SeqGrid::mouseDown (const juce::MouseEvent& e)
{
    int ln, st;
    if (! cellAt (e.position, ln, st)) return;
    if (st < 0) { masks[ln].store (0); repaint(); return; }   // click a lane name to clear it
    const uint32_t m = masks[ln].load();
    paintValue = ((m >> st) & 1u) == 0u;
    dragLane = ln;
    masks[ln].store (paintValue ? (m | (1u << st)) : (m & ~(1u << st)));
    repaint();
}

void SeqGrid::mouseDrag (const juce::MouseEvent& e)
{
    int ln, st;
    if (dragLane < 0 || ! cellAt (e.position, ln, st) || st < 0) return;
    const uint32_t m = masks[dragLane].load();
    masks[dragLane].store (paintValue ? (m | (1u << st)) : (m & ~(1u << st)));
    repaint();
}

//==============================================================================
SeqStrip::SeqStrip (MeltdeckProcessor& p, int d, juce::Colour c, const SkinState& sk) : proc (p), deck (d), col (c), skin (sk)
{
    rclick::flag (*this);
    auto mk = [&] (const char* id, const char* label)
    {
        auto pc = std::make_unique<ParamControl> (p, Params::d (d, id), label, c);
        pc->setLabelVisible (false);
        addAndMakeVisible (*pc);
        return pc;
    };
    onBtn = mk ("seq", "Seq");
    lenBox = mk ("seqLen", "Length");
    rateBox = mk ("seqRate", "Step");
    recBtn = mk ("seqRec", "Rec");
    trackBtn = mk ("seqTrack", "Track");
    auto knob = [&] (const char* id, const char* label, const char* tip)
    {
        auto pc = std::make_unique<ParamControl> (p, Params::d (d, id), label, c);
        juce::ignoreUnused (tip);
        addAndMakeVisible (*pc);
        return pc;
    };
    rangeKnob = knob ("sliceRange", "Range", "How far from cue 1 (or the downbeat) slices are taken from");
    spaceKnob = knob ("sliceGrid", "Space", "How far apart slices are (and how often DICE places a hit)");
    fillKnob = knob ("seqFill", "Fill", "How many of the Space steps DICE fills");
    diceBtn.setTooltip ("Scatter slices from the Range over the pattern: a hit every Space (Fill = how many), mostly in place, some swapped");
    diceBtn.onClick = [this] { dice(); };
    addAndMakeVisible (diceBtn);
    onBtn->getButton()->setTooltip ("Sequencer on/off. It runs while the deck plays, on the master beat.");
    recBtn->getButton()->setColour (juce::TextButton::buttonOnColourId, rec);
    recBtn->getButton()->setTooltip ("Record pads: pads, keys and MIDI hits are written into the nearest step while the deck plays");
    trackBtn->getButton()->setTooltip ("Track under slices: off = a slice pattern replaces the track, on = it plays over it");
    laneBox.addItemList ({ "Slices", "Stutter", "Repeat", "Glitch", "Chop", "Rev", "Mash" }, 1);
    lane = (int) proc.apvts.state.getProperty ("seqLane" + juce::String (d), -1);
    laneBox.setSelectedId (lane + 2, juce::dontSendNotification);
    laneBox.onChange = [this]
    {
        lane = laneBox.getSelectedId() - 2;
        proc.apvts.state.setProperty ("seqLane" + juce::String (deck), lane, nullptr);
        resized();
        repaint();
    };
    laneBox.setTooltip ("Which lane the strip shows: Slices (each step plays a slice) or an effect lane");
    addAndMakeVisible (laneBox);
    clearBtn.setTooltip ("Clear this lane");
    clearBtn.onClick = [this]
    {
        auto& dk = proc.getDeck (deck);
        for (int st = 0; st < Params::maxSeqSteps; ++st)
        {
            if (lane < 0) dk.seqSlice[st].store (0);
            else dk.seqLit[lane][st].store (0);
        }
        repaint();
        if (onEdit) onEdit();
    };
    addAndMakeVisible (clearBtn);
}

void SeqStrip::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft (236);
    auto a = left.removeFromTop (left.getHeight() / 2).reduced (0, 1);
    auto b = left.reduced (0, 1);
    onBtn->setBounds (a.removeFromLeft (50).reduced (1, 0));
    laneBox.setBounds (a.removeFromLeft (96).reduced (1, 0));
    clearBtn.setBounds (a.removeFromLeft (40).reduced (1, 0));
    lenBox->setBounds (b.removeFromLeft (76).reduced (1, 0));
    rateBox->setBounds (b.removeFromLeft (56).reduced (1, 0));
    recBtn->setBounds (b.removeFromLeft (46).reduced (1, 0));
    trackBtn->setBounds (b.removeFromLeft (56).reduced (1, 0));
    // slice lane: where slices come from + DICE
    const bool sl = lane < 0;
    for (auto* c : { (juce::Component*) rangeKnob.get(), (juce::Component*) spaceKnob.get(), (juce::Component*) fillKnob.get(), (juce::Component*) &diceBtn })
        c->setVisible (sl);
    auto k = getLocalBounds().withX (296).withWidth (186);
    rangeKnob->setBounds (k.removeFromLeft (46));
    spaceKnob->setBounds (k.removeFromLeft (46));
    fillKnob->setBounds (k.removeFromLeft (46));
    diceBtn.setBounds (k.reduced (2, 8));
}

void SeqStrip::dice()
{
    auto& dk = proc.getDeck (deck);
    const int total = dk.seqSteps();
    const int rateIdx = (int) proc.apvts.getRawParameterValue (Params::d (deck, "seqRate"))->load();
    const double stepBeats = Params::seqRateBeats[juce::jlimit (0, 3, rateIdx)];
    const double space = proc.apvts.getRawParameterValue (Params::d (deck, "sliceGrid"))->load();
    const float fill = proc.apvts.getRawParameterValue (Params::d (deck, "seqFill"))->load();
    const int every = juce::jmax (1, juce::roundToInt (space / stepBeats));
    const int n = juce::jmax (1, sliceCount());
    juce::Random r;
    for (int st = 0; st < total; ++st)
    {
        int v = 0;
        if (st % every == 0 && (st == 0 || r.nextFloat() < fill))
        {
            // mostly the slice that sits at this spot (keeps the groove), sometimes any slice from the range
            v = r.nextFloat() < 0.6f ? brush (st) : 1 + r.nextInt (n);
            if (st == 0) v = 1;
        }
        dk.seqSlice[st].store ((int8_t) v);
    }
    if (auto* on = proc.apvts.getParameter (Params::d (deck, "seq")); on != nullptr && on->getValue() < 0.5f) on->setValueNotifyingHost (1.f);
    if (onEdit) onEdit();
    repaint();
}

juce::Rectangle<float> SeqStrip::barsArea() const
{
    return getLocalBounds().toFloat().withTrimmedLeft (gridLeft()).removeFromTop (10.f);
}

juce::Rectangle<float> SeqStrip::cellsArea() const
{
    return getLocalBounds().toFloat().withTrimmedLeft (gridLeft()).withTrimmedTop (13.f);
}

void SeqStrip::viewRange (int& first, int& count) const
{
    const int rateIdx = (int) proc.apvts.getRawParameterValue (Params::d (deck, "seqRate"))->load();
    const int perBar = juce::roundToInt (4.0 / Params::seqRateBeats[juce::jlimit (0, 3, rateIdx)]);
    const int total = proc.getDeck (deck).seqSteps();
    const int perPage = juce::jmin (total, perBar * juce::jmax (1, 32 / perBar));
    const int pages = (total + perPage - 1) / perPage;
    first = juce::jlimit (0, pages - 1, page) * perPage;
    count = juce::jmin (perPage, total - first);
}

int SeqStrip::sliceCount() const
{
    return juce::jmax (1, proc.getDeck (deck).sliceCount());
}

int SeqStrip::brush (int step) const
{
    const int n = sliceCount();
    if (! autoBrush)
    {
        const int h = proc.getDeck (deck).uiHitSlice.load();
        return h >= 0 ? h % n + 1 : 1;
    }
    // AUTO: the slice that starts at this step's spot (Space apart from cue 1), so placing steps keeps the groove
    const int rateIdx = (int) proc.apvts.getRawParameterValue (Params::d (deck, "seqRate"))->load();
    const double stepBeats = Params::seqRateBeats[juce::jlimit (0, 3, rateIdx)];
    const double space = juce::jmax (1.0 / 64.0, (double) proc.apvts.getRawParameterValue (Params::d (deck, "sliceGrid"))->load());
    return (int) std::floor (step * stepBeats / space + 1.0e-6) % n + 1;
}

int SeqStrip::getStep (int st) const
{
    auto& dk = proc.getDeck (deck);
    return lane < 0 ? (int) dk.seqSlice[st].load() : (int) dk.seqLit[lane][st].load();
}

void SeqStrip::setStep (int st, int v)
{
    auto& dk = proc.getDeck (deck);
    if (lane < 0) dk.seqSlice[st].store ((int8_t) juce::jlimit (0, Params::maxSlices, v));
    else dk.seqLit[lane][st].store ((uint8_t) (v != 0 ? 1 : 0));
    // placing a step switches the sequencer on, so what you draw is what you hear
    if (v != 0)
        if (auto* on = proc.apvts.getParameter (Params::d (deck, "seq")); on != nullptr && on->getValue() < 0.5f)
            on->setValueNotifyingHost (1.f);
    if (onEdit) onEdit();
}

int SeqStrip::stepAt (juce::Point<float> pt) const
{
    auto r = cellsArea();
    if (! r.contains (pt)) return -1;
    int first, count;
    viewRange (first, count);
    return first + juce::jlimit (0, count - 1, (int) ((pt.x - r.getX()) / r.getWidth() * count));
}

void SeqStrip::tick()
{
    // hitting a pad picks it as the brush; click the PAD readout to go back to AUTO
    const int hc = proc.getDeck (deck).uiHitCount.load();
    if (lastHitCount >= 0 && hc != lastHitCount && lane < 0) autoBrush = false;
    lastHitCount = hc;
    const int playing = proc.getDeck (deck).uiSeqStep.load();
    if (playing >= 0 && juce::Time::getMillisecondCounter() > manualUntil)
    {
        int first, count;
        viewRange (first, count);
        if (playing < first || playing >= first + count)
        {
            const int keep = page; page = 0;
            int f0, c0; viewRange (f0, c0);   // full page size
            page = keep;
            page = playing / juce::jmax (1, c0);
        }
    }
    repaint();
}

void SeqStrip::paint (juce::Graphics& g)
{
    auto& dk = proc.getDeck (deck);
    const bool light = skin.lightUi();
    const bool on = proc.apvts.getRawParameterValue (Params::d (deck, "seq"))->load() > 0.5f;
    const int playing = dk.uiSeqStep.load();
    const int total = dk.seqSteps();
    const int rateIdx = (int) proc.apvts.getRawParameterValue (Params::d (deck, "seqRate"))->load();
    const int perBar = juce::roundToInt (4.0 / Params::seqRateBeats[juce::jlimit (0, 3, rateIdx)]);
    const int perBeat = juce::jmax (1, perBar / 4);
    const int nBars = juce::jmax (1, total / perBar);
    int first, count;
    viewRange (first, count);

    // brush readout (slices): the slice a click places
    if (lane < 0)
    {
        auto br = juce::Rectangle<float> (238.f, 1.f, 54.f, getHeight() * 0.5f - 2.f);
        g.setColour (light ? juce::Colour (0xff5b5248) : dim);
        g.setFont (bold (9.f));
        fitText (g, autoBrush ? juce::String ("AUTO") : "PAD " + juce::String (brush (0)), br, juce::Justification::centred);
    }

    // whole pattern: one cell per bar, filled where this lane has steps
    auto ba = barsArea();
    const float bw = ba.getWidth() / nBars;
    for (int b = 0; b < nBars; ++b)
    {
        bool any = false;
        for (int st = b * perBar; st < (b + 1) * perBar && ! any; ++st) any = getStep (st) != 0;
        auto cell = juce::Rectangle<float> (ba.getX() + b * bw, ba.getY(), bw, ba.getHeight()).reduced (nBars > 16 ? 0.5f : 1.f, 1.f);
        g.setColour (any ? col.withAlpha (on ? 0.8f : 0.4f) : (light ? juce::Colour (0xffe9e1d3) : juce::Colour (0xff23262d)));
        g.fillRect (cell);
        const bool inView = b * perBar >= first && b * perBar < first + count;
        if (inView) { g.setColour (light ? juce::Colour (0xff2b2622) : juce::Colours::white.withAlpha (0.7f)); g.drawRect (cell.expanded (0.5f), 1.f); }
        if (playing >= b * perBar && playing < (b + 1) * perBar)
        {
            g.setColour (juce::Colours::white);
            const float fx = cell.getX() + cell.getWidth() * (float) (playing - b * perBar) / perBar;
            g.fillRect (fx, cell.getY(), juce::jmax (1.5f, cell.getWidth() / perBar), cell.getHeight());
        }
    }

    // the page being edited
    auto ca = cellsArea();
    const float cw = ca.getWidth() / juce::jmax (1, count);
    for (int k = 0; k < count; ++k)
    {
        const int st = first + k;
        const int v = getStep (st);
        auto cell = juce::Rectangle<float> (ca.getX() + k * cw, ca.getY(), cw, ca.getHeight()).reduced (cw > 14.f ? 1.5f : 0.75f, 1.f);
        const bool beatStart = (st % perBeat) == 0, barStart = (st % perBar) == 0;
        juce::Colour off = light ? (beatStart ? juce::Colour (0xffded4c3) : juce::Colour (0xffe9e1d3))
                                 : (beatStart ? juce::Colour (0xff3a3f4a) : juce::Colour (0xff2a2e36));
        if (skin.skin == cockpit)
        {
            drawCockpitStep (g, cell, v != 0, col.withAlpha (on ? 1.f : 0.5f), barStart || beatStart, false);
            if (v != 0 && lane < 0)
            {
                g.setColour (ink);
                g.setFont (ck::mono (juce::jlimit (8.f, 13.f, cw * 0.55f)));
                fitText (g, juce::String (v), cell, juce::Justification::centred);
            }
        }
        else
        {
        g.setColour (v != 0 ? col.withAlpha (on ? 1.f : 0.5f) : off);
        g.fillRoundedRectangle (cell, 2.5f);
        if (v == 0) { g.setColour (juce::Colours::black.withAlpha (light ? 0.12f : 0.45f)); g.drawRoundedRectangle (cell, 2.5f, 1.f); }
        if (v != 0)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.35f), cell.getX(), cell.getY(),
                                                     juce::Colours::transparentWhite, cell.getX(), cell.getCentreY(), false));
            g.fillRoundedRectangle (cell.withHeight (cell.getHeight() * 0.5f), 2.5f);
            if (lane < 0)
            {
                g.setColour (ink);
                g.setFont (bold (juce::jlimit (8.f, 13.f, cw * 0.55f)));
                fitText (g, juce::String (v), cell, juce::Justification::centred);
            }
        }
        }
        if (barStart && k > 0)
        {
            g.setColour (light ? juce::Colour (0xff8a7f70) : juce::Colours::white.withAlpha (0.35f));
            g.fillRect (cell.getX() - (cw > 14.f ? 2.f : 1.f), ca.getY(), 1.f, ca.getHeight());
        }
        if (st == playing && skin.skin == cockpit)
        {
            g.setColour (v != 0 ? ck::paper : col);
            ck::brackets (g, cell.expanded (1.5f), juce::jmin (5.f, cell.getWidth() * 0.35f), 1.5f);
        }
        else if (st == playing)
        {
            g.setColour ((v != 0 ? juce::Colours::white : col).withAlpha (v != 0 ? 0.9f : 0.6f));
            g.drawRoundedRectangle (cell.expanded (0.5f), 2.5f, 1.5f);
        }
    }
    // bar number of the page
    g.setColour (light ? juce::Colour (0xff5b5248) : dim);
    g.setFont (bold (9.f));
    fitText (g, "BAR " + juce::String (first / perBar + 1) + (count > perBar ? "-" + juce::String ((first + count - 1) / perBar + 1) : juce::String())
                    + " / " + juce::String (nBars),
                juce::Rectangle<float> (238.f, getHeight() * 0.5f, 54.f, getHeight() * 0.5f), juce::Justification::centred);
    juce::ignoreUnused (lane);
}

void SeqStrip::mouseDown (const juce::MouseEvent& e)
{
    dragMode = 0;
    if (e.mods.isPopupMenu())
    {
        // right-click: the step's menu (it does not set or clear a step by itself); elsewhere the deck menu
        const int st = barsArea().contains (e.position) ? -1 : stepAt (e.position);
        if (st < 0) { RightClickGuard::toParent (*this, e); return; }
        juce::PopupMenu m;
        m.addSectionHeader ("STEP " + juce::String (st + 1));
        m.addItem (1, "Clear this step (or Alt-click)", getStep (st) != 0);
        juce::Component::SafePointer<SeqStrip> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, st] (int res)
        {
            if (safe != nullptr && res == 1) { safe->setStep (st, 0); safe->repaint(); }
        });
        return;
    }
    if (lane < 0 && juce::Rectangle<float> (238.f, 0.f, 54.f, getHeight() * 0.5f).contains (e.position)) { autoBrush = ! autoBrush; repaint(); return; }
    if (barsArea().contains (e.position))
    {
        // pick a bar to edit (the strip stops following the playhead for a few seconds)
        const int rateIdx = (int) proc.apvts.getRawParameterValue (Params::d (deck, "seqRate"))->load();
        const int perBar = juce::roundToInt (4.0 / Params::seqRateBeats[juce::jlimit (0, 3, rateIdx)]);
        const int nBars = juce::jmax (1, proc.getDeck (deck).seqSteps() / perBar);
        auto ba = barsArea();
        const int bar = juce::jlimit (0, nBars - 1, (int) ((e.position.x - ba.getX()) / ba.getWidth() * nBars));
        int keep = page, f0, c0; page = 0; viewRange (f0, c0); page = keep;
        page = bar * perBar / juce::jmax (1, c0);
        manualUntil = juce::Time::getMillisecondCounter() + 8000;
        repaint();
        return;
    }
    const int st = stepAt (e.position);
    if (st < 0) return;
    manualUntil = juce::Time::getMillisecondCounter() + 4000;
    dragStep = st;
    const int v = getStep (st);
    if (e.mods.isAltDown()) { setStep (st, 0); dragMode = 2; }
    else if (v == 0) { setStep (st, lane < 0 ? brush (st) : 1); dragMode = 1; }
    else if (lane < 0) { dragMode = 3; dragStartVal = v; dragY0 = e.position.y; }   // drag up/down: change slice; click: clear
    else { setStep (st, 0); dragMode = 2; }
    repaint();
}

void SeqStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == 3)
    {
        const int n = sliceCount();
        const int v = juce::jlimit (1, n, dragStartVal + (int) std::round ((dragY0 - e.position.y) / 6.f));
        if (v != getStep (dragStep)) { setStep (dragStep, v); repaint(); }
        return;
    }
    const int st = stepAt (e.position);
    if (st < 0 || dragMode == 0) return;
    if (dragMode == 1 && getStep (st) == 0) setStep (st, lane < 0 ? brush (st) : 1);
    if (dragMode == 2 && getStep (st) != 0) setStep (st, 0);
    repaint();
}

void SeqStrip::mouseUp (const juce::MouseEvent& e)
{
    if (dragMode == 3 && ! e.mouseWasDraggedSinceMouseDown()) setStep (dragStep, 0);   // a plain click clears it
    dragMode = 0;
    repaint();
}

void SeqStrip::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int st = stepAt (e.position);
    if (st < 0 || lane >= 0 || getStep (st) == 0) return;
    const int v = juce::jlimit (1, sliceCount(), getStep (st) + (w.deltaY > 0 ? 1 : -1));
    setStep (st, v);
    repaint();
}

//==============================================================================
void DeckLaneGrid::paint (juce::Graphics& g)
{
    auto& dk = proc.getDeck (deck);
    auto r = getLocalBounds().toFloat();
    int first, count;
    strip.viewRange (first, count);
    const float lh = r.getHeight() / (float) Params::numLanes;
    const float cw = (r.getWidth() - (float) labelW) / (float) juce::jmax (1, count);
    const int playing = dk.uiSeqStep.load();
    const bool light = skin.lightUi();
    const int rateIdx = (int) proc.apvts.getRawParameterValue (Params::d (deck, "seqRate"))->load();
    const int perBeat = juce::jmax (1, juce::roundToInt (1.0 / Params::seqRateBeats[juce::jlimit (0, 3, rateIdx)]));
    for (int ln = 0; ln < Params::numLanes; ++ln)
    {
        const float y = r.getY() + ln * lh;
        g.setColour (light ? juce::Colour (0xff5b5248) : (ln == strip.lane ? col : dim));
        g.setFont (bold (juce::jmin (10.f, lh * 0.62f)));
        fitText (g, Params::laneNames[ln], juce::Rectangle<float> (r.getX(), y, (float) labelW - 4.f, lh), juce::Justification::centredRight);
        for (int k = 0; k < count; ++k)
        {
            const int st = first + k;
            auto cell = juce::Rectangle<float> (r.getX() + labelW + k * cw, y, cw, lh).reduced (cw > 10.f ? 1.f : 0.5f, lh > 12.f ? 1.5f : 1.f);
            const bool on = dk.seqLit[ln][st].load() != 0;
            const bool beatStart = st % perBeat == 0;
            juce::Colour off = light ? juce::Colour (0xffe9e1d3) : (beatStart ? juce::Colour (0xff2e323b) : juce::Colour (0xff23262d));
            if (skin.skin == cockpit) { drawCockpitStep (g, cell, on, col, beatStart, st == playing); continue; }
            g.setColour (on ? col : off);
            g.fillRoundedRectangle (cell, 2.f);
            if (st == playing)
            {
                g.setColour ((on ? juce::Colours::white : col).withAlpha (on ? 0.85f : 0.5f));
                g.drawRoundedRectangle (cell.expanded (0.5f), 2.f, 1.2f);
            }
        }
    }
}

bool DeckLaneGrid::cellAt (juce::Point<float> p, int& ln, int& st) const
{
    int first, count;
    strip.viewRange (first, count);
    const float lh = (float) getHeight() / (float) Params::numLanes;
    const float cw = ((float) getWidth() - (float) labelW) / (float) juce::jmax (1, count);
    ln = juce::jlimit (0, (int) Params::numLanes - 1, (int) (p.y / lh));
    if (p.x < labelW) { st = -1; return true; }
    st = first + juce::jlimit (0, count - 1, (int) ((p.x - labelW) / cw));
    return true;
}

void DeckLaneGrid::mouseDown (const juce::MouseEvent& e)
{
    auto& dk = proc.getDeck (deck);
    int ln, st;
    if (! cellAt (e.position, ln, st)) return;
    if (st < 0) { for (auto& v : dk.seqLit[ln]) v.store (0); repaint(); strip.repaint(); return; }   // lane name: clear it
    paintValue = dk.seqLit[ln][st].load() == 0;
    dragLane = ln;
    dk.seqLit[ln][st].store (paintValue ? 1 : 0);
    if (paintValue)
        if (auto* on = proc.apvts.getParameter (Params::d (deck, "seq")); on != nullptr && on->getValue() < 0.5f) on->setValueNotifyingHost (1.f);
    repaint(); strip.repaint();
}

void DeckLaneGrid::mouseDrag (const juce::MouseEvent& e)
{
    int ln, st;
    if (dragLane < 0 || ! cellAt (e.position, ln, st) || st < 0) return;
    proc.getDeck (deck).seqLit[dragLane][st].store (paintValue ? 1 : 0);
    repaint(); strip.repaint();
}

//==============================================================================
//==============================================================================
SquashUnit::SquashUnit (MeltdeckProcessor& p, const SkinState& s) : Plate (s, ck::lime, 333), proc (p)
{
    const char* ids[] { "mb_on", "mb_amt", "mb_low", "mb_mid", "mb_high", "mb_clip" };
    const char* lbl[] { "Squash", "Amount", "Low", "Mid", "High", "Clip" };
    const char* tips[] { "Squash: a 3-band compressor and clipper on the master, after everything else",
                         "Amount: how hard the bands are squashed. It lowers the threshold (dashed line on the screen) and raises the ratio. "
                         "When a band's level bar goes over the line, it is squashed (the glow from the top shows by how many dB).",
                         "Low band level, after squashing (below the left line on the screen; drag the line)", "Mid band level, after squashing (between the lines)",
                         "High band level, after squashing (above the right line on the screen; drag the line)",
                         "Soft clipper after the bands: drives into it for loudness and bite" };
    for (int i = 0; i < 6; ++i)
    {
        auto* pc = controls.add (new ParamControl (p, ids[i], lbl[i], ck::lime));
        addAndMakeVisible (pc);
        if (auto* b = pc->getButton()) b->setTooltip (tips[i]);
    }
}

void SquashUnit::setDrawerOpen (bool o)
{
    if (o == drawerOpen) return;
    drawerOpen = o;
    for (int i = 1; i < controls.size(); ++i) { controls[i]->setVisible (o); controls[i]->setLabelSize (o ? 11.f : 9.f); }
    resized();
    repaint();
}

void SquashUnit::resized()
{
    auto r = body().toNearestInt().reduced (12, 8);
    screen = {};
    if (spine())
    {
        auto sp = body().toNearestInt().reduced (4, 6);
        controls[0]->setVisible (false);
        pullTab = {};
        onLamp = sp.removeFromBottom (16).withSizeKeepingCentre (14, 14).toFloat();
        return;
    }
    controls[0]->setVisible (true);
    onLamp = {};
    if (! drawerOpen)
    {
        auto head = r.removeFromTop (juce::jmin (26, r.getHeight()));
        pullTab = head.removeFromRight (22).toFloat().reduced (1.f, 2.f);
        head.removeFromRight (4);
        controls[0]->setBounds (head);
        return;
    }
    r.setWidth (juce::jmin (760, juce::jmax (r.getWidth(), openW - (getWidth() - r.getWidth()))));
    auto head = r.removeFromTop (24);
    pullTab = head.removeFromRight (24).toFloat().reduced (1.f, 1.f);
    controls[0]->setBounds (head.removeFromLeft (130));
    r.removeFromTop (4);
    screen = r.removeFromLeft (r.getWidth() * 46 / 100).toFloat().reduced (2.f, 0.f);
    r.removeFromLeft (8);
    const int w = r.getWidth() / 5;
    for (int i = 1; i < 6; ++i) controls[i]->setBounds (r.removeFromLeft (w).reduced (1, 0));
}

float SquashUnit::xOf (float hz) const
{
    const float t = std::log (juce::jlimit (20.f, 20000.f, hz) / 20.f) / std::log (1000.f);
    return screen.getX() + 4.f + t * (screen.getWidth() - 8.f);
}

float SquashUnit::hzOf (float x) const
{
    const float t = juce::jlimit (0.f, 1.f, (x - screen.getX() - 4.f) / (screen.getWidth() - 8.f));
    return 20.f * std::pow (1000.f, t);
}

int SquashUnit::lineNear (float x) const
{
    const float x1 = xOf (proc.apvts.getRawParameterValue ("mb_x1")->load()), x2 = xOf (proc.apvts.getRawParameterValue ("mb_x2")->load());
    if (std::abs (x - x1) < 6.f) return 0;
    if (std::abs (x - x2) < 6.f) return 1;
    return -1;
}

void SquashUnit::mouseMove (const juce::MouseEvent& e)
{
    if (! drawerOpen || pullTab.contains (e.position)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); repaint (pullTab.getSmallestIntegerContainer().expanded (2)); return; }
    setMouseCursor (screen.contains (e.position) && lineNear (e.position.x) >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    repaint (pullTab.getSmallestIntegerContainer().expanded (2));
}

void SquashUnit::mouseDown (const juce::MouseEvent& e)
{
    dragLine = screen.contains (e.position) ? lineNear (e.position.x) : -1;
    if (dragLine >= 0)
        if (auto* p = proc.apvts.getParameter (dragLine == 0 ? "mb_x1" : "mb_x2")) p->beginChangeGesture();
}

void SquashUnit::mouseDrag (const juce::MouseEvent& e)
{
    if (dragLine < 0) return;
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (dragLine == 0 ? "mb_x1" : "mb_x2")))
        p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (hzOf (e.position.x))));
    repaint();
}

void SquashUnit::mouseUp (const juce::MouseEvent& e)
{
    if (dragLine < 0 && spine() && onLamp.expanded (4.f).contains (e.position) && ! proc.learnMode.load()) { toggleParam (proc, "mb_on"); repaint(); return; }
    if (dragLine < 0 && ! proc.learnMode.load() && ! e.mouseWasDraggedSinceMouseDown()
        && (! drawerOpen || pullTab.contains (e.position)) && onPull) { onPull(); return; }
    if (dragLine >= 0)
        if (auto* p = proc.apvts.getParameter (dragLine == 0 ? "mb_x1" : "mb_x2")) p->endChangeGesture();
    dragLine = -1;
}

void SquashUnit::paintOverChildren (juce::Graphics& g)
{
    if (spine())
    {
        drawSpine (g, body(), "Squash", ck::lime, proc.apvts.getRawParameterValue ("mb_on")->load() > 0.5f, onLamp, isMouseOver (true));
        return;
    }
    {
        const bool hot = isMouseOver (true) && (! drawerOpen || pullTab.contains (getMouseXYRelative().toFloat()));
        drawPullTab (g, pullTab, ck::lime, drawerOpen, hot);
        if (! drawerOpen) return;
    }
    auto prm = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const bool on = prm ("mb_on") > 0.5f;
    const float amt = prm ("mb_amt"), clip = prm ("mb_clip");
    const float x1 = prm ("mb_x1"), x2 = prm ("mb_x2");
    const float trims[3] { prm ("mb_low"), prm ("mb_mid"), prm ("mb_high") };
    const float thrDb = -4.f - 26.f * amt, ratio = 1.f + 7.f * amt;
    const juce::Colour bc[3] { ck::orange, ck::lime, ck::cyan };

    drawScreenBezel (g, screen, 3.f);
    auto sc = screen.reduced (1.f);
    g.setColour (ck::screen); g.fillRect (sc);
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (sc.toNearestInt());
    // vertical scale: -48 dB (bottom) .. 0 dB (top of the meter area)
    auto meter = sc.withTrimmedTop (12.f).withTrimmedBottom (11.f);
    auto yOf = [&] (float db) { return meter.getBottom() - meter.getHeight() * juce::jlimit (0.f, 1.f, (db + 48.f) / 48.f); };
    // frequency grid
    g.setColour (ck::phos.withAlpha (0.08f));
    for (float hz : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f }) g.drawVerticalLine ((int) xOf (hz), meter.getY(), meter.getBottom());
    for (float db : { -12.f, -24.f, -36.f }) g.drawHorizontalLine ((int) yOf (db), sc.getX(), sc.getRight());
    const float edges[4] { sc.getX(), xOf (x1), xOf (x2), sc.getRight() };
    g.setFont (ck::mono (8.f));
    for (int k = 0; k < 3; ++k)
    {
        auto band = juce::Rectangle<float> (edges[k], meter.getY(), edges[k + 1] - edges[k], meter.getHeight());
        g.setColour (bc[k].withAlpha (on ? 0.07f : 0.03f)); g.fillRect (band);
        // level going in (bar from the bottom)
        const float lv = proc.squash.uiLvl[k].load();
        auto bar = band.reduced (band.getWidth() * 0.28f, 0.f);
        if (lv > -48.f) { g.setColour (bc[k].withAlpha (0.35f)); g.fillRect (bar.withTop (yOf (lv))); }
        // threshold: above this line the band is squashed
        g.setColour (bc[k].withAlpha (on ? 0.9f : 0.35f));
        const float ty = yOf (thrDb);
        for (float x = band.getX() + 2.f; x < band.getRight() - 2.f; x += 6.f) g.drawHorizontalLine ((int) ty, x, juce::jmin (x + 3.f, band.getRight() - 2.f));
        // gain reduction: glows down from the top
        const float gr = proc.squash.uiGr[k].load();
        if (gr > 0.05f) ck::glowRect (g, bar.withHeight (meter.getHeight() * juce::jlimit (0.f, 1.f, gr / 18.f)), bc[k], 0.8f);
        // band readout: trim and GR
        g.setColour (bc[k].withAlpha (on ? 1.f : 0.5f));
        juce::String rd = (trims[k] >= 0.f ? "+" : "") + juce::String (trims[k], 1);
        if (gr > 0.05f) rd << "  -" << juce::String (gr, 1);
        fitText (g, rd, juce::Rectangle<float> (band.getX(), sc.getBottom() - 11.f, band.getWidth(), 10.f), juce::Justification::centred);
    }
    // crossovers (drag them)
    for (int l = 0; l < 2; ++l)
    {
        const float hz = l == 0 ? x1 : x2, x = xOf (hz);
        g.setColour (ck::paper.withAlpha (dragLine == l ? 1.f : 0.6f));
        g.drawVerticalLine ((int) x, meter.getY(), meter.getBottom());
        g.fillEllipse (x - 3.f, meter.getY() - 3.f, 6.f, 6.f);
        g.setColour (ck::stencil);
        fitText (g, hz >= 1000.f ? juce::String (hz / 1000.f, 1) + "k" : juce::String ((int) hz), juce::Rectangle<float> (x - 22.f, meter.getBottom() - 10.f, 44.f, 9.f), juce::Justification::centred);
    }
    // top line: what Amount means right now, and the clipper
    g.setColour (on ? ck::phos : ck::stencil.withAlpha (0.6f));
    fitText (g, "THR " + juce::String ((int) thrDb) + "dB  " + juce::String (ratio, 1) + ":1" + (clip > 0.01f ? "  CLIP +" + juce::String ((int) (18.f * clip)) + "dB" : juce::String()),
                sc.withHeight (11.f).reduced (3.f, 0.f), juce::Justification::centredLeft);
    const float out = proc.squash.uiOut.load();
    if (out > -60.f)
    {
        g.setColour (out > -0.5f ? rec : ck::phos.withAlpha (0.7f));
        fitText (g, "OUT " + juce::String (out, 1), sc.withHeight (11.f).reduced (3.f, 0.f), juce::Justification::centredRight);
    }
    if (clip > 0.01f) { g.setColour (rec.withAlpha (0.25f + 0.5f * clip)); g.fillRect (meter.getX(), meter.getY(), meter.getWidth(), 2.f); }
}

void TopPlate::mouseDown (const juce::MouseEvent& e)
{
    if (! beatLights().contains (e.position) || proc.learnMode.load()) return;
    if (auto* m = proc.apvts.getParameter ("metro")) m->setValueNotifyingHost (m->getValue() > 0.5f ? 0.f : 1.f);
    repaint();
}
void TopPlate::mouseMove (const juce::MouseEvent& e)
{
    const bool on = beatLights().contains (e.position);
    setMouseCursor (on ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip (on ? "Beat lights: click for the metronome (a piano tick on each beat, a tock on the first beat of the bar). Click again to stop. Only in your speakers." : juce::String());
}

void TopPlate::paintOverChildren (juce::Graphics& g)
{
    // SIIIIQ logo, built from bars: one S, four I bars, a Q with a tail. Cyber City (dark) = shining chrome with a
    // glint that sweeps across; Skinny Cream (daylight) = debossed into the plate.
    juce::Path p;
    {
        const float x0 = 30.f, y0 = 18.f, H = 30.f, t = 5.5f, gap = 4.f;
        float x = x0;
        auto bar = [&p] (float x, float y, float w, float h) { p.addRectangle (x, y, w, h); };
        const float sw = 21.f;   // S
        bar (x, y0, sw, t); bar (x, y0 + (H - t) * 0.5f, sw, t); bar (x, y0 + H - t, sw, t);
        bar (x, y0, t, (H + t) * 0.5f); bar (x + sw - t, y0 + (H - t) * 0.5f, t, (H + t) * 0.5f);
        x += sw + gap + 1.f;
        for (int i = 0; i < 4; ++i) { bar (x, y0, t, H); x += t + gap; }   // IIII
        x += 1.f;
        const float qw = 24.f;   // Q
        bar (x, y0, qw, t); bar (x, y0 + H - t, qw, t); bar (x, y0, t, H); bar (x + qw - t, y0, t, H);
        juce::Path tail;
        tail.addRectangle (-t * 0.5f, -1.f, t, 14.f);
        tail.applyTransform (juce::AffineTransform::rotation (-0.75f).translated (x + qw - 7.f, y0 + H - 7.f));
        p.addPath (tail);
        p.applyTransform (juce::AffineTransform::shear (-0.12f, 0.f).translated (4.f, 0.f));
    }
    auto pb = p.getBounds();
    const float t = (float) skin.time;
    if (ck::daylight)
    {
        g.setColour (juce::Colours::white.withAlpha (0.9f));            // lit lower-left lip (the sun is top-right)
        g.fillPath (p, juce::AffineTransform::translation (-1.2f, 1.2f));
        g.setColour (juce::Colour (0xff8c7558));                         // the cut wall in shade
        g.fillPath (p);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (p);
        g.setColour (juce::Colour (0xffe2d3b8));                         // the recessed floor
        g.fillPath (p, juce::AffineTransform::translation (-1.8f, 2.f));
    }
    else
    {
        g.setColour (ink);
        g.fillPath (p, juce::AffineTransform::translation (3.f, 3.f));
        g.strokePath (p, juce::PathStrokeType (4.f, juce::PathStrokeType::mitered));
        // chrome: sky on top, a hard dark horizon, bright ground below
        juce::ColourGradient cg (juce::Colour (0xfff4f8ff), 0.f, pb.getY(), juce::Colour (0xffb8c2d4), 0.f, pb.getBottom(), false);
        cg.addColour (0.42, juce::Colour (0xffdfe6f2));
        cg.addColour (0.5, juce::Colour (0xff3c4458));
        cg.addColour (0.56, juce::Colour (0xff6c778e));
        cg.addColour (0.8, juce::Colour (0xffeef2fa));
        g.setGradientFill (cg);
        g.fillPath (p);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (p);
        const float gx = pb.getX() - 40.f + std::fmod (t * 60.f, pb.getWidth() + 160.f);   // the glint
        juce::Path shine;
        shine.addQuadrilateral (gx, pb.getY() - 2.f, gx + 14.f, pb.getY() - 2.f, gx - 6.f, pb.getBottom() + 2.f, gx - 20.f, pb.getBottom() + 2.f);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.fillPath (shine);
        g.setColour (ck::cyan.withAlpha (0.25f));
        g.fillRect (pb.getX(), pb.getY(), pb.getWidth(), 1.f);
    }

    // beat lights + tempo
    const double beat = proc.uiBeat.load();
    const int b = ((int) std::floor (beat) % 4 + 4) % 4;
    if (proc.apvts.getRawParameterValue ("metro")->load() > 0.5f)
    {
        // metronome on: the lights sit in a lit tray
        auto tray = beatLights();
        g.setColour (learn.withAlpha (0.18f)); g.fillRoundedRectangle (tray, tray.getHeight() * 0.5f);
        g.setColour (learn.withAlpha (0.8f)); g.drawRoundedRectangle (tray, tray.getHeight() * 0.5f, 1.2f);
    }
    for (int i = 0; i < 4; ++i)
    {
        auto e = juce::Rectangle<float> (34.f + i * 18.f, 68.f, 12.f, 12.f);
        g.setColour (ck::daylight ? ck::shadowCol() : ink);
        g.fillEllipse (e.translated (1.5f * ck::sx(), 1.5f));
        g.setColour (i == b ? (i == 0 ? rec : learn) : panel2);
        g.fillEllipse (e);
        g.setColour (ink);
        g.drawEllipse (e, 1.5f);
    }
    g.setColour (dim);
    g.setFont (bold (12.f));

    // "RA-MA!" (katakana) when the sub hits
    if (skin.sfx > 0.02f && skin.tremor)
    {
        const float a = skin.sfx;
        juce::GlyphArrangement sfx;
        sfx.addLineOfText (bold (26.f), juce::String::fromUTF8 ("\xe3\x83\xa9\xe3\x83\xbc\xe3\x83\x9e!"), 0, 0);
        juce::Path sp;
        sfx.createPath (sp);
        sp.applyTransform (juce::AffineTransform::rotation (-0.2f).scaled (0.85f + 0.3f * a).translated (118.f, 80.f));
        g.setColour (ink.withAlpha (a));
        g.strokePath (sp, juce::PathStrokeType (4.f));
        g.setColour (rec.withAlpha (a));
        g.fillPath (sp);
    }
}

static std::vector<Plate*> platesOf (juce::Component& c)
{
    std::vector<Plate*> v;
    for (auto* ch : c.getChildren())
        if (auto* p = dynamic_cast<Plate*> (ch); p != nullptr && p->isVisible()) v.push_back (p);
    return v;
}

static juce::Rectangle<float> plateBodyInBoard (Plate& p)
{
    return p.body().translated ((float) p.getX(), (float) p.getY()).transformedBy (p.getTransform());
}

void Board::paintOverChildren (juce::Graphics& g)
{
    const auto all = getLocalBounds().toFloat();
    if (skin.skin == cockpit)
    {
        if (ck::daylight)   // the sun glint on every display
        {
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (! ch->isVisible()) continue;
                    if (dynamic_cast<Waveform*> (ch) || dynamic_cast<EqScreen*> (ch) || dynamic_cast<Scope*> (ch) || dynamic_cast<BigBpm*> (ch)
                        || dynamic_cast<ArtView*> (ch))
                        ck::sunGlint (g, getLocalArea (ch, ch->getLocalBounds()).toFloat());
                    else walk (*ch);
                }
            };
            walk (*this);
        }
        cacheCockpit (g.getInternalContext().getPhysicalPixelScaleFactor());
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);   // smooth shading: no need for smooth resampling
        g.drawImageTransformed (ovImg, juce::AffineTransform::scale (1.f / bgScale));   // one image pixel = one screen pixel
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        drawCockpitOverlay (g, all, skin, false, true);
        if (overlay) overlay (g);
        return;
    }
    if (skin.skin == rainbro)
    {
        drawRainbroOverlay (g, all, skin);
        for (auto& pg : skin.pings)   // star bursts from whatever you just moved
        {
            const float life = 1.f - pg.age / 1.2f;
            if (life <= 0.f) continue;
            for (int k = 0; k < 7; ++k)
            {
                const float a = k * juce::MathConstants<float>::twoPi / 7.f + pg.seed;
                const float d = pg.radius + pg.age * 90.f;
                drawStar (g, pg.pos.x + std::cos (a) * d, pg.pos.y + std::sin (a) * d, 3.f + 4.f * life * juce::jmin (1.f, pg.amt),
                          rainbowAt (k / 7.f, skin, 0.5f, 0.9f * life));
            }
        }
    }
    else if (skin.skin == sewerpunx)
    {
        std::vector<juce::Rectangle<float>> rs;
        float melt = 0.f;
        for (auto* p : platesOf (*this))
        {
            rs.push_back (p->getBoundsInParent().toFloat());
            if (auto* l = p->getLook()) melt = juce::jmax (melt, l->v[vMelt]);
        }
        drawSewerOverlay (g, all, rs, skin, melt);
    }
    else if (skin.skin == gonzo)
        drawGonzoOverlay (g, all, skin);
    else if (skin.skin == forest)
    {
        std::vector<std::pair<juce::Rectangle<float>, float>> rs;
        for (auto* p : platesOf (*this))
        {
            if (auto* l = p->getLook())
                drawMeltOverflow (g, plateBodyInBoard (*p), *l, skin, p->getAccent(), p->getSeed());
            rs.push_back ({ plateBodyInBoard (*p), p->getLook() != nullptr ? p->getLook()->energy() : 0.f });
        }
        drawForestOverlay (g, rs, skin);
    }
}

void Board::cacheCockpit (float pixelScale)
{
    // made at the screen's real pixel scale, so drawing it is a straight copy (no resampling)
    const float sc = juce::jlimit (0.5f, 4.f, pixelScale);
    const juce::int64 key = (juce::int64) getWidth() * 4 + (juce::int64) getHeight() * 100000 + (ck::daylight ? 1 : 0) + (juce::int64) std::round (sc * 10000.f) * 1000000000LL + (juce::int64) textBoostGen * 7919LL;
    if (key == bgKey && bgImg.isValid()) return;
    bgKey = key;
    const auto all = getLocalBounds().toFloat();
    const int iw = juce::jmax (1, (int) std::ceil (getWidth() * sc)), ih = juce::jmax (1, (int) std::ceil (getHeight() * sc));
    bgScale = sc;
    bgImg = juce::Image (juce::Image::ARGB, iw, ih, true);
    ovImg = juce::Image (juce::Image::ARGB, iw, ih, true);
    { juce::Graphics ig (bgImg); ig.addTransform (juce::AffineTransform::scale (sc)); drawCockpitBackground (ig, all, skin); }
    { juce::Graphics ig (ovImg); ig.addTransform (juce::AffineTransform::scale (sc)); drawCockpitOverlay (ig, all, skin, true, false); }
}

void Board::paint (juce::Graphics& g)
{
    // dev profiling: SIIQ_PAINTLOG=1 prints the repainted area (in boards per second) and the busiest rects every 2 s
    static const bool plog = juce::SystemStats::getEnvironmentVariable ("SIIQ_PAINTLOG", {}).isNotEmpty();
    if (plog)
    {
        static double t0 = juce::Time::getMillisecondCounterHiRes(); static double area = 0; static std::map<juce::String, int> rs;
        const auto cb = g.getClipBounds(); area += (double) cb.getWidth() * cb.getHeight();
        rs[cb.toString()]++;
        const double t = juce::Time::getMillisecondCounterHiRes();
        if (t - t0 > 2000.0)
        {
            juce::String o; o << "AREA/s " << juce::String (area / ((t - t0) / 1000.0) / (getWidth() * (double) getHeight()), 2) << " boards\n";
            std::vector<std::pair<int, juce::String>> v; for (auto& kv : rs) v.push_back ({ kv.second, kv.first });
            std::sort (v.rbegin(), v.rend());
            for (size_t i = 0; i < std::min<size_t> (40, v.size()); ++i) { auto r = juce::Rectangle<int>::fromString (v[i].second); juce::String nm;
              for (auto* c = getComponentAt (r.getCentre()); c != nullptr && c != this; c = c->getParentComponent())
              { if (c->getBounds().getWidth() * c->getBounds().getHeight() >= r.getWidth() * r.getHeight() * 0.8) { nm = typeid (*c).name(); break; } }
              o << v[i].first << "  " << v[i].second << "  " << nm << "\n"; }
            std::fprintf (stderr, "%s\n", o.toRawUTF8()); t0 = t; area = 0; rs.clear();
        }
    }
    if (skin.skin == cockpit) { cacheCockpit (g.getInternalContext().getPhysicalPixelScaleFactor()); g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality); g.drawImageTransformed (bgImg, juce::AffineTransform::scale (1.f / bgScale)); return; }
    if (skin.skin == rainbro) { drawRainbroBackground (g, getLocalBounds().toFloat(), skin); return; }
    if (skin.skin == sewerpunx) { drawSewerBackground (g, getLocalBounds().toFloat(), 0); return; }
    if (skin.skin == gonzo) { drawGonzoBackground (g, getLocalBounds().toFloat(), skin); return; }
    if (skin.skin == forest)
    {
        drawForestBackground (g, getLocalBounds().toFloat(), skin);
        for (auto* p : platesOf (*this))
            if (auto* l = p->getLook()) drawMeltHalo (g, plateBodyInBoard (*p), *l, p->getAccent());
        return;
    }
    g.fillAll (bg);
    // faint screentone over the whole machine
    g.setColour (juce::Colours::white.withAlpha (0.03f));
    for (int y = 0; y < getHeight(); y += 7)
        for (int x = (y / 7) % 2 * 3; x < getWidth(); x += 7)
            g.fillRect ((float) x, (float) y, 1.4f, 1.4f);
}

//==============================================================================
MeltdeckEditor::MeltdeckEditor (MeltdeckProcessor& p)
    : AudioProcessorEditor (p), proc (p), masterScope (p.masterScope, fxCol), masterBpm (p, -1, learn), inMeter (p)
{
    setLookAndFeel (&lnf);
    lnf.skinPtr = &skin;
    valueTipMode = juce::jlimit (0, 1, (int) proc.apvts.state.getProperty ("valueTips", 1));
   #if JucePlugin_Build_Standalone
    // the app on its own: a small audio buffer (128 samples, ~3 ms) once, so pads and keys answer fast.
    // The user can still pick another size in AUDIO settings; that choice is kept.
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        // UPDATES: once per launch, a few seconds after start, ask GitHub (silent unless there is a newer release)
        static bool updateAsked = false;
        if (! updateAsked)
        {
            updateAsked = true;
            juce::Component::SafePointer<juce::Component> me (this);
            juce::Timer::callAfterDelay (6000, [me]
            {
                auto* s = updateSettings();
                if (me != nullptr && (s == nullptr || s->getBoolValue ("siiqUpdateAuto", true))) runUpdateCheck (me.getComponent(), false);
            });
        }
    }
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        juce::MessageManager::callAsync ([]
        {
            auto* h = juce::StandalonePluginHolder::getInstance();
            if (h == nullptr || h->settings == nullptr || h->settings->getBoolValue ("siiqLowLatency", false)) return;
            if (auto* dev = h->deviceManager.getCurrentAudioDevice())
            {
                int best = dev->getCurrentBufferSizeSamples();
                for (int sz : dev->getAvailableBufferSizes()) if (sz >= 128 && sz < best) best = sz;
                if (best < dev->getCurrentBufferSizeSamples())
                {
                    auto setup = h->deviceManager.getAudioDeviceSetup();
                    setup.bufferSize = best;
                    h->deviceManager.setAudioDeviceSetup (setup, true);
                }
                h->settings->setValue ("siiqLowLatency", true);
                h->saveAudioDeviceState();
            }
        });
   #endif
    proc.magnet = (bool) proc.apvts.state.getProperty ("magnet", true);
    lnf.detentProvider = [this] (juce::Slider& s, std::vector<std::pair<double, bool>>& ticks, bool& active)
    {
        active = proc.magnet.load();
        if (auto* k = dynamic_cast<Knob*> (&s))
            for (size_t i = 0; i < k->detents.size(); ++i) ticks.push_back ({ s.valueToProportionOfLength (k->detents[i]), k->majorDetent[i] });
    };
    // Cockpit is the UI. The older skins are archived in code; "skinArchive" (tests / later) can still pick one.
    skin.skin = proc.apvts.state.hasProperty ("skinArchive") ? juce::jlimit (0, (int) cockpit, (int) proc.apvts.state.getProperty ("skinArchive"))
                                                            : (int) cockpit;
    skin.tremor = (bool) proc.apvts.state.getProperty ("tremor", true);
    // the user's look: layout, colours, rank order (app-wide, Profiles/Current.xml)
    ui::UiPrefs::folder() = proc.getRecordingsFolder().getSiblingFile ("Profiles");
    ui::prefs().load (ui::UiPrefs::folder().getChildFile ("Current.xml"));
    std::copy (ui::prefs().deckC, ui::prefs().deckC + 4, ui::deckCol);
    tree.set (ui::prefs().layout);

    addAndMakeVisible (board);
    board.setSize (designW, designH);
    for (int z = 0; z < ui::numZones; ++z)
    {
        if (z == ui::zDeck || z == ui::zWave || z == ui::zScreen || z == ui::zKit) deckZones[z] = std::make_unique<ui::DeckZone> (skin, z);
        juce::Component& c = z == ui::zTop ? (juce::Component&) topPlate : z == ui::zCards ? cardsHost : z == ui::zRack ? (juce::Component&) rackHost : *deckZones[z];
        boxes[z] = std::make_unique<ui::ZoneBox> (z, c);
        auto& b = *boxes[z];
        b.onLayout = [this] (int q) { layoutZoneContent (q); };
        b.onMenu = [this] (int q) { zoneMenu (q); };
        b.onToggleWindow = [this] (int q) { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MeltdeckEditor> (this), q] { if (safe != nullptr) { if (safe->isPoppedOut (q)) safe->dock (q); else safe->popOut (q); } }); };
        b.onDrag = [this] (int q, juce::Point<int> sp, bool up) { dragZone (q, sp, up); };
        b.openDeck = [this] { return strips[stackFocus]; };
        b.boardScale = [this] { return juce::jmax (0.4f, juce::jmin (getWidth() / (float) designW, getHeight() / (float) designH)); };
        board.addAndMakeVisible (b);
    }
    layoutBtn.setTooltip ("LAYOUT: save and open your profiles, pick a template, lock the containers, own windows, colours and rank order");
    layoutBtn.onClick = [this] { showLayoutMenu(); };
    board.addAndMakeVisible (layoutBtn);
    buildDecks();
    stackFocus = (int) proc.apvts.state.getProperty ("stackFocus", 0);

    int seed = 200;
    auto unit = [&] (juce::StringArray ids, juce::StringArray labels)
    { board.addAndMakeVisible (fxUnits.add (new FxUnit (p, fxUnits.size(), ids, labels, fxCol, skin, seed++))); };
    unit ({ "pd_on", "pd_semi", "pd_jit", "pd_mix" }, { "Pitch Dist", "Semis", "Jitter", "Mix" });
    unit ({ "ds_on", "ds_drive", "ds_crush", "ds_mix" }, { "Distort", "Drive", "Crush", "Mix" });
    unit ({ "gt_on", "gt_rate", "gt_pat", "gt_depth" }, { "Gate", "Rate", "Pattern", "Depth" });
    unit ({ "ml_on", "ml_amt", "ml_wob", "ml_mix" }, { "Melt", "Melt", "Wobble", "Mix" });
    unit ({ "fz_on", "fz_size", "fz_jit", "fz_mix" }, { "Freeze", "Size", "Jitter", "Mix" });
    unit ({ "pp_on", "pp_time", "pp_fb", "pp_mix" }, { "PingPong", "Time", "Feedback", "Mix" });
    unit ({ "rv_on", "rv_size", "rv_damp", "rv_mix" }, { "Reverb", "Size", "Damp", "Mix" });
    for (int u = 0; u < fxUnits.size(); ++u) fxUnits[u]->setLook (&skin.unit[u]);
    squashUnit = std::make_unique<ui::SquashUnit> (p, skin);
    board.addAndMakeVisible (*squashUnit);
    for (int u = 0; u < fxUnits.size(); ++u) fxUnits[u]->onPull = [this, u] { pullDrawer (u); };
    squashUnit->onPull = [this] { pullDrawer (numDrawers - 1); };
    // the FX row is gone (its units live in the FX RACK now): the old units stay built but hidden
    fxDrawer = -1;
    for (auto* u : fxUnits) { u->setDrawerOpen (false); u->setVisible (false); }
    squashUnit->setDrawerOpen (false);
    squashUnit->setVisible (false);

    // FX RACK: the button at the right of the FX row opens the drawer; the decks shrink to MiniDecks while it is open
    rackBtn.setTooltip ("FX RACK: build your own effect chains, for MAIN and for each deck (the drawer slides up)");
    rackBtn.setClickingTogglesState (false);
    rackBtn.setColour (juce::TextButton::buttonOnColourId, ui::ck::lime);
    rackBtn.onClick = [this] { setRackOpen (! rackOpen); };
    rackHost.addAndMakeVisible (rackBtn);
    rackStrip = std::make_unique<ui::RackStrip> (p);
    rackStrip->onOpenBus = [this] (int b) { if (rackDrawer != nullptr) rackDrawer->setBus (b); setRackOpen (true); };
    rackHost.addAndMakeVisible (*rackStrip);
    for (int u = 0; u < fxUnits.size(); ++u)
        fxUnits[u]->outJack.onWire = [this, u] (juce::Point<int> sp, bool up) { wire (true, u, sp, up); };
    board.overlay = [this] (juce::Graphics& g) { drawCables (g); };

    topPlate.addAndMakeVisible (masterDrag);
    masterSrc = juce::jlimit (0, 5, (int) proc.apvts.state.getProperty ("masterDragSrc", 1));
    masterDrag.setTooltip ("Drag the master into your DAW or Finder: the last 8 bars as they sound now (whole bars, to the last downbeat). "
                           "The menu at the right: 4 / 8 / 16 bars, or the last TAKE, and the file type");
    masterDrag.ready = [this]
    {
        if (masterSrc == 4) { for (int d = 0; d < Params::numDecks; ++d) if (proc.getDeck (d).getSampleForGui() != nullptr) return true; return false; }
        if (masterSrc == 5)
        {
            for (int d = 0; d < Params::numDecks; ++d)
                if (proc.getKit (d).getKitForGui() != nullptr)
                    for (int q = 0; q < bd::numPats; ++q) if (proc.getKit (d).patternHasNotes (q)) return true;
            return false;
        }
        return masterSrc == 3 ? ! masterDragSources().isEmpty() : proc.masterHistorySecs() > 3.0;
    };
    masterDrag.onNotReady = [this] { status.setText (masterSrc == 5 ? "No kit patterns yet: put notes in a deck's KIT (A-D)" : masterSrc == 3 ? "No TAKE yet: press TAKE, play, then stop" : "Play something first: MASTER drags the last bars you heard",
                                                     juce::dontSendNotification); };
    masterDrag.makeFiles = [this] { return masterDragFiles(); };
    topPlate.addAndMakeVisible (masterDragMenu);
    masterDragMenu.setTooltip ("MASTER drag-out: file type, and one master file or each deck as its own file");
    masterDragMenu.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader ("FILE TYPE");
        const char* fn[4] { "WAV (24-bit)", "AIFF (24-bit)", "MP3 320 (needs lame)", "AAC / M4A 256" };
        for (int k = 0; k < 4; ++k) m.addItem (fn[k], true, masterFmt == k, [this, k] { masterFmt = k; });
        m.addSectionHeader ("FROM");
        const char* sn[6] { "The last 4 bars (as it plays now)", "The last 8 bars (as it plays now)", "The last 16 bars (as it plays now)", "The last TAKE",
                            "Each deck: the whole track + its kit looped over it",
                            "All decks in turn: deck 1 A-D, then deck 2 A-D, ... (one file)" };
        for (int k = 0; k < 6; ++k)
            m.addItem (sn[k], true, masterSrc == k, [this, k] { masterSrc = k; proc.apvts.state.setProperty ("masterDragSrc", k, nullptr); });
        m.addSectionHeader ("TAKE: WHAT");
        const char* wn[3] { "One master file", "Master + each deck as its own file", "Each deck as its own file" };
        for (int k = 0; k < 3; ++k) m.addItem (wn[k], masterSrc == 3, masterWhat == k, [this, k] { masterWhat = k; });
        m.addSeparator();
        m.addItem ("Decks come from a TAKE: ARM them before you record", false, false, nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&masterDragMenu));
    };

    auto top = [&] (const char* id, const char* label, juce::Colour c)
    { topPlate.addAndMakeVisible (topControls.add (new ParamControl (p, id, label, c))); };
    top ("hostSync", "Host Tempo", learn); top ("mgain", "Volume", learn);
    top ("recTarget", "Rec To", rec); top ("recSource", "Rec Source", rec); top ("recQuant", "Bar Sync", rec); top ("recFormat", "Format", rec);
    top ("rec", "REC", rec); top ("inMon", "In Monitor", rec);
    top ("fxSeqRate", "FX Step", fxCol);
    top ("keysLeft", "Keys L", deckCol[0]); top ("keysRight", "Keys R", deckCol[1]);
    top ("take", "TAKE", rec); top ("takeMaster", "Mix", rec);
    top ("launchQ", "Launch", ck::phos); top ("pauseToStart", "To Start", ck::phos);   // [13] [14]
    top ("inGain", "Rec Gain", rec);   // [15]
    if (auto* cb = topControls[13]->getCombo()) cb->setTooltip ("Launch grid: PLAY waits for the next 1 bar, 1/2, 1/4, 1/8 or 1/16 on the master clock, then starts the deck "
                                 "from its START marker (Alt-click the wave to set it). Off = at once.");
    topControls[14]->getButton()->setTooltip ("TO START: pause (and STOP) send the deck back to its START marker, so PLAY always starts from there");
    topControls[11]->getButton()->setTooltip ("Record a take: the master mix plus every armed deck (ARM), each to its own WAV in one folder, "
                                              "sample-aligned. Bar Sync and Format apply. Files go to Recordings/Take_<date>.");
    topControls[12]->getButton()->setTooltip ("Include the master mix (Master.wav) in takes");
    topPlate.addAndMakeVisible (takeStatus);
    takeStatus.setFont (bold (11.f));
    takeStatus.setColour (juce::Label::textColourId, rec);
    keysBtn.setClickingTogglesState (true);
    keysBtn.setColour (juce::TextButton::buttonOnColourId, deckCol[0]);
    keysBtn.setToggleState ((bool) proc.apvts.state.getProperty ("keys", false), juce::dontSendNotification);
    keysBtn.setTooltip ("Play pads from the laptop keyboard. Left grid Z-V / A-F / Q-R / 1-4 and right grid M-/ / J-; / U-P / 7-0, "
                        "bottom row = pads 1-4. Keys also work with MIDI LEARN.");
    keysBtn.onClick = [this]
    {
        proc.apvts.state.setProperty ("keys", keysBtn.getToggleState(), nullptr);
        if (keysBtn.getToggleState()) grabKeyboardFocus(); else releaseAllKeys();
    };
    topPlate.addAndMakeVisible (keysBtn);
    setWantsKeyboardFocus (true);

    learnBtn.setClickingTogglesState (true);
    learnBtn.setColour (juce::TextButton::buttonOnColourId, learn);
    learnBtn.onClick = [this] { proc.learnMode = learnBtn.getToggleState(); proc.setLearnTarget (-1); board.repaint(); };
    clearMapBtn.onClick = [this]
    {
        const int t = proc.getLearnTarget();
        if (proc.learnMode.load() && t >= 0) proc.clearMappingsFor (t); else proc.clearAllMappings();
        board.repaint();
    };
    virtBtn.setClickingTogglesState (true);
    virtBtn.setColour (juce::TextButton::buttonOnColourId, deckCol[1]);
    virtBtn.setToggleState (proc.getExternalIO().isEnabled(), juce::dontSendNotification);
    virtBtn.onClick = [this] { proc.setExternalIOEnabled (virtBtn.getToggleState()); };
    setupBtn.onClick = [this] { openAudioSetup(); };
    KitPage::laptopKeysOn = [this] { return keysOn(); };
    folderBtn.onClick = [this] { showFilesMenu(); };
    {
        const char* gt[] { "PLAY", "MASTER", "RECORD  /  TAKE", "LAPTOP KEYS", "SETUP" };
        for (int i = 0; i < 5; ++i) { topGroups[i].title = gt[i]; topPlate.addAndMakeVisible (topGroups[i]); topGroups[i].toBack(); }
    }
    for (auto* b : std::initializer_list<juce::Component*> { &undoBtn, &redoBtn, &allPlayBtn }) topPlate.addAndMakeVisible (b);
    undoBtn.setTooltip ("Undo (Cmd+Z): knobs, switches, kit patterns and kit rows. Loading a track is not undone (use MENU > SESSION > Restore a backup).");
    redoBtn.setTooltip ("Redo (Shift+Cmd+Z)");
    undoBtn.onClick = [this] { doUndo (false); };
    redoBtn.onClick = [this] { doUndo (true); };
    allPlayBtn.setClickingTogglesState (false);
    allPlayBtn.setTooltip ("Master PLAY / PAUSE (Space): starts every loaded deck from its START marker together, on the next Launch boundary. "
                           "Pressed while anything plays: every deck pauses back to its START.");
    allPlayBtn.onClick = [this] { proc.sendCommand (MeltdeckProcessor::CmdType::MasterToggle, 0); };
    saveBtn.onClick = [this] { saveProgress (juce::ModifierKeys::currentModifiers.isShiftDown()); };
    saveBtn.setTooltip ("Save progress: writes this session (all decks, kits, patterns, settings) now. Cmd+S. Shift+click or Shift+Cmd+S = Save as. It also saves by itself each minute and on close.");
    folderBtn.setTooltip ("Open the Recordings / Stems folders, set how long stems are kept, delete stems");
    tremorBtn.setClickingTogglesState (true);
    tremorBtn.setColour (juce::TextButton::buttonOnColourId, rec);
    tremorBtn.setToggleState (skin.tremor, juce::dontSendNotification);
    tremorBtn.onClick = [this] { skin.tremor = tremorBtn.getToggleState(); proc.apvts.state.setProperty ("tremor", skin.tremor, nullptr); };
    magnetBtn.setClickingTogglesState (true);
    magnetBtn.setColour (juce::TextButton::buttonOnColourId, deckCol[1]);
    magnetBtn.setToggleState (proc.magnet.load(), juce::dontSendNotification);
    magnetBtn.setTooltip ("Knobs cling to musical values (1/4, 1 bar, 120 BPM, semitones, 50%...). Off = free movement, detents greyed.");
    magnetBtn.onClick = [this]
    {
        proc.magnet = magnetBtn.getToggleState();
        proc.apvts.state.setProperty ("magnet", proc.magnet.load(), nullptr);
        board.repaint();
    };
    skinBox.addItem ("Gonzo", gonzo + 1);
    skinBox.addItem ("Rainbro", rainbro + 1);
    skinBox.addItem ("Sewerpunx", sewerpunx + 1);
    skinBox.addItem ("Soppy Forest", forest + 1);
    skinBox.addItem ("Ink (no shimmer)", inkPlain + 1);
    skinBox.setSelectedId (skin.skin + 1, juce::dontSendNotification);
    skinBox.setTooltip ("Gonzo = acid-blotter paper, pill knobs, tracers. Rainbro = rainbow everything + stars. Sewerpunx = rust, slime and cables. "
                        "Soppy Forest = moss and mushrooms; decks warp with what the effects are really doing.");
    skinBox.onChange = [this]
    {
        skin.skin = juce::jmax (0, skinBox.getSelectedId() - 1);
        proc.apvts.state.setProperty ("skin", skin.skin, nullptr);
        applySkin();
    };
    for (auto* b : std::initializer_list<juce::Component*> { &learnBtn, &setupBtn, &folderBtn, &saveBtn, &tremorBtn, &magnetBtn, &masterBpm, &inMeter })
        topPlate.addAndMakeVisible (b);
    // CLEAR MAP and VIRTUAL OUT live in MENU now (CLEAR MAP also: right-click MIDI LEARN); the bar keeps what you use while playing
    ui::rclick::setMenu (learnBtn, [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "Clear the MIDI map");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&learnBtn), [this] (int res)
        {
            if (res == 1) { clearMapBtn.onClick(); status.setText ("MIDI map cleared", juce::dontSendNotification); }
        });
    });

    status.setFont (bold (11.f));
    status.setColour (juce::Label::textColourId, dim);
    recStatus.setFont (bold (12.f));
    recStatus.setColour (juce::Label::textColourId, rec);
    board.addAndMakeVisible (status);
    topPlate.addAndMakeVisible (recStatus);
    topPlate.setLook (&skin.top);

    collectWatched();
    layoutBoard();
    applySkin();
    addAndMakeVisible (rcGuard);
    rightclick::start ([] (juce::Component& top, juce::Point<int> p) { ui::rclick::open (top, p); });   // every window: a right-click is never a click
    addMouseListener (this, true); // MIDI learn catches clicks on any control; mouse position tilts the hologram

    // Fit the screen (the old fixed 1480x920 window was taller than a 1280x800 display and broke the layout)
    float fit = 1.f;
    if (auto* disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        fit = juce::jmin (1.f, disp->userArea.getWidth() * 0.96f / designW, (disp->userArea.getHeight() - 90.f) / designH);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) designW / designH);
    setResizeLimits (designW / 2, designH / 2, designW * 2, designH * 2);
    setSize (juce::roundToInt (designW * fit), juce::roundToInt (designH * fit));
    startTimerHz (30);
}

MeltdeckEditor::~MeltdeckEditor()
{
    stopTimer();
    for (int z = 0; z < ui::numZones; ++z) dock (z, false);   // (the saved profile still says they have their own windows)
    if (bankWin != nullptr) { bankWin->setLookAndFeel (nullptr); bankWin.reset(); }
    delete audioWin.getComponent();   // (it uses this editor's look)
    proc.autosave (true);   // the session is kept when the window closes
    KitPage::laptopKeysOn = nullptr;
    removeMouseListener (this);
    if (titleWin != nullptr) titleWin->setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void MeltdeckEditor::collectWatched()
{
    // every parameter control, with the plate it sits on, for the activity tracker (while the decks still hold their own controls)
    watched.clear();
    std::function<void (juce::Component&, Plate*)> collect = [&] (juce::Component& c, Plate* plate)
    {
        if (auto* p = dynamic_cast<Plate*> (&c)) plate = p;
        if (auto* pc = dynamic_cast<ParamControl*> (&c); pc != nullptr && pc->param != nullptr)
            watched.push_back ({ pc, plate, pc->param->getValue() });
        for (auto* ch : c.getChildren()) collect (*ch, plate);
    };
    eachRoot ([&] (juce::Component& c) { collect (c, nullptr); });
}

// the decks, the MiniDecks and the FX RACK drawer (made again when the deck colours change)
void MeltdeckEditor::buildDecks()
{
    for (auto& z : deckZones) if (z != nullptr) z->setStrip (nullptr);
    watched.clear();
    stackAnim.clear();
    strips.clear(); minis.clear(); rackDrawer.reset();
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto* st = strips.add (new DeckStrip (proc, i, skin));
        cardsHost.addAndMakeVisible (st);
        st->setLook (&skin.deck[i]);
        st->zoneHost = [this] (int z) -> juce::Component* { return deckZones[z].get(); };
        st->onSelect = [this, i] { setStackFocus (i, true); };
        // pickwhip: deck OUT sockets route decks, FX sockets switch targets
        st->outJack.onWire = [this, i] (juce::Point<int> sp, bool up) { wire (false, i, sp, up); };
        st->outJack.onClick = [this, i]
        { if (auto* prm = proc.apvts.getParameter (Params::d (i, "route"))) prm->setValueNotifyingHost (0.f); repaintAll(); };
    }
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto* m = minis.add (new ui::MiniDeck (proc, i, skin));
        m->onOpen = [this] (int d) { setRackOpen (false); setStackFocus (d, true); };
        board.addChildComponent (m);
    }
    rackDrawer = std::make_unique<ui::RackDrawer> (proc, skin);
    rackDrawer->onClose = [this] { setRackOpen (false); };
    board.addChildComponent (*rackDrawer);
}

void MeltdeckEditor::paint (juce::Graphics& g) { g.fillAll (ink); }

void MeltdeckEditor::resized() { updateTextBoost(); applyBoardTransform(); rcGuard.setBounds (getLocalBounds()); }

void MeltdeckEditor::updateTextBoost()
{
    const float s = juce::jmin (getWidth() / (float) designW, getHeight() / (float) designH);
    const int mode = (int) proc.apvts.state.getProperty ("textSize", 0);
    float b = mode == 1 ? 1.f : mode == 2 ? 1.15f : mode == 3 ? 1.3f
            : juce::jlimit (1.f, 1.3f, std::pow (1.f / juce::jmax (0.3f, s), 0.75f));   // Auto: makes up for most of the shrink
    b = std::round (b * 20.f) / 20.f;   // steps of 5%, so a window drag does not redo it all the time
    if (std::abs (b - textBoost) < 0.001f) return;
    const float ratio = b / textBoost;
    textBoost = b;
    ++textBoostGen;
    // labels keep the font they were given: scale them with the change (new fonts come out boosted already)
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (auto* l = dynamic_cast<juce::Label*> (&c)) l->setFont (l->getFont().withHeight (l->getFont().getHeight() * ratio));
        for (auto* ch : c.getChildren()) walk (*ch);
    };
    eachRoot (walk);
    if (getWidth() > 0) layoutBoard();
    std::function<void (juce::Component&)> rp = [&] (juce::Component& c) { c.repaint(); for (auto* ch : c.getChildren()) rp (*ch); };
    eachRoot (rp);
}

void MeltdeckEditor::applyBoardTransform()
{
    const float s = juce::jmin (getWidth() / (float) designW, getHeight() / (float) designH);
    float ox = (getWidth() - designW * s) * 0.5f, oy = (getHeight() - designH * s) * 0.5f;
    {
        // start the board on a whole screen pixel, so its cached pictures copy straight (no resampling)
        float ds = 1.f;
        if (auto* dp = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds())) ds = (float) dp->scale;
        ox = std::round (ox * ds) / ds; oy = std::round (oy * ds) / ds;
    }
    board.setTransform (juce::AffineTransform::rotation (shakeRot, designW * 0.5f, designH * 0.5f)
                            .scaled (s)
                            .translated (ox + shakeOffset.x * s, oy + shakeOffset.y * s));
}

juce::Component* MeltdeckEditor::drawerComp (int i)
{
    return i < fxUnits.size() ? (juce::Component*) fxUnits[i] : (juce::Component*) squashUnit.get();
}

// Open drawer i (the open one tucks away), or tuck i away when it is the open one
void MeltdeckEditor::pullDrawer (int i)
{
    fxDrawer = (fxDrawer == i) ? -1 : i;
    proc.apvts.state.setProperty ("fxDrawer", fxDrawer, nullptr);
    for (int k = 0; k < fxUnits.size(); ++k) fxUnits[k]->setDrawerOpen (k == fxDrawer);
    squashUnit->setDrawerOpen (fxDrawer == numDrawers - 1);
    layoutBoard();   // the row height changes when the last drawer closes / the first opens; widths slide in the timer
    board.repaint();
}

// Where each drawer goes. One open: the closed ones stack at the left as spines (in order), the open one fills the rest
// to their right. None open: slim fronts side by side.
void MeltdeckEditor::drawerTargets (juce::Rectangle<float>* out) const
{
    const auto row = fxRow.toFloat();
    if (fxDrawer < 0)
    {
        const float w = row.getWidth() / numDrawers;
        for (int k = 0; k < numDrawers; ++k) out[k] = { row.getX() + k * w, row.getY(), w, row.getHeight() };
        return;
    }
    // a small gap between spines, and a wider lit slot where the open drawer sits in the line-up
    constexpr float spineW = 44.f, gap = 4.f, slotW = 14.f;
    float x = row.getX();
    for (int k = 0; k < numDrawers; ++k)
    {
        if (k == fxDrawer) { x += slotW + gap; continue; }
        out[k] = { x, row.getY(), spineW, row.getHeight() };
        x += spineW + gap;
    }
    out[fxDrawer] = { x, row.getY(), row.getRight() - x, row.getHeight() };
}

// Each drawer moves toward its place (snap = jump there): the open one slides out to the right from its spine
void MeltdeckEditor::layoutFxRow (bool snap)
{
    if (fxRow.isEmpty() || squashUnit == nullptr) return;
    juce::Rectangle<float> target[numDrawers];
    drawerTargets (target);
    const int openW = fxDrawer >= 0 ? juce::roundToInt (target[fxDrawer].getWidth()) : 520;
    for (auto* u : fxUnits) u->openW = openW;
    squashUnit->openW = openW;
    for (int k = 0; k < numDrawers; ++k)
    {
        auto& c = drawerR[k];
        const auto& t = target[k];
        auto step = [snap] (float a, float b) { return (snap || std::abs (b - a) < 1.5f) ? b : a + (b - a) * 0.35f; };   // ease out
        c = { step (c.getX(), t.getX()), step (c.getY(), t.getY()), step (c.getWidth(), t.getWidth()), step (c.getHeight(), t.getHeight()) };
        drawerComp (k)->setBounds (c.getSmallestIntegerContainer().getIntersection (fxRow));
    }
    // the lit slot marks the open drawer's place among the spines
    if (drawerSlot.getParentComponent() == nullptr) board.addChildComponent (drawerSlot);
    if (fxDrawer >= 0)
    {
        float sx = fxRow.toFloat().getX();
        for (int k = 0; k < fxDrawer; ++k) sx += 44.f + 4.f;
        drawerSlot.setBounds (juce::Rectangle<float> (sx, (float) fxRow.getY(), 14.f, (float) fxRow.getHeight()).getSmallestIntegerContainer());
    }
    drawerSlot.setVisible (fxDrawer >= 0);
    // the drawer sliding out goes over the ones it passes
    if (fxDrawer >= 0) drawerComp (fxDrawer)->toFront (false);
}

void MeltdeckEditor::layoutBoard()
{
    auto r = juce::Rectangle<int> (0, 0, designW, designH).reduced (10);
    auto st = r.removeFromBottom (16);
    layoutBtn.setBounds (st.removeFromRight (84));
    status.setBounds (st.reduced (10, 0));
    r.removeFromBottom (4);
    zoneArea = r;
    fxRow = {};
    drawersPlaced = true;
    layoutZones();
    for (auto& b : boxes) b->relayout();   // (also when no size changed: the text size did)
    layoutRack();
}

void MeltdeckEditor::layoutTop()
{
    // groups, left to right: logo + tempo | PLAY | MASTER | RECORD / TAKE | LAPTOP KEYS | SETUP (each a labelled frame, two rows).
    // Narrower: on two or three lines
    auto t = topPlate.body().toNearestInt().reduced (14, 7);
    masterBpm.setBounds (t.getX() + 222, t.getY() + 2, 92, 78);
    const int W = t.getWidth(), lines = W >= 1400 ? 1 : W >= 890 ? 2 : 3, lineGap = 14;
    const int gh = juce::jmin (86, (t.getHeight() - (lines - 1) * lineGap) / lines);
    juce::Rectangle<int> places[5];
    auto line = [&] (int l) { return t.withY (t.getY() + l * (gh + lineGap)).withHeight (gh); };
    auto left = [] (juce::Rectangle<int>& a, int w) { auto c = a.removeFromLeft (w); a.removeFromLeft (16); return c; };
    auto l0 = line (0).withTrimmedLeft (322);
    places[0] = left (l0, 172);
    if (lines == 1)
    {
        places[1] = left (l0, 152);
        places[4] = l0.removeFromRight (204); l0.removeFromRight (16);
        places[3] = l0.removeFromRight (134); l0.removeFromRight (16);
        places[2] = l0;
    }
    else if (lines == 2)
    {
        places[1] = left (l0, 152);
        auto l1 = line (1).withTrimmedLeft (6);
        places[4] = l1.removeFromRight (204); l1.removeFromRight (16);
        places[3] = l1.removeFromRight (134); l1.removeFromRight (16);
        places[2] = l1;
    }
    else
    {
        auto l1 = line (1).withTrimmedLeft (6);
        places[1] = left (l1, 152); places[3] = left (l1, 134); places[4] = l1.withWidth (juce::jmin (204, l1.getWidth()));
        places[2] = line (2).withTrimmedLeft (6);
    }
    const int rowH = (gh - 2) * 44 / 82;
    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w, bool toggle = false)
    {
        auto cell = row.removeFromLeft (w).reduced (3, 0);
        c.setBounds (toggle ? cell.withSizeKeepingCentre (cell.getWidth(), 26) : cell);
    };
    auto group = [&] (int gi) { topGroups[gi].setBounds (places[gi].expanded (6, 7)); return places[gi]; };
    auto rowsOf = [&] (juce::Rectangle<int> a, juce::Rectangle<int>& ra, juce::Rectangle<int>& rb) { ra = a.removeFromTop (rowH); a.removeFromTop (2); rb = a; };
    juce::Rectangle<int> ga, gb;
    // PLAY: the big master PLAY / PAUSE, then LAUNCH (when it starts) and TO START
    {
        auto a = group (0);
        allPlayBtn.setBounds (a.removeFromLeft (88).reduced (2, 3));
        a.removeFromLeft (4);
        rowsOf (a, ga, gb);
        topControls[13]->setBounds (ga.reduced (3, 0));                                     // launch grid
        topControls[14]->setBounds (gb.reduced (3, 0).withSizeKeepingCentre (gb.getWidth() - 6, 26));   // TO START
    }
    // MASTER: host tempo, tremor, volume
    {
        auto a = group (1);
        topControls[1]->setBounds (a.removeFromRight (58));                                // volume (both rows)
        rowsOf (a, ga, gb);
        place (ga, *topControls[0], ga.getWidth(), true);                                  // host tempo
        place (gb, tremorBtn, gb.getWidth(), true);
    }
    auto setupA = group (4), keysA = group (3);
    // RECORD / TAKE: row 1 = REC from an input; row 2 = TAKE of the mix (FORMAT and BAR SYNC apply to both)
    {
        auto a = group (2);
        rowsOf (a, ga, gb);
        place (ga, *topControls[6], 56, true);      // REC
        place (ga, *topControls[3], 118);           // rec source
        place (ga, *topControls[2], 76);            // rec to
        place (ga, *topControls[7], 46);            // in monitor
        place (ga, *topControls[15], 46);           // rec input gain
        place (ga, inMeter, 96);
        takeStatus.setBounds (ga.reduced (3, 0));
        place (gb, *topControls[11], 60, true);     // TAKE
        place (gb, *topControls[12], 48, true);     // Mix in takes
        place (gb, *topControls[5], 104);           // format
        place (gb, *topControls[4], 78, true);      // bar sync
        gb.removeFromLeft (4);
        masterDragMenu.setBounds (gb.removeFromRight (20).withSizeKeepingCentre (20, 26));
        masterDrag.setBounds (gb.reduced (3, 0).withSizeKeepingCentre (juce::jmin (110, gb.getWidth() - 6), 26).withX (gb.getX() + 3));
    }
    recStatus.setBounds ({});
    masterScope.setBounds ({});
    // LAPTOP KEYS
    {
        rowsOf (keysA, ga, gb);
        place (ga, keysBtn, 64, true);
        place (ga, *topControls[8], ga.getWidth());   // FX lane step
        place (gb, *topControls[9], 67);              // keys left deck
        place (gb, *topControls[10], gb.getWidth());  // keys right deck
    }
    // SETUP
    {
        rowsOf (setupA, ga, gb);
        place (ga, folderBtn, 58, true);
        place (ga, saveBtn, 48, true);
        place (ga, undoBtn, 48, true);
        place (ga, redoBtn, ga.getWidth(), true);
        place (gb, learnBtn, 84, true);
        place (gb, setupBtn, 66, true);
        place (gb, magnetBtn, gb.getWidth(), true);
    }
}

// FX RACK open: the 4 MiniDecks in a row at the top, the drawer under them down to the bottom (over the FX row)
void MeltdeckEditor::layoutRack()
{
    if (rackDrawer == nullptr || zoneArea.isEmpty()) return;
    auto a = zoneArea;   // the drawer takes the window under the top bar, whatever the layout is
    if (! isPoppedOut (ui::zTop)) a.removeFromTop (106);
    miniRow = a.removeFromTop (112);
    a.removeFromTop (8);
    const int w = miniRow.getWidth() / juce::jmax (1, minis.size());
    for (int i = 0; i < minis.size(); ++i)
        minis[i]->setBounds (miniRow.getX() + i * w, miniRow.getY(), w - (i < minis.size() - 1 ? 8 : 0), miniRow.getHeight());
    // slides up from below the board as rackT goes 0 -> 1 (eased)
    const float e = 1.f - std::pow (1.f - rackT, 3.f);
    const int y = juce::roundToInt (designH + (a.getY() - designH) * e);
    rackDrawer->setBounds (a.withY (y).withHeight (a.getHeight()));
}

void MeltdeckEditor::setRackOpen (bool open)
{
    if (rackDrawer == nullptr) return;
    rackOpen = open;
    rackBtn.setToggleState (open, juce::dontSendNotification);
    proc.apvts.state.setProperty ("rackOpen", open, nullptr);
    if (open)
    {
        for (auto* m : minis) { m->syncMode(); m->setVisible (true); m->toFront (false); }
        rackDrawer->setVisible (true);
        rackDrawer->toFront (false);
        for (auto& t : duckTags) t.setVisible (false);
        for (int i = 0; i < Params::numDecks; ++i) { cablePath[i].clear(); cableRest[i].clear(); duckTagRect[i] = {}; }
    }
    if (! isShowing())
    {
        rackT = open ? 1.f : 0.f;
        if (! open) { rackDrawer->setVisible (false); for (auto* m : minis) m->setVisible (false); }
    }
    layoutZones();
    layoutRack();
    repaintAll();
}

// The deck stack: the open deck gets the room, the others sit above / below it as slim cards, in deck order
void MeltdeckEditor::setStackFocus (int d, bool animate)
{
    stackFocus = juce::jlimit (0, (int) strips.size() - 1, d);
    proc.apvts.state.setProperty ("stackFocus", stackFocus, nullptr);
    proc.kitFocusDeck.store (stackFocus);   // MIDI kit pads play the open deck
    // where each card was: the deck that closes starts from the place of the one that opens
    std::vector<juce::Rectangle<int>> was;
    juce::Rectangle<int> freed;
    for (auto* st : strips) was.push_back (st->getBounds());
    if (strips[stackFocus]->isCollapsed()) freed = strips[stackFocus]->getBounds();
    for (int i = 0; i < strips.size(); ++i) if (i != stackFocus && ! strips[i]->isCollapsed()) { strips[i]->setCollapsed (true); was[(size_t) i] = freed; }
    if (strips[stackFocus]->isCollapsed() || deckZones[ui::zKit]->getNumChildComponents() == 0) strips[stackFocus]->setCollapsed (false);
    for (auto& z : deckZones) if (z != nullptr) z->setStrip (strips[stackFocus]);
    const auto places = cardPlaces();
    std::vector<StackAnim> next;
    size_t k = 0;
    for (int i = 0; i < strips.size(); ++i)
    {
        auto* st = strips[i];
        st->setVisible (i != stackFocus);
        const auto b = i == stackFocus ? juce::Rectangle<int>() : places[k++];
        next.push_back ({ was[(size_t) i].isEmpty() ? b : was[(size_t) i], b });
        st->setTransform ({});
        st->setBounds (b);
    }
    strips[stackFocus]->resized();
    if (! animate || ! isShowing()) { stackAnim.clear(); return; }
    stackAnim = std::move (next);
    stackAnimT0 = stackAnimLast = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (stackVb == nullptr) stackVb = std::make_unique<juce::VBlankAttachment> (this, [this] { stackAnimStep(); });
}

// A damped spring (about 3 Hz, damping 0.42): it overshoots the new size once and settles. While a deck moves fast it
// stretches along the move and gets thinner (volume kept), then squashes as it lands.
void MeltdeckEditor::stackAnimStep()
{
    if (stackAnim.empty()) return;   // idle between animations (the attachment is kept; removing it inside its own callback is not safe)
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const double t = now - stackAnimT0;
    const double w = juce::MathConstants<double>::twoPi * 3.0, z = 0.42, wd = w * std::sqrt (1.0 - z * z);
    auto spring = [&] (double tt) { return 1.0 - std::exp (-z * w * tt) * (std::cos (wd * tt) + z * w / wd * std::sin (wd * tt)); };
    const bool done = t >= 0.65 || (int) stackAnim.size() != strips.size();
    const double p = spring (t), dt = juce::jmax (1.0e-3, now - stackAnimLast);
    const double vel = (p - spring (juce::jmax (0.0, t - dt))) / dt;   // progress per second
    stackAnimLast = now;
    // + stretch (tall and thin) while it moves fast, - squash (short and wide) as it springs back
    const float sq = (float) juce::jlimit (-0.06, 0.06, vel * 0.011);
    for (int i = 0; i < strips.size() && i < (int) stackAnim.size(); ++i)
    {
        auto* st = strips[i];
        const auto& a = stackAnim[(size_t) i];
        if (a.to.isEmpty()) continue;
        if (done) { st->setTransform ({}); st->setBounds (a.to); continue; }
        const auto lerp = [p] (int x0, int x1) { return juce::roundToInt (x0 + (x1 - x0) * p); };
        st->setBounds (a.to.withPosition (lerp (a.from.getX(), a.to.getX()), lerp (a.from.getY(), a.to.getY())));
        const auto c = st->getBounds().toFloat().getCentre();
        st->setTransform (a.from == a.to ? juce::AffineTransform() : juce::AffineTransform::scale (1.f - sq * 0.3f, 1.f + sq * 0.6f, c.x, c.y));
    }
    // the open deck's containers give one small squash too
    for (int z : { (int) ui::zDeck, (int) ui::zWave, (int) ui::zScreen, (int) ui::zKit })
        if (! isPoppedOut (z))
        {
            const auto c = boxes[z]->getBounds().toFloat().getCentre();
            boxes[z]->setTransform (done ? juce::AffineTransform() : juce::AffineTransform::scale (1.f - sq * 0.12f, 1.f + sq * 0.25f, c.x, c.y));
        }
    if (done) stackAnim.clear();
}

//==============================================================================
// ---- containers ----
MeltdeckEditor* MeltdeckEditor::of (juce::Component& c)
{
    for (auto* x = &c; x != nullptr; x = x->getParentComponent())
    {
        if (auto* e = dynamic_cast<MeltdeckEditor*> (x)) return e;
        if (auto* r = dynamic_cast<ui::ZoneWindow::Root*> (x)) return &r->editor;
    }
    return nullptr;
}

void MeltdeckEditor::eachRoot (const std::function<void (juce::Component&)>& fn)
{
    fn (board);
    for (auto& w : zoneWins) if (w != nullptr) fn (w->root.box);
}

void MeltdeckEditor::repaintAll()
{
    board.repaint();
    for (auto& w : zoneWins) if (w != nullptr) w->root.repaint();
}

void MeltdeckEditor::layoutZones()
{
    const bool rack = rackOpen || rackT > 0.f;
    bool hidden[ui::numZones];
    for (int z = 0; z < ui::numZones; ++z) hidden[z] = isPoppedOut (z);
    tree.place (zoneArea, hidden, zoneRects, borders);
    for (int z = 0; z < ui::numZones; ++z)
    {
        auto& b = *boxes[z];
        b.lockedNow = ui::prefs().locked;
        if (hidden[z]) continue;
        b.setVisible (! rack || z == ui::zTop);   // the FX RACK drawer takes the place of the decks
        b.setBounds (rack && z == ui::zTop ? zoneArea.withHeight (100) : zoneRects[z]);
    }
    while (borderBars.size() < (int) borders.size())
    {
        const int i = borderBars.size();
        auto* bar = borderBars.add (new ui::ZoneBorder());
        bar->onDrag = [this, i] (int px, bool start)
        {
            if (i >= (int) borders.size()) return;
            auto& bo = borders[(size_t) i];
            bool hid[ui::numZones];
            for (int z = 0; z < ui::numZones; ++z) hid[z] = isPoppedOut (z);
            if (start)
            {
                tree.pin (*bo.a->parent, hid, zoneRects);
                const auto ra = ui::LayoutTree::bounds (*bo.a, hid, zoneRects), rb = ui::LayoutTree::bounds (*bo.b, hid, zoneRects);
                dragA = bo.row ? ra.getWidth() : ra.getHeight(); dragB = bo.row ? rb.getWidth() : rb.getHeight();
                return;
            }
            ui::LayoutTree::resize (bo, dragA, dragB, px);
            layoutZones();
        };
        bar->onDone = [this] { keepLayout(); };
        board.addAndMakeVisible (bar);
    }
    for (int i = 0; i < borderBars.size(); ++i)
    {
        auto* bar = borderBars[i];
        const bool on = i < (int) borders.size() && ! rack && ! ui::prefs().locked;
        bar->setVisible (on);
        if (on) { bar->setRow (borders[(size_t) i].row); bar->setBounds (borders[(size_t) i].r); }
    }
    board.repaint();
}

void MeltdeckEditor::layoutZoneContent (int z)
{
    if (z == ui::zTop) layoutTop();
    else if (z == ui::zCards) setStackFocus (stackFocus, false);
    else if (z == ui::zRack)
    {
        auto fr = rackHost.getLocalBounds();
        fr = fr.withHeight (juce::jmin (36, fr.getHeight()));
        rackBtn.setBounds (fr.removeFromRight (110).reduced (0, 1));
        fr.removeFromRight (6);
        if (rackStrip != nullptr) rackStrip->setBounds (fr);
    }
    else if (strips[stackFocus] != nullptr && ! strips[stackFocus]->isCollapsed()) strips[stackFocus]->layoutZone (z);
}

// the closed decks: side by side, or one under the other when the container is tall
std::vector<juce::Rectangle<int>> MeltdeckEditor::cardPlaces()
{
    std::vector<juce::Rectangle<int>> v;
    const auto r = cardsHost.getLocalBounds();
    const int n = strips.size() - 1, gap = 6;
    const bool stack = r.getWidth() < 1060 || r.getHeight() >= n * 66 + (n - 1) * gap;
    for (int i = 0; i < n; ++i)
    {
        const int h = juce::jmin (132, (r.getHeight() - (n - 1) * gap) / n), w = (r.getWidth() - (n - 1) * gap) / n;
        v.push_back (stack ? juce::Rectangle<int> (0, i * (h + gap), r.getWidth(), h) : juce::Rectangle<int> (i * (w + gap), 0, w, r.getHeight()));
    }
    return v;
}

void MeltdeckEditor::keepLayout()
{
    ui::prefs().layout = tree.text();
    if (winsRestored || ! isShowing())
    {
        ui::prefs().windows.clear();
        for (int z = 0; z < ui::numZones; ++z) if (zoneWins[z] != nullptr) ui::prefs().windows[z] = zoneWins[z]->getBounds();
    }
    ui::prefs().keep();
}

void MeltdeckEditor::dragZone (int zone, juce::Point<int> sp, bool released)
{
    int over = -1;
    const auto p = board.getLocalPoint (nullptr, sp);
    for (int z = 0; z < ui::numZones; ++z) if (! isPoppedOut (z) && boxes[z]->isVisible() && boxes[z]->getBounds().contains (p)) over = z;
    for (int z = 0; z < ui::numZones; ++z) boxes[z]->setHot (! released && (z == over || z == zone));
    const bool outside = ! getLocalBounds().contains (getLocalPoint (nullptr, sp));
    status.setText (outside ? juce::String (ui::zoneNames[zone]) + ": let go to give it its own window"
                    : over >= 0 && over != zone ? juce::String (ui::zoneNames[zone]) + " and " + ui::zoneNames[over] + " change places" : juce::String (ui::zoneNames[zone]) + ": drag it onto another container, or out of the window",
                    juce::dontSendNotification);
    if (! released) return;
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MeltdeckEditor> (this), zone, over, outside, sp]
    {
        if (safe == nullptr) return;
        if (outside)
        {
            const auto b = safe->localAreaToGlobal (safe->getLocalArea (safe->boxes[zone].get(), safe->boxes[zone]->getLocalBounds()));
            safe->popOut (zone, b.withPosition (sp.translated (-40, -10)));
        }
        else if (over >= 0 && over != zone) safe->swapZones (zone, over);
    });
}

void MeltdeckEditor::popOut (int z, juce::Rectangle<int> sb)
{
    if (z < 0 || z >= ui::numZones || isPoppedOut (z)) return;
    if (rackOpen) setRackOpen (false);
    if (sb.isEmpty())
    {
        sb = localAreaToGlobal (getLocalArea (boxes[z].get(), boxes[z]->getLocalBounds())).translated (30, 30);
        // a second screen: there, as large as it fits
        const auto& ds = juce::Desktop::getInstance().getDisplays();
        const auto* mine = ds.getDisplayForRect (getScreenBounds());
        for (auto& d : ds.displays) if (mine != nullptr && d.totalArea != mine->totalArea) { sb = d.userArea.reduced (40); if (ui::zoneIsBar (z)) sb.setHeight (juce::jmin (sb.getHeight(), 200)); break; }
    }
    sb.setSize (juce::jmax (260, sb.getWidth()), juce::jmax (80, sb.getHeight()));
    // a screen that is gone: come back to one that is there
    if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (sb))
        if (! d->userArea.contains (sb.getPosition().translated (60, 5))) sb = sb.withSize (juce::jmin (sb.getWidth(), d->userArea.getWidth()), juce::jmin (sb.getHeight(), d->userArea.getHeight() - 30)).constrainedWithin (d->userArea.withTrimmedTop (30));
    auto& b = *boxes[z];
    b.setVisible (true);
    b.setTransform ({});
    b.setHot (false);
    b.windowed = true;
    auto w = std::make_unique<ui::ZoneWindow> (*this, b, lnf);
    w->root.guard.onParamMenu = rcGuard.onParamMenu;
    w->root.onKey = [this] (const juce::KeyPress& k) { return keyPressed (k); };
    w->root.onKeyState = [this] (bool down) { return keyStateChanged (down); };
    w->root.addMouseListener (this, true);   // MIDI learn
    w->setBounds (sb);
    w->onClose = [this, z] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MeltdeckEditor> (this), z] { if (safe != nullptr) safe->dock (z); }); };
    zoneWins[z] = std::move (w);
    zoneWins[z]->onMoved = [this] { winsMoved = true; };
    if (isShowing()) zoneWins[z]->setVisible (true);
    layoutZones();
    keepLayout();
}

void MeltdeckEditor::dock (int z, bool keep)
{
    if (! isPoppedOut (z)) return;
    releaseAllKeys();
    zoneWins[z]->root.removeMouseListener (this);
    auto& b = *boxes[z];
    b.windowed = false;
    board.addAndMakeVisible (b);
    zoneWins[z].reset();
    if (! keep) return;
    layoutZones();
    b.relayout();
    keepLayout();
}

int MeltdeckEditor::deckAt (juce::Point<int> sp)
{
    for (int i = 0; i < strips.size(); ++i)
        if (i != stackFocus && strips[i]->getLocalBounds().contains (strips[i]->getLocalPoint (nullptr, sp))) return i;
    for (auto& b : boxes) if (b->isDeckZone() && b->getLocalBounds().contains (b->getLocalPoint (nullptr, sp))) return stackFocus;
    return -1;
}

bool MeltdeckEditor::setLayoutText (const juce::String& t)
{
    if (! tree.set (t)) return false;
    for (int z = 0; z < ui::numZones; ++z) dock (z);
    keepLayout();
    layoutZones();
    return true;
}

void MeltdeckEditor::prefsApplied()
{
    const auto wins = ui::prefs().windows;
    for (int z = 0; z < ui::numZones; ++z) if (isPoppedOut (z)) { zoneWins[z]->onMoved = nullptr; dock (z, false); }
    if (! tree.set (ui::prefs().layout)) tree.set (ui::LayoutTree::defaultText());
    bool recolour = false;
    for (int d = 0; d < 4; ++d) { recolour |= ui::deckCol[d] != ui::prefs().deckC[d]; ui::deckCol[d] = ui::prefs().deckC[d]; }
    if (recolour)
    {
        if (rackOpen) setRackOpen (false);
        rackT = 0.f;
        buildDecks();
        collectWatched();
        setStackFocus (stackFocus, false);
        applySkin();
    }
    layoutBoard();
    for (auto& w : wins) popOut (w.first, w.second);
    for (auto* st : strips) { st->setZoom (ui::prefs().zoomBars); st->kit()->prefsChanged(); }
    repaintAll();
}

void MeltdeckEditor::applyProfile (const juce::File& f)
{
    const bool ok = ui::prefs().load (f);
    if (ok) { prefsApplied(); ui::prefs().keep(); }
    status.setText (ok ? "Profile: " + f.getFileNameWithoutExtension() : "Couldn't read the profile " + f.getFileName(), juce::dontSendNotification);
}

void MeltdeckEditor::askProfileName()
{
    auto* w = new juce::AlertWindow ("Save profile", "The layout, own windows, colours, rank order and zoom.", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", "My layout", {});
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MeltdeckEditor> (this), w] (int r)
    {
        auto n = juce::File::createLegalFileName (w->getTextEditorContents ("name").trim()).substring (0, 60);
        if (safe == nullptr || r != 1 || n.isEmpty()) return;
        if (n.equalsIgnoreCase ("Current")) n << " 1";
        safe->keepLayout();
        const auto f = ui::UiPrefs::folder().getChildFile (n + ".xml");
        auto save = [safe, f, n] { if (safe != nullptr) safe->status.setText (ui::prefs().save (f) ? "Profile saved: " + n : "Could not save the profile " + n, juce::dontSendNotification); };
        if (! f.existsAsFile()) { save(); return; }
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Replace " + n + "?", "A profile with this name is there already.", "Replace", "Cancel", safe.getComponent(),
                                            juce::ModalCallbackFunction::create ([save] (int ok) { if (ok == 1) save(); }));
    }), true);
}

void MeltdeckEditor::zoneMenu (int z)
{
    juce::PopupMenu m;
    auto safe = juce::Component::SafePointer<MeltdeckEditor> (this);
    const bool free = ! ui::prefs().locked;
    m.addSectionHeader (ui::zoneNames[z]);
    m.addItem (isPoppedOut (z) ? "Back in the main window" : "Own window", free, false, [safe, z] { if (safe != nullptr) { if (safe->isPoppedOut (z)) safe->dock (z); else safe->popOut (z); } });
    juce::PopupMenu sw;
    for (int q = 0; q < ui::numZones; ++q) if (q != z && ! isPoppedOut (q)) sw.addItem (ui::zoneNames[q], [safe, z, q] { if (safe != nullptr) safe->swapZones (z, q); });
    m.addSubMenu ("Change places with", sw, free && ! isPoppedOut (z));
    m.addSeparator();
    m.addItem ("Lock the layout", true, ! free, [safe] { if (safe != nullptr) { ui::prefs().locked = ! ui::prefs().locked; ui::prefs().keep(); safe->layoutZones(); } });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

namespace
{
struct DeckColourPicker : public juce::Component
{
    DeckColourPicker (juce::Colour c, std::function<void (juce::Colour)> done) : onDone (std::move (done))
    {
        sel.setCurrentColour (c);
        addAndMakeVisible (sel); addAndMakeVisible (use);
        use.onClick = [this] { auto fn = onDone; const auto c2 = sel.getCurrentColour().withAlpha (1.f); if (auto* b = findParentComponentOfClass<juce::CallOutBox>()) b->dismiss(); fn (c2); };
        setSize (300, 350);
    }
    void resized() override { auto r = getLocalBounds(); use.setBounds (r.removeFromBottom (28).reduced (4, 1)); sel.setBounds (r); }
    juce::ColourSelector sel { juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour | juce::ColourSelector::showColourspace };
    juce::TextButton use { "USE THIS COLOUR" };
    std::function<void (juce::Colour)> onDone;
};
}

void MeltdeckEditor::showLayoutMenu()
{
    auto safe = juce::Component::SafePointer<MeltdeckEditor> (this);
    auto run = [safe] (std::function<void (MeltdeckEditor&)> fn) { return [safe, fn] { if (safe != nullptr) fn (*safe); }; };
    juce::PopupMenu m, del, cols, rk2, win;
    auto files = ui::UiPrefs::folder().findChildFiles (juce::File::findFiles, false, "*.xml");
    files.sort();
    m.addSectionHeader ("MY PROFILES");
    int n = 0;
    for (auto& f : files)
        if (f.getFileNameWithoutExtension() != "Current")
        {
            ++n;
            m.addItem (f.getFileNameWithoutExtension(), run ([f] (MeltdeckEditor& e) { e.applyProfile (f); }));
            del.addItem (f.getFileNameWithoutExtension(), run ([f] (MeltdeckEditor& e) { e.status.setText (f.moveToTrash() ? "Profile moved to the Trash: " + f.getFileNameWithoutExtension() : juce::String ("Could not delete the profile"), juce::dontSendNotification); }));
        }
    if (n == 0) m.addItem (-1, "(none yet)", false);
    m.addItem ("Save this as a profile...", run ([] (MeltdeckEditor& e) { e.askProfileName(); }));
    m.addSubMenu ("Delete a profile", del, n > 0);
    m.addItem ("Show the profiles folder", [] { ui::UiPrefs::folder().createDirectory(); ui::UiPrefs::folder().revealToUser(); });
    m.addSectionHeader ("TEMPLATES");
    const bool free = ! ui::prefs().locked;
    const std::pair<const char*, const char*> ts[] { { "Wide grid (default)", ui::LayoutTree::defaultText() }, { "Kit on top", ui::LayoutTree::kitFirstText() }, { "Classic (screen on the right, decks stacked)", ui::LayoutTree::classicText() } };
    for (auto& t : ts) m.addItem (t.first, free, tree.text() == t.second, run ([x = juce::String (t.second)] (MeltdeckEditor& e) { e.setLayoutText (x); }));
    m.addSectionHeader ("CONTAINERS");
    m.addItem ("Lock the layout", true, ui::prefs().locked, run ([] (MeltdeckEditor& e) { ui::prefs().locked = ! ui::prefs().locked; ui::prefs().keep(); e.layoutZones(); }));
    for (int z = 0; z < ui::numZones; ++z) win.addItem (ui::zoneNames[z], free, isPoppedOut (z), run ([z] (MeltdeckEditor& e) { if (e.isPoppedOut (z)) e.dock (z); else e.popOut (z); }));
    m.addSubMenu ("Own window", win);
    m.addSectionHeader ("KIT RANKS AND COLOURS");
    auto ranksChanged = [] (MeltdeckEditor& e) { ui::prefs().keep(); for (auto* st : e.strips) st->kit()->prefsChanged(); };
    m.addItem ("Big ranks (scroll the list)", true, ui::prefs().bigRows, run ([ranksChanged] (MeltdeckEditor& e) { ui::prefs().bigRows = ! ui::prefs().bigRows; ranksChanged (e); }));
    auto palette = [&] (const char* name, std::function<juce::Colour (int)> fn)
    { cols.addItem (name, run ([fn, ranksChanged] (MeltdeckEditor& e) { for (int r = 0; r < bd::numRows; ++r) ui::prefs().rowCol[r] = fn (r); ++ui::prefs().gen; ranksChanged (e); })); };
    cols.addSectionHeader ("EVERY RANK");
    palette ("Default (low = red, high = yellow)", [] (int r) { return ui::UiPrefs::defaultColours()[r]; });
    palette ("Rainbow", [] (int r) { return juce::Colour::fromHSV ((float) r / bd::numRows * 0.92f, 0.72f, 1.f, 1.f); });
    palette ("Cool", [] (int r) { return juce::Colour::fromHSV (0.42f + (float) r / bd::numRows * 0.42f, 0.62f, 1.f, 1.f); });
    palette ("By family (bass, drums, music, voice)", [] (int r)
    {
        const float h = r == bd::sub || r == bd::midb || r == bd::bass ? 0.78f : r == bd::notes || r == bd::uniq ? 0.56f : r == bd::vox || r == bd::adlib ? 0.38f : r == bd::fill || r == bd::brk ? 0.95f : 0.08f;
        return juce::Colour::fromHSV (h, 0.45f + 0.12f * (r % 4), 1.f - 0.06f * (r % 3), 1.f);
    });
    cols.addSectionHeader ("DECKS");
    for (int d = 0; d < 4; ++d)
        cols.addColouredItem (5000 + d, "Deck " + juce::String (d + 1) + "...", ui::prefs().deckC[d]);
    cols.addItem ("Default deck colours", run ([] (MeltdeckEditor& e) { const ui::UiPrefs def; std::copy (def.deckC, def.deckC + 4, ui::prefs().deckC); ui::prefs().keep(); e.keepLayout(); e.prefsApplied(); }));
    m.addSubMenu ("Colours", cols);
    m.addItem ("Default rank order", free, false, run ([ranksChanged] (MeltdeckEditor& e) { ui::prefs().resetOrder(); ranksChanged (e); }));
    m.addItem (-2, "(drag a rank's grip to move it; right-click it for its colour)", false);
    m.addSeparator();
    m.addItem ("Everything back to default", run ([] (MeltdeckEditor& e) { const int g = ui::prefs().gen; ui::prefs() = ui::UiPrefs(); ui::prefs().gen = g + 1; e.prefsApplied(); ui::prefs().keep(); }));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&layoutBtn), [safe] (int res)
    {
        if (safe == nullptr || res < 5000 || res > 5003) return;
        const int d = res - 5000;
        juce::CallOutBox::launchAsynchronously (guardedPopup (std::make_unique<DeckColourPicker> (ui::prefs().deckC[d], [safe, d] (juce::Colour c)
        {
            // (the decks are made again in their new colours: not inside this click)
            juce::MessageManager::callAsync ([safe, d, c] { if (safe != nullptr) { safe->keepLayout(); ui::prefs().deckC[d] = c; safe->prefsApplied(); ui::prefs().keep(); } });
        })), safe->localAreaToGlobal (safe->getLocalArea (&safe->layoutBtn, safe->layoutBtn.getLocalBounds())), nullptr);
    });
}

// A cable being dragged out of a socket: drop it on a deck (anywhere on its plate) or on the top bar (master)
void MeltdeckEditor::wire (bool fromFx, int index, juce::Point<int> screenPos, bool released)
{
    const auto p = board.getLocalPoint (nullptr, screenPos).toFloat();
    if (! released)
    {
        wireLive = true; wireFx = fromFx; wireSrc = index; wireEnd = p;
        repaintAll();
        return;
    }
    wireLive = false;
    int dest = -1;
    dest = deckAt (screenPos);
    const bool master = topPlate.getLocalBounds().contains (topPlate.getLocalPoint (nullptr, screenPos)) || (! fromFx && dest == index);
    auto setRoute = [this, index] (int v)
    { if (auto* prm = proc.apvts.getParameter (Params::d (index, "route"))) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) v)); };
    if (fromFx)
    {
        if (master) fxUnits[index]->toggleTarget (0);
        else if (dest >= 0) fxUnits[index]->toggleTarget (dest + 1);
    }
    else if (master) setRoute (0);
    else if (dest >= 0)
    {
        // refuse a loop (deck 1 -> 2 -> 1): it would have nowhere to go
        bool loop = false;
        for (int j = dest, k = 0; j >= 0 && k <= Params::numDecks; ++k)
        {
            if (j == index) { loop = true; break; }
            const int nx = (int) proc.apvts.getRawParameterValue (Params::d (j, "route"))->load() - 1;
            j = (nx == j) ? -1 : nx;
        }
        if (loop) status.setText ("Can't route deck " + juce::String (index + 1) + " into deck " + juce::String (dest + 1) + ": that makes a loop",
                                  juce::dontSendNotification);
        else setRoute (dest + 1);
    }
    repaintAll();
}

// the two control points of a cable. It hangs out to the right of the sockets, like a patch cable; between two cards that
// are side by side it goes up through the gap over them, so it does not lie on their controls
static void cableCurve (juce::Point<float> a, juce::Point<float> b, juce::Point<float>& c1, juce::Point<float>& c2)
{
    const float reach = juce::jlimit (40.f, 160.f, std::abs (b.y - a.y) * 0.45f + 30.f);
    if (std::abs (b.y - a.y) < 40.f && std::abs (b.x - a.x) > 120.f) { const float in = (b.x - a.x) * 0.06f; c1 = { a.x + in, a.y - 36.f }; c2 = { b.x - in, b.y - 36.f }; return; }
    c1 = { a.x + reach, a.y + 18.f }; c2 = { b.x + reach, b.y - 18.f };
}

juce::Path MeltdeckEditor::bentCable (juce::Point<float> a, juce::Point<float> b, float amount) const
{
    juce::Point<float> c1, c2;
    cableCurve (a, b, c1, c2);
    juce::Path p;
    if (amount < 0.002f)
    {
        p.startNewSubPath (a);
        p.cubicTo (c1, c2, b);
        return p;
    }
    // bent: every point inside the ring around the mouse is pushed out to its edge (the sockets stay put)
    constexpr int n = 96;
    for (int s = 0; s <= n; ++s)
    {
        const float t = (float) s / n, u = 1.f - t;
        auto q = a * (u * u * u) + c1 * (3.f * u * u * t) + c2 * (3.f * u * t * t) + b * (t * t * t);
        const auto v = q - repelAt;
        const float d = v.getDistanceFromOrigin();
        if (d < repelR)
        {
            const float pin = juce::jlimit (0.f, 1.f, juce::jmin (t, u) * 8.f);
            const auto dir = d > 0.5f ? v / d : juce::Point<float> (1.f, 0.f);
            const float k = 1.f - d / repelR;
            q += dir * ((repelR - d) * amount * pin * (1.f - 0.15f * k * k));
        }
        if (s == 0) p.startNewSubPath (q); else p.lineTo (q);
    }
    return p;
}

void MeltdeckEditor::tickCables()
{
    const auto m = board.getMouseXYRelative().toFloat();
    const bool shift = juce::ModifierKeys::currentModifiers.isShiftDown();
    bool moved = m.getDistanceFrom (repelAt) > 0.5f;
    juce::Rectangle<float> dirty;
    for (int i = 0; i < Params::numDecks; ++i)
    {
        float target = 0.f;
        if (! cableRest[i].isEmpty() && ! shift && ! wireLive)
        {
            juce::Point<float> near;
            cableRest[i].getNearestPoint (m, near);
            target = near.getDistanceFrom (m) < repelR + 24.f ? 1.f : 0.f;
        }
        const float was = cableRepel[i];
        cableRepel[i] += (target - cableRepel[i]) * 0.35f;
        if (std::abs (cableRepel[i] - target) < 0.01f) cableRepel[i] = target;
        if (! cableRest[i].isEmpty() && (std::abs (cableRepel[i] - was) > 0.001f || (cableRepel[i] > 0.f && moved)))
            dirty = dirty.isEmpty() ? cableRest[i].getBounds() : dirty.getUnion (cableRest[i].getBounds());
        // DUCK tag: leans toward the mouse when it is near (and holds still once the mouse is on it)
        auto& t = duckTags[i];
        if (! duckTagRect[i].isEmpty() && ! t.dragging && ! t.isMouseOverOrDragging())
        {
            const auto c = duckTagRect[i].getCentre();
            const auto v = m - c;
            const float d = v.getDistanceFromOrigin();
            juce::Point<float> want;
            if (d < 110.f)
            {
                want = v * 0.6f;
                if (const float l = want.getDistanceFromOrigin(); l > 46.f) want = want * (46.f / l);
            }
            const auto old = tagOff[i];
            tagOff[i] += (want - tagOff[i]) * 0.4f;
            if (tagOff[i].getDistanceFrom (want) < 0.3f) tagOff[i] = want;
            if (tagOff[i].getDistanceFrom (old) > 0.05f)
            {
                const auto r = duckTagRect[i].getUnion (duckTagRect[i] + old).getUnion (duckTagRect[i] + tagOff[i]);
                dirty = dirty.isEmpty() ? r : dirty.getUnion (r);
            }
        }
        else if (duckTagRect[i].isEmpty()) tagOff[i] = {};
    }
    repelAt = m;
    if (! dirty.isEmpty()) board.repaint (dirty.expanded (repelR + 12.f).getSmallestIntegerContainer());
}

void MeltdeckEditor::drawCables (juce::Graphics& g)
{
    if (rackOpen || rackT > 0.f) return;   // the decks are MiniDecks: no sockets to run cables between
    auto socket = [this] (ui::RouteJack& j) { return board.getLocalPoint (&j, j.socketCentre()); };
    auto stroke = [&g] (const juce::Path& p, juce::Colour c, bool live)
    {
        g.setColour (ui::ck::inkC.withAlpha (0.85f));
        g.strokePath (p, juce::PathStrokeType (live ? 5.f : 6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        ui::ck::glowStroke (g, p, c, live ? 1.8f : 2.4f, live ? 0.7f : 1.f);
    };
    auto cable = [&] (juce::Point<float> a, juce::Point<float> b, juce::Colour c, bool live) { stroke (bentCable (a, b, 0.f), c, live); };
    auto onBoard = [this] (ui::RouteJack& j) { return board.isParentOf (&j) && j.isShowing() == board.isShowing(); };
    for (int i = 0; i < strips.size(); ++i)
        if (const int d = proc.routeOf (i); d >= 0)
        {
            if (! onBoard (strips[i]->outJack) || ! onBoard (strips[d]->outJack))   // an end is in its own window: no cable (the OUT label still names the deck)
            { cablePath[i].clear(); cableRest[i].clear(); duckTagRect[i] = {}; continue; }
            const auto a = socket (strips[i]->outJack), b = socket (strips[d]->outJack);
            cableRest[i] = bentCable (a, b, 0.f);
            cablePath[i] = bentCable (a, b, cableRepel[i]);
            stroke (cablePath[i], ui::deckCol[i], false);   // the colour of the deck it comes from
            // duck signal: the source is pressed under the target. The cable flares with the gain reduction.
            const float gr = -proc.uiDuckDb[i].load();
            const bool duckOn = proc.apvts.getRawParameterValue (Params::d (i, "duck"))->load() > 0.001f;
            if (! duckOn) duckTagRect[i] = {};
            if (duckOn)
            {
                const float k = juce::jlimit (0.f, 1.f, gr / 12.f);
                const float reach = juce::jlimit (40.f, 160.f, std::abs (b.y - a.y) * 0.45f + 30.f);
                juce::Point<float> mid ((a.x + b.x) * 0.5f + reach * 0.75f, (a.y + b.y) * 0.5f);
                {
                    // rest the tag on a seam between two racks (the gap between deck plates) where the cable crosses it,
                    // so it never covers a title or a control
                    juce::Point<float> c1, c2;
                    cableCurve (a, b, c1, c2);
                    auto bez = [&] (float t)
                    {
                        const float u = 1.f - t;
                        return a * (u * u * u) + c1 * (3.f * u * u * t) + c2 * (3.f * u * t * t) + b * (t * t * t);
                    };
                    float bestY = -1.f, bestD = 1.0e9f;
                    for (auto& bo : borders)
                    {
                        if (bo.row) continue;
                        const float sy = bo.r.toFloat().getCentreY();
                        if (sy < juce::jmin (a.y, b.y) || sy > juce::jmax (a.y, b.y)) continue;
                        if (const float dd = std::abs (sy - mid.y); dd < bestD) { bestD = dd; bestY = sy; }
                    }
                    if (std::abs (b.y - a.y) < 40.f && std::abs (b.x - a.x) > 120.f) mid = bez (0.5f).translated (-37.f, 0.f);
                    else if (bestY >= 0.f)
                    {
                        juce::Point<float> hit = bez (0.5f);
                        float hd = 1.0e9f;
                        for (int s2 = 0; s2 <= 64; ++s2)
                            if (const auto q = bez ((float) s2 / 64.f); std::abs (q.y - bestY) < hd) { hd = std::abs (q.y - bestY); hit = q; }
                        mid = { hit.x + 8.f, bestY };
                    }
                }
                if (k > 0.02f)
                    ui::ck::glowStroke (g, cablePath[i], ui::deckCol[i], 1.f + 4.f * k, 0.25f + 0.6f * k);
                // the tag: drag up / down for the amount (while dragging it shows the amount)
                const float amt = proc.apvts.getRawParameterValue (Params::d (i, "duck"))->load();
                const uint32_t rm = proc.duckRowMask[i].load();
                const juce::String under = rm == 0 ? juce::String() : (juce::isPowerOfTwo (rm) ? juce::String (" ") + bd::rowNames[juce::findHighestSetBit (rm)]
                                                                                              : " " + juce::String (juce::countNumberOfBits (rm)) + " ROWS");
                const juce::String txt = duckTags[i].dragging ? "DUCK " + juce::String (juce::roundToInt (amt * 100.f)) + "%"
                                       : "DUCK" + under + " " + (gr >= 0.5f ? "-" + juce::String (gr, 1) + "dB" : juce::String ("ready"));
                g.setFont (bold (10.f));
                juce::Rectangle<float> r (mid.x - 4.f, mid.y - 8.f, juce::jmax (82.f, 16.f + 6.4f * (float) txt.length()), 16.f);
                if (r.getRight() > (float) board.getWidth() - 4.f) r.setX ((float) board.getWidth() - 4.f - r.getWidth());
                duckTagRect[i] = r;   // its resting place (on the cable); drawn where the mouse pulls it
                if (tagOff[i].getDistanceFromOrigin() > 2.f)
                {
                    g.setColour (ui::deckCol[i].withAlpha (0.55f));
                    g.drawLine ({ r.getCentre(), r.getCentre() + tagOff[i] }, 1.2f);   // a short leash back to the cable
                }
                r += tagOff[i];
                g.setColour (ui::ck::inkC.withAlpha (0.85f)); g.fillRoundedRectangle (r, 4.f);
                g.setColour (ui::deckCol[i].withAlpha (0.6f + 0.4f * k)); g.drawRoundedRectangle (r, 4.f, 1.f);
                fitText (g, txt, r, juce::Justification::centred);
            }
        }
    for (int i = 0; i < Params::numDecks; ++i)
        if (proc.routeOf (i) < 0) { duckTagRect[i] = {}; cablePath[i].clear(); cableRest[i].clear(); }
    if (wireLive && wireSrc >= 0)
    {
        auto& j = wireFx ? fxUnits[wireSrc]->outJack : strips[wireSrc]->outJack;
        cable (socket (j), wireEnd, j.col, true);
    }
}

// right-click the DUCK tag: duck under the whole target deck, or only some of its kit rows
void MeltdeckEditor::duckRowsMenu (int i)
{
    const int d = proc.routeOf (i);
    if (d < 0) return;
    const uint32_t m = proc.duckRowMask[i].load();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Deck " + juce::String (i + 1) + " ducks under deck " + juce::String (d + 1) + ":");
    menu.addItem (1, "The whole track (loop + kit)", true, m == 0);
    menu.addSeparator();
    menu.addSectionHeader ("...or only these kit rows (tick one or more)");
    for (int r = 0; r < bd::numRows; ++r)
    {
        juce::PopupMenu::Item it (bd::rowNames[r]);
        it.itemID = 100 + r; it.isTicked = ((m >> r) & 1u) != 0; it.colour = kitRowCol[r];
        menu.addItem (it);
    }
    menu.addSeparator();
    menu.addItem (2, "Drums (kick, snare, clap, perc, hat, cymbal)");
    menu.addItem (3, "Low end (sub bass, kick, mid bass, bassline)");
    menu.addSeparator();
    menu.addItem (4, "Unplug this cable (deck " + juce::String (i + 1) + " back to the master)");
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, i] (int res)
    {
        if (res <= 0) return;
        if (res == 4) { if (cableHit.cut) cableHit.cut (i); return; }
        uint32_t mm = proc.duckRowMask[i].load();
        if (res == 1) mm = 0;
        else if (res == 2) mm = (1u << bd::kick) | (1u << bd::snare) | (1u << bd::clap) | (1u << bd::perc) | (1u << bd::hat) | (1u << bd::cym);
        else if (res == 3) mm = (1u << bd::sub) | (1u << bd::kick) | (1u << bd::midb) | (1u << bd::bass);
        else if (res >= 100) mm ^= 1u << (res - 100);
        proc.setDuckRows (i, mm);
        repaintAll();
    });
}

void MeltdeckEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto pos = e.getEventRelativeTo (this).position;
    skin.holoX = juce::jlimit (0.f, 1.f, pos.x / (float) juce::jmax (1, getWidth()));
}

void MeltdeckEditor::mouseDown (const juce::MouseEvent& e)
{
    if (! proc.learnMode.load() || e.mods.isPopupMenu()) return;
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
    {
        if (c->getProperties().contains ("lt"))
        {
            const int t = (int) c->getProperties()["lt"];
            if (t >= 0) { proc.setLearnTarget (t); repaintAll(); }
            return;
        }
    }
}

// Writes the manual that's built into the app/plugin next to the recordings and opens it in the browser
static void openManual()
{
    auto f = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SIIIIQ/SIIIIQ Manual.html");
    f.getParentDirectory().createDirectory();
    f.replaceWithData (BinaryData::Manual_html, (size_t) BinaryData::Manual_htmlSize);
    f.startAsProcess();
}

void MeltdeckEditor::saveProgress (bool saveAs)
{
    if (! saveAs)
    {
        const bool ok = proc.saveNow();
        status.setText (ok ? "Saved " + proc.autosaveFile.getFileNameWithoutExtension() + "  (" + juce::Time::getCurrentTime().formatted ("%H:%M:%S") + ")"
                           : juce::String ("Could not save the session"), juce::dontSendNotification);
        lastAutosave = juce::Time::getMillisecondCounterHiRes() * 0.001;
        return;
    }
    chooser = std::make_unique<juce::FileChooser> ("Save session", MeltdeckProcessor::sessionsFolder().getChildFile ("My session.siiq"), "*.siiq");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension ("siiq");
        if (proc.saveSession (f)) { proc.autosaveFile = f; status.setText ("Saved " + f.getFileNameWithoutExtension(), juce::dontSendNotification); }
    });
}

void MeltdeckEditor::doUndo (bool isRedo)
{
    const bool ok = isRedo ? proc.redo() : proc.undo();
    status.setText (ok ? (isRedo ? "Redo" : "Undo") : (isRedo ? "Nothing to redo" : "Nothing to undo"), juce::dontSendNotification);
    repaintAll();
}

// UPDATES: ask GitHub for the newest release; when it is newer than this app, prompt (GET IT / LATER / SKIP).
// manual = the user pressed CHECK FOR UPDATES (always answer, even "you have the newest").
// The standalone settings keep: siiqUpdateAuto (check at launch, default on), siiqUpdateSkip (a version to skip).
juce::PropertiesFile* updateSettings()
{
   #if JucePlugin_Build_Standalone
    if (auto* h = juce::StandalonePluginHolder::getInstance()) return dynamic_cast<juce::PropertiesFile*> (h->settings.get());
   #endif
    return nullptr;
}

void runUpdateCheck (juce::Component* parent, bool manual)
{
    juce::Component::SafePointer<juce::Component> safe (parent);
    juce::Thread::launch ([safe, manual]
    {
        auto r = upd::fetchLatest();
        juce::MessageManager::callAsync ([safe, manual, r]
        {
            auto* parentC = safe.getComponent();
            if (manual && parentC == nullptr) return;
            auto* st = updateSettings();
            if (! r.ok)
            {
                if (manual) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Updates",
                                "Couldn't check for updates: " + r.error + ".", "OK", parentC);
                return;
            }
            const auto cur = upd::currentVersion();
            if (upd::compare (r.tag, cur) <= 0)
            {
                if (manual) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Updates",
                                "You have the newest SIIIIQ (" + cur + ").", "OK", parentC);
                return;
            }
            if (! manual && st != nullptr && st->getValue ("siiqUpdateSkip") == r.tag) return;
            auto notes = r.notes.trim();
            if (notes.length() > 600) notes = notes.substring (0, 600) + "...";
            juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::InfoIcon, "SIIIIQ " + r.tag + " is available",
                "You have " + cur + ".\n\n" + notes + "\n\nGET IT opens the download on GitHub. Your sessions and settings stay.",
                "Get it", "Skip this version", "Later", parentC,
                juce::ModalCallbackFunction::create ([r] (int res)
                {
                    if (res == 1) juce::URL (r.zipUrl.isNotEmpty() ? r.zipUrl : r.url).launchInDefaultBrowser();
                    else if (res == 2) if (auto* s = updateSettings()) { s->setValue ("siiqUpdateSkip", r.tag); s->saveIfNeeded(); }
                }));
        });
    });
}

void MeltdeckEditor::offerCrashRestore()
{
    auto files = MeltdeckProcessor::sessionsFolder().findChildFiles (juce::File::findFiles, false, "*.siiq");
    if (files.isEmpty()) return;
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    const auto f = files[0];
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "SIIIIQ did not close normally",
        "Open your last autosave?\n\n" + f.getFileNameWithoutExtension() + "\nsaved " + f.getLastModificationTime().formatted ("%d %b %H:%M:%S"),
        "Open it", "Not now", this,
        juce::ModalCallbackFunction::create ([this, f] (int r)
        {
            if (r == 1 && f.existsAsFile())
                status.setText (proc.loadSession (f) ? "Restored " + f.getFileNameWithoutExtension() : juce::String ("Couldn't read that session"), juce::dontSendNotification);
        }));
}

//==============================================================================
// MATRIX ADMIN: every setting of the app in one list (search, edit, reset), plus the settings as a readable
// XML file you can save, edit and load, and the source code that ships inside the app.
namespace
{
const juce::Colour mxGreen (0xff3cff7a), mxDim (0xff1d7a3e), mxBg (0xff020604);

class MatrixRow : public juce::Component
{
public:
    explicit MatrixRow (MeltdeckProcessor& p) : proc (p)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &name, &slider, &combo, &toggle, &reset }) addChildComponent (c);
        name.setColour (juce::Label::textColourId, mxGreen);
        name.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.f, juce::Font::plain));
        slider.setSliderStyle (juce::Slider::LinearBar);
        slider.setColour (juce::Slider::trackColourId, mxDim);
        slider.setColour (juce::Slider::textBoxTextColourId, mxGreen);
        slider.setColour (juce::Slider::backgroundColourId, juce::Colours::black);
        combo.setColour (juce::ComboBox::backgroundColourId, juce::Colours::black);
        combo.setColour (juce::ComboBox::textColourId, mxGreen);
        combo.setColour (juce::ComboBox::outlineColourId, mxDim);
        toggle.setColour (juce::ToggleButton::textColourId, mxGreen);
        toggle.setColour (juce::ToggleButton::tickColourId, mxGreen);
        reset.setButtonText ("DEF");
        reset.setColour (juce::TextButton::buttonColourId, juce::Colours::black);
        reset.setColour (juce::TextButton::textColourOffId, mxGreen);
        reset.onClick = [this] { if (param != nullptr) param->setValueNotifyingHost (param->getDefaultValue()); };
        name.setVisible (true); reset.setVisible (true);
    }
    void setParam (juce::RangedAudioParameter* p)
    {
        if (p == param) return;
        param = p;
        sa.reset(); ca.reset(); ba.reset();
        slider.setVisible (false); combo.setVisible (false); toggle.setVisible (false);
        if (p == nullptr) return;
        name.setText (p->getName (64) + "   [" + p->getParameterID() + "]", juce::dontSendNotification);
        if (auto* b = dynamic_cast<juce::AudioParameterBool*> (p)) { toggle.setVisible (true); ba = std::make_unique<juce::ButtonParameterAttachment> (*b, toggle); }
        else if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            combo.clear (juce::dontSendNotification);
            combo.addItemList (c->choices, 1);
            combo.setVisible (true);
            ca = std::make_unique<juce::ComboBoxParameterAttachment> (*c, combo);
        }
        else { slider.setVisible (true); sa = std::make_unique<juce::SliderParameterAttachment> (*p, slider); }
        resized();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 2);
        reset.setBounds (r.removeFromRight (40));
        r.removeFromRight (6);
        auto ctl = r.removeFromRight (juce::jmin (260, r.getWidth() / 2));
        slider.setBounds (ctl); combo.setBounds (ctl); toggle.setBounds (ctl);
        name.setBounds (r);
    }
    void paint (juce::Graphics& g) override { g.setColour (mxDim.withAlpha (0.35f)); g.drawHorizontalLine (getHeight() - 1, 0.f, (float) getWidth()); }
private:
    MeltdeckProcessor& proc;
    juce::RangedAudioParameter* param = nullptr;
    juce::Label name;
    juce::Slider slider;
    juce::ComboBox combo;
    juce::ToggleButton toggle;
    juce::TextButton reset;
    std::unique_ptr<juce::SliderParameterAttachment> sa;
    std::unique_ptr<juce::ComboBoxParameterAttachment> ca;
    std::unique_ptr<juce::ButtonParameterAttachment> ba;
};

class MatrixAdmin : public juce::Component, private juce::ListBoxModel
{
public:
    explicit MatrixAdmin (MeltdeckProcessor& p) : proc (p)
    {
        for (auto* prm : proc.getParameters()) if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm)) all.push_back (rp);
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("search: name or id (d1_ = deck 1, fx, kit, eq, rec ...)", mxDim);
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::black);
        search.setColour (juce::TextEditor::textColourId, mxGreen);
        search.setColour (juce::TextEditor::outlineColourId, mxDim);
        search.onTextChange = [this] { filter(); };
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (24);
        list.setColour (juce::ListBox::backgroundColourId, mxBg);
        auto btn = [this] (juce::TextButton& b, const char* t)
        {
            addAndMakeVisible (b); b.setButtonText (t);
            b.setColour (juce::TextButton::buttonColourId, juce::Colours::black);
            b.setColour (juce::TextButton::textColourOffId, mxGreen);
        };
        btn (exportBtn, "SAVE XML"); btn (importBtn, "LOAD XML"); btn (allDefBtn, "ALL DEFAULT"); btn (srcBtn, "SOURCE CODE"); btn (updBtn, "UPDATES");
        updBtn.setTooltip ("Check GitHub for a newer SIIIIQ now. Shift+click: turn the check at launch on / off.");
        updBtn.onClick = [this]
        {
            if (juce::ModifierKeys::currentModifiers.isShiftDown())
            {
                if (auto* s = updateSettings())
                {
                    const bool on = ! s->getBoolValue ("siiqUpdateAuto", true);
                    s->setValue ("siiqUpdateAuto", on); s->saveIfNeeded();
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Updates", on ? "SIIIIQ checks for updates at launch." : "SIIIIQ no longer checks for updates at launch. UPDATES still checks by hand.", "OK", this);
                }
                return;
            }
            runUpdateCheck (this, true);
        };
        exportBtn.onClick = [this] { saveXml(); };
        importBtn.onClick = [this] { loadXml(); };
        allDefBtn.onClick = [this]
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Every setting to its default?",
                "Sets every parameter in the list back to its default (patterns, kits and loaded tracks stay).", "Reset", "Cancel", this,
                juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) for (auto* q : all) q->setValueNotifyingHost (q->getDefaultValue()); }));
        };
        srcBtn.onClick = []
        {
            // the source ships inside the app (Contents/Resources/Source); in a plugin or a dev build, the repo page
            auto res = juce::File::getSpecialLocation (juce::File::currentApplicationFile).getChildFile ("Contents/Resources/Source");
            if (res.isDirectory()) res.revealToUser();
            else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Source code",
                     "The source code ships inside the SIIIIQ app: right-click the app > Show Package Contents > Contents/Resources/Source.");
        };
        filter();
        setSize (760, 560);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (mxBg);
        g.setColour (mxGreen);
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.f, juce::Font::bold));
        g.drawText ("MATRIX ADMIN  //  " + juce::String (shown.size()) + " / " + juce::String (all.size()) + " SETTINGS", 10, 6, getWidth() - 20, 18, juce::Justification::centredLeft);
        // a faint rain of code down the right edge
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.f, juce::Font::plain));
        const auto t = juce::Time::getMillisecondCounter() / 120;
        for (int c = 0; c < 6; ++c)
            for (int k = 0; k < 4; ++k)
            {
                g.setColour (mxGreen.withAlpha (0.08f + 0.04f * k));
                g.drawText (juce::String::charToString ((juce::juce_wchar) ('0' + (int) ((t + c * 7 + k * 3) % 2))), getWidth() - 14 - c * 9, (int) ((t * 3 + c * 37 + k * 11) % (unsigned) getHeight()), 9, 10, juce::Justification::centred);
            }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        r.removeFromTop (22);
        auto top = r.removeFromTop (26);
        for (auto* b : { &updBtn, &srcBtn, &allDefBtn, &importBtn, &exportBtn }) { b->setBounds (top.removeFromRight (100).reduced (2, 0)); }
        search.setBounds (top.reduced (0, 1));
        r.removeFromTop (6);
        list.setBounds (r);
    }
private:
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int row, bool, juce::Component* existing) override
    {
        auto* rc = dynamic_cast<MatrixRow*> (existing);
        if (rc == nullptr) { delete existing; rc = new MatrixRow (proc); }
        rc->setParam (row >= 0 && row < (int) shown.size() ? shown[(size_t) row] : nullptr);
        return rc;
    }
    void filter()
    {
        const auto q = search.getText().trim().toLowerCase();
        shown.clear();
        for (auto* p : all)
            if (q.isEmpty() || p->getName (128).toLowerCase().contains (q) || p->getParameterID().toLowerCase().contains (q)) shown.push_back (p);
        list.updateContent();
        repaint();
    }
    void saveXml()
    {
        chooser = std::make_unique<juce::FileChooser> ("Save every setting as XML", MeltdeckProcessor::sessionsFolder().getChildFile ("settings.xml"), "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            juce::XmlElement x ("SIIIIQ_SETTINGS");
            for (auto* p : all)
            {
                auto* e = x.createNewChildElement ("param");
                e->setAttribute ("id", p->getParameterID());
                e->setAttribute ("name", p->getName (128));
                e->setAttribute ("value", p->getCurrentValueAsText());
                e->setAttribute ("raw", (double) p->convertFrom0to1 (p->getValue()));
            }
            x.writeTo (f);
        });
    }
    void loadXml()
    {
        chooser = std::make_unique<juce::FileChooser> ("Load settings XML", MeltdeckProcessor::sessionsFolder(), "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto x = juce::XmlDocument::parse (fc.getResult());
            if (x == nullptr || ! (x->hasTagName ("SIIIIQ_SETTINGS") || x->hasTagName ("STEM_SIIQ_SETTINGS"))) return;
            for (auto* e : x->getChildWithTagNameIterator ("param"))
                if (auto* p = proc.apvts.getParameter (e->getStringAttribute ("id")))
                    p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue ((float) e->getDoubleAttribute ("raw", p->convertFrom0to1 (p->getValue())))));
        });
    }
    MeltdeckProcessor& proc;
    std::vector<juce::RangedAudioParameter*> all, shown;
    juce::TextEditor search;
    juce::ListBox list;
    juce::TextButton exportBtn, importBtn, allDefBtn, srcBtn, updBtn;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace

juce::Array<juce::File> MeltdeckEditor::masterDragSources() const
{
    // the last TAKE only (a REC is an input / deck recording: it has its own drag-out on the deck it went to)
    juce::Array<juce::File> src;
    const auto take = proc.lastTakeFile (0);
    if (masterWhat != 2 && take.existsAsFile()) src.add (take);
    if (masterWhat != 0) for (int s = 1; s <= Params::numDecks; ++s) if (auto f = proc.lastTakeFile (s); f.existsAsFile()) src.add (f);
    if (src.isEmpty() && take.existsAsFile()) src.add (take);   // "each deck" with no armed decks: still give the master
    return src;
}

juce::StringArray MeltdeckEditor::masterDragFiles()
{
    // the last TAKE's streams (0 = master, 1-4 = armed decks), converted to the chosen type in Recordings/Exports
    juce::Array<juce::File> src;
    if (masterSrc == 5)
    {
        const auto path = proc.renderDecksInTurn();
        if (path.isEmpty()) { status.setText ("No kit patterns to export", juce::dontSendNotification); return {}; }
        src.add (juce::File (path));
    }
    else if (masterSrc == 4)
    {
        // every loaded deck: its whole track with its kit looped over it (one file each, or track + kit files as that deck's
        // DRAG OUT option says)
        for (int d = 0; d < Params::numDecks; ++d)
            if (proc.getDeck (d).getSampleForGui() != nullptr)
                for (auto& path : proc.renderWholeTrack (d, (1 << bd::numRows) - 1, "Kit", proc.kitOutOptions (d).whole == 2)) src.add (juce::File (path));
    }
    else if (masterSrc == 3) src = masterDragSources();
    else
    {
        // the master as it sounds now: the last whole bars, written fresh each drag
        juce::AudioBuffer<float> b; double rate = 44100.0; int got = 0;
        const int want = masterSrc == 0 ? 4 : masterSrc == 2 ? 16 : 8;
        if (! proc.grabMasterBars (want, b, rate, &got)) { status.setText ("The master is silent: play something, then drag", juce::dontSendNotification); return {}; }
        auto dir = proc.getRecordingsFolder().getChildFile ("Exports");
        dir.createDirectory();
        const double bpm = proc.uiBpm.load();
        auto f = dir.getChildFile ("Master " + juce::String (got) + " bars " + juce::String (juce::roundToInt (bpm)) + " BPM "
                                   + juce::Time::getCurrentTime().formatted ("%H-%M-%S") + ".wav");
        f.deleteFile();
        if (auto os = f.createOutputStream())
        {
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (os.get(), rate, 2, 24, {}, 0));
            if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
        }
        if (! f.existsAsFile()) return {};
        if (got < want) status.setText ("MASTER: " + juce::String (got) + " bars (that is all the history there is yet)", juce::dontSendNotification);
        src.add (f);
    }
    juce::StringArray out;
    if (masterFmt == 0) { for (auto& f : src) out.add (f.getFullPathName()); return out; }
    auto dir = proc.getRecordingsFolder().getChildFile ("Exports");
    dir.createDirectory();
    for (auto& f : src)
    {
        const char* ext[4] { ".wav", ".aif", ".mp3", ".m4a" };
        auto dest = dir.getChildFile (f.getFileNameWithoutExtension() + ext[masterFmt]);
        if (! dest.existsAsFile() || dest.getLastModificationTime() < f.getLastModificationTime())
        {
            if (masterFmt == 1)
            {
                std::unique_ptr<juce::AudioFormatReader> rd (juce::WavAudioFormat().createReaderFor (f.createInputStream().release(), true));
                dest.deleteFile();
                if (rd != nullptr)
                    if (auto os = dest.createOutputStream())
                    {
                        std::unique_ptr<juce::AudioFormatWriter> w (juce::AiffAudioFormat().createWriterFor (os.get(), rd->sampleRate, rd->numChannels, 24, {}, 0));
                        if (w != nullptr) { os.release(); w->writeFromAudioReader (*rd, 0, rd->lengthInSamples); }
                    }
            }
            else
            {
                TrackInfo tags;
                tags.title = f.getFileNameWithoutExtension(); tags.artist = "SIIIIQ";
                encodeCompressed (f, dest, masterFmt == 2 ? 320 : 256, tags, masterFmt == 3);
            }
        }
        if (dest.existsAsFile()) out.add (dest.getFullPathName());
    }
    return out;
}

void MeltdeckEditor::showFilesMenu()
{
    juce::PopupMenu m, keep;
    const int cur = StemSeparator::getRetentionHours();
    for (int h : StemSeparator::retentionChoices)
        keep.addItem (h > 0 ? "Delete stems after " + juce::String (h) + " hours" : juce::String ("Keep stems (never delete)"),
                      true, h == cur, [this, h]
                      {
                          StemSeparator::setRetentionHours (h);
                          proc.cleanStems();
                          status.setText (h > 0 ? "Stems auto-delete " + juce::String (h) + " h after they're made" : juce::String ("Stems are kept"), juce::dontSendNotification);
                      });
    m.addItem ("User Manual", [] { openManual(); });
    {
        juce::PopupMenu sk;
        const bool day = (bool) proc.apvts.state.getProperty ("daylight", false);
        sk.addItem ("Cyber City (dark)", true, ! day, [this] { proc.apvts.state.setProperty ("daylight", false, nullptr); applySkin(); });
        sk.addItem ("Skinny Cream (daylight)", true, day, [this] { proc.apvts.state.setProperty ("daylight", true, nullptr); applySkin(); });
        m.addSubMenu ("Skin", sk);
        juce::PopupMenu ts;
        const int cur = (int) proc.apvts.state.getProperty ("textSize", 0);
        const char* tn[] { "Auto (bigger on a small screen)", "Normal", "Large", "Larger" };
        for (int i = 0; i < 4; ++i)
            ts.addItem (tn[i], true, cur == i, [this, i] { proc.apvts.state.setProperty ("textSize", i, nullptr); updateTextBoost(); });
        m.addSubMenu ("Text size", ts);
        juce::PopupMenu vt;
        vt.addItem ("Only in the status bar (nothing covers the controls)", true, valueTipMode == 0, [this] { valueTipMode = 0; proc.apvts.state.setProperty ("valueTips", 0, nullptr); });
        vt.addItem ("Pop-up over the knob, and in the status bar", true, valueTipMode == 1, [this] { valueTipMode = 1; proc.apvts.state.setProperty ("valueTips", 1, nullptr); });
        m.addSubMenu ("Knob values while turning", vt);
    }
    m.addItem ("Audio settings (speakers, input, recording, virtual out)...", [this] { openAudioSetup(); });
    m.addItem ("Slice bank browser...", [this] { showBankBrowser(); });
    m.addItem ("Clear MIDI map (in MIDI LEARN: the selected control only)", [this] { clearMapBtn.onClick(); });
    {
        juce::PopupMenu up;
        up.addItem ("Check now", [this] { runUpdateCheck (this, true); });
        auto* us = updateSettings();
        up.addItem ("Check at launch", us != nullptr, us == nullptr || us->getBoolValue ("siiqUpdateAuto", true), []
        {
            if (auto* s = updateSettings()) { s->setValue ("siiqUpdateAuto", ! s->getBoolValue ("siiqUpdateAuto", true)); s->saveIfNeeded(); }
        });
        m.addSubMenu ("Updates (this is " + upd::currentVersion() + ")", up);
    }
    m.addItem ("Matrix admin (every setting)", [this]
    {
        juce::DialogWindow::LaunchOptions lo;
        lo.content.setOwned (new MatrixAdmin (proc));
        lo.dialogTitle = "SIIIIQ  //  MATRIX ADMIN";
        lo.dialogBackgroundColour = juce::Colour (0xff020604);
        lo.escapeKeyTriggersCloseButton = true;
        lo.resizable = true;
        lo.useNativeTitleBar = true;
        lo.componentToCentreAround = this;
        lo.launchAsync();
    });
    m.addSeparator();
    // sessions: every run autosaves (each minute and on close) to its own file in ~/Music/SIIIIQ/Sessions
    m.addSectionHeader ("SESSION");
    m.addItem ("New session (fresh decks)", [this]
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "New session?",
            "Saves this session, then clears every deck and sets everything to default. Your MIDI mappings stay.",
            "New session", "Cancel", this,
            juce::ModalCallbackFunction::create ([this] (int r)
            {
                if (r == 1) { proc.newSession(); status.setText ("New session (the last one is in MENU > Recent sessions)", juce::dontSendNotification); }
            }));
    });
    m.addItem ("Save session now (Cmd+S)", [this] { saveProgress (false); });
    m.addItem ("Save session as... (Shift+Cmd+S)", [this] { saveProgress (true); });
    m.addItem ("Open session...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Open session", MeltdeckProcessor::sessionsFolder(), "*.siiq");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (auto f = fc.getResult(); f.existsAsFile())
                status.setText (proc.loadSession (f) ? "Opened " + f.getFileNameWithoutExtension() : juce::String ("Couldn't read that session"), juce::dontSendNotification);
        });
    });
    {
        juce::PopupMenu recent;
        auto files = MeltdeckProcessor::sessionsFolder().findChildFiles (juce::File::findFiles, false, "*.siiq");
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (int i = 0; i < juce::jmin (12, files.size()); ++i)
        {
            const auto f = files[i];
            const bool current = f == proc.autosaveFile;
            recent.addItem (f.getFileNameWithoutExtension() + "   " + f.getLastModificationTime().formatted ("%d %b %H:%M"), ! current, current, [this, f]
            {
                status.setText (proc.loadSession (f) ? "Opened " + f.getFileNameWithoutExtension() : juce::String ("Couldn't read that session"), juce::dontSendNotification);
            });
        }
        m.addSubMenu ("Recent sessions", recent, ! files.isEmpty());
    }
    m.addItem ("Restore a backup...", [this]
    {
        auto dir = MeltdeckProcessor::backupsFolder();
        dir.createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Restore a backup (the current session is backed up first)", dir, "*.siiq");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            const auto session = f.getParentDirectory().getFileName();
            if (proc.loadSession (f))
            {
                // a restored backup saves on as a new session; the backup file itself stays as it is
                proc.autosaveFile = MeltdeckProcessor::sessionsFolder().getNonexistentChildFile (session + " (restored)", ".siiq", false);
                proc.autosave (true);
                status.setText ("Restored " + f.getFileNameWithoutExtension() + " as " + proc.autosaveFile.getFileNameWithoutExtension(), juce::dontSendNotification);
            }
            else status.setText ("Couldn't read that backup", juce::dontSendNotification);
        });
    });
    m.addItem ("Open Backups folder", [] { auto f = MeltdeckProcessor::backupsFolder(); f.createDirectory(); f.revealToUser(); });
    m.addItem ("Open Sessions folder", [] { auto f = MeltdeckProcessor::sessionsFolder(); f.createDirectory(); f.revealToUser(); });
    m.addSeparator();
    m.addSectionHeader ("FILES");
    m.addItem ("Open Recordings folder", [this] { auto f = proc.getRecordingsFolder(); f.createDirectory(); f.revealToUser(); });
    m.addItem ("Open Stems folder", [] { auto f = StemSeparator::stemsRoot(); f.createDirectory(); f.revealToUser(); });
    m.addItem ("Show last take", proc.lastTakeFolder.isDirectory(), false, [this] { proc.lastTakeFolder.revealToUser(); });
    m.addSeparator();
    m.addSubMenu ("Stem auto-delete (" + juce::String (cur > 0 ? juce::String (cur) + " h" : juce::String ("never")) + ")", keep);
    m.addItem ("Delete all stems now", [this]
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete all stems?",
            "Deletes every separated stem folder in ~/Music/SIIIIQ/Stems. Decks keep the stems they have loaded until you load a new track.",
            "Delete", "Cancel", this,
            juce::ModalCallbackFunction::create ([this] (int r)
            {
                if (r == 1) { proc.cleanStems (true); status.setText ("Deleting stems...", juce::dontSendNotification); }
            }));
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&folderBtn));
}

// Meltdown skin: read what the engine is actually doing to each deck (glitch events, chop jumps, repeat cycle,
// real speed and pitch, and how much each FX unit is changing the audio), then bend the strips to match.
void MeltdeckEditor::updateMeltdown (float dt, double now)
{
    juce::ignoreUnused (now);
    auto P = [this] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const double beat = proc.uiBeat.load();
    const Vis unitVis[] { vPitch, vDistort, vGate, vMelt, vFreeze, vPing, vReverb };
    float impact[Params::numFx];
    for (int u = 0; u < Params::numFx; ++u) impact[u] = proc.fxImpact[u].load();
    const float k = juce::jmin (1.f, dt * 10.f);

    for (int u = 0; u < Params::numFx; ++u)
    {
        auto& L = skin.unit[u];
        for (int v = 0; v < numVis; ++v) L.v[v] += ((v == unitVis[u] ? impact[u] : 0.f) - L.v[v]) * k;
        L.beat = beat;
        L.pingBeats = P ("pp_time");
        L.animTime += dt * (1.f - 0.85f * L.v[vFreeze]);
        L.drive += (impact[u] * 1.2f - L.drive) * k;
        // an FX unit that's really changing the sound pulses on the beat
        const long long bt = (long long) std::floor (beat);
        lastUnitBeat[u] = bt;   // (the FX row is gone: no pings from its units)
    }

    for (int d = 0; d < Params::numDecks; ++d)
    {
        auto& deckObj = proc.getDeck (d);
        auto D = [&] (const char* n) { return P (Params::d (d, n)); };
        auto& L = skin.deck[d];
        const bool playing = deckObj.uiPlaying.load();
        float target[numVis] {};

        // playhead effects: what is really sounding
        L.speed = deckObj.uiSpeed.load();
        L.semis = deckObj.uiSemis.load();
        L.event = deckObj.uiOverKind.load();
        L.repeatPhase = deckObj.uiRepeatPhase.load();
        L.reverse = D ("rev") > 0.5f;
        L.stutterLen = juce::jlimit (0.f, 1.f, std::log2 (D ("glitchSize") * 128.f) / 5.f);
        const int ec = deckObj.uiEventCount.load();
        if (ec != L.eventCount) { L.eventCount = ec; L.eventAge = 0.f; L.eventPos = deckObj.uiEventPos.load(); L.eventKindChop = L.event == 2; }
        else L.eventAge += dt;
        const double ll = deckObj.uiLoopLen.load();
        if (ll > 0.0) L.loopPhase = (float) juce::jlimit (0.0, 1.0, (deckObj.uiPos.load() - deckObj.uiLoopStart.load()) / ll);
        target[vLoop]   = (D ("loop") > 0.5f && playing) ? 0.8f : 0.f;
        target[vRepeat] = L.event == 1 ? 1.f : 0.f;
        target[vChop]   = (D ("chop") > 0.5f && playing) ? 0.6f : 0.f;
        // warp follows how far the real speed is from normal (tape stop, wobble, half time, rewind)
        target[vTime]   = playing ? juce::jlimit (0.f, 1.f, std::abs (std::abs (L.speed) - 1.f) * 1.4f) : 0.f;
        L.warpPhase += dt * 6.f * L.speed;

        // FX RACK devices on this deck (its own chain and KIT A-D), and MAIN's while the deck plays into it:
        // a distortion bends the plate, a delay echoes it, a reverb blooms ... as hard as the device works
        for (int u = 0; u < Params::numFx; ++u)
        {
            const float own = proc.deckFxImpact[d][u].load();
            target[unitVis[u]] = juce::jmax (target[unitVis[u]], own, playing ? impact[u] : 0.f);
        }
        L.pingBeats = P ("pp_time");

        const float peak = deckObj.uiPeak.load();
        L.level += (peak - L.level) * (peak > L.level ? 0.6f : juce::jmin (1.f, dt * 4.f));
        for (int v = 0; v < numVis; ++v) L.v[v] += (target[v] - L.v[v]) * (v == vGate ? juce::jmin (1.f, dt * 30.f) : k);
        L.beat = beat;
        // the plate's clock: runs backwards with Rev, nearly stops when frozen
        L.animTime += dt * (L.reverse ? -1.f : 1.f) * (1.f - 0.85f * L.v[vFreeze]);

        // ---- Drive: how hard the effects are working on this deck right now ----
        {
            float mx = 0.f, sum = 0.f;
            for (int v = 0; v < numVis; ++v) { mx = juce::jmax (mx, L.v[v]); sum += L.v[v]; }
            const float hit = (L.eventAge < 0.3f && L.event >= 2) ? (1.f - L.eventAge / 0.3f) : 0.f;
            const float stut = deckObj.uiStutter.load() ? 0.8f : 0.f;
            float t = 0.7f * mx + 0.15f * sum + 0.6f * hit + stut + 0.8f * deckObj.uiMash.load();
            t = juce::jlimit (0.f, 1.5f, playing ? t + 0.25f * L.level : 0.3f * t);
            L.drive += (t - L.drive) * (t > L.drive ? juce::jmin (1.f, dt * 25.f) : juce::jmin (1.f, dt * 3.f));
            // every glitch / chop / stutter hit drops a ping on the waveform where it landed
            if (L.eventAge == 0.f && playing)
            {
                auto& wc = strips[d]->waveComp();
                const auto wb = wc.getLocalBounds().toFloat();
                const auto pos = board.getLocalPoint (&wc, juce::Point<float> (L.eventPos * wb.getWidth(), wb.getCentreY()));
                Ping p; p.pos = pos; p.amt = 0.5f + 0.5f * juce::jmin (1.f, L.drive); p.radius = 26.f; p.seed = 9000 + d;
                if (skin.pings.size() < 48) skin.pings.push_back (p);
            }
            // on each beat, a busy deck pulses from its effect page
            const long long bt = (long long) std::floor (beat);
            if (bt != lastPulseBeat[d] && L.drive > 0.25f && playing)
            {
                juce::Component& pc = d == stackFocus ? *boxes[ui::zKit] : (juce::Component&) *strips[d];
                Ping p; p.pos = board.getLocalPoint (&pc, pc.getLocalBounds().toFloat().getCentre()); p.amt = juce::jmin (1.2f, L.drive);
                p.radius = 40.f; p.seed = 9100 + d;
                if (skin.pings.size() < 48) skin.pings.push_back (p);
            }
            lastPulseBeat[d] = bt;
        }

        // bend the whole strip a few px (controls keep working): jolt on glitch/chop hits, sag with melt,
        // tilt with the speed warp, sway with the ping-pong
        const float jolt = L.eventAge < 0.12f && L.event >= 2 ? (hash01 (L.eventCount, d) * 2.f - 1.f) * 3.f * (1.f - L.eventAge / 0.12f) : 0.f;
        const float sag = 1.8f * L.v[vMelt] * (L.reverse ? -1.f : 1.f);
        const float rot = 0.0025f * L.v[vTime] * std::sin (L.warpPhase * 0.5f);
        const float bounce = 2.f * L.v[vPing] * (float) std::sin (beat / juce::jmax (0.0625f, L.pingBeats) * juce::MathConstants<double>::pi);
        juce::Component* st = strips[d];
        if (d == stackFocus && ! isPoppedOut (ui::zKit)) st = boxes[ui::zKit].get();
        const auto c = st->getBounds().getCentre().toFloat();
        if (skin.skin == forest)
            st->setTransform (juce::AffineTransform::rotation (rot, c.x, c.y).translated (jolt + bounce, sag));
        else if (skin.skin == gonzo && L.energy() > 0.04f)
        {
            // Gonzo tremor: a deck trembles as hard as its effects are working (and while you tweak it)
            auto& rnd = juce::Random::getSystemRandom();
            const float a = juce::jmin (1.f, L.energy());
            st->setTransform (juce::AffineTransform::rotation ((rnd.nextFloat() - 0.5f) * 0.003f * a, c.x, c.y)
                                  .translated ((rnd.nextFloat() - 0.5f) * 3.f * a, (rnd.nextFloat() - 0.5f) * 2.f * a));
        }
        else if (stackAnim.empty() && ! st->getTransform().isIdentity())
            st->setTransform ({});
    }
    float gd = 0.f;
    for (auto& L : skin.deck) gd = juce::jmax (gd, L.drive);
    for (auto& L : skin.unit) gd = juce::jmax (gd, L.drive * 0.8f);
    skin.drive = gd;
}

// Watch every parameter (mouse, typing, MIDI, automation): when one moves, energise its plate and drop a
// "ping" at the control so the skins can react there (tracers, ripples, dancing mushrooms, twitching cables, stars).
void MeltdeckEditor::trackActivity (float dt)
{
    const float decay = std::exp (-dt / 0.5f);
    for (auto* L : { &skin.top }) L->activity *= decay;
    for (auto& L : skin.deck) L.activity *= decay;
    for (auto& L : skin.unit) L.activity *= decay;
    skin.activity *= std::exp (-dt / 0.8f);
    for (auto& pg : skin.pings) pg.age += dt;
    skin.pings.erase (std::remove_if (skin.pings.begin(), skin.pings.end(), [] (const Ping& p) { return p.age > 1.6f; }), skin.pings.end());

    for (size_t i = 0; i < watched.size(); ++i)
    {
        auto& w = watched[i];
        if (w.pc == nullptr || w.pc->param == nullptr) continue;   // gone (made again): skipped until the list is collected again
        const float v = w.pc->param->getValue();
        const float d = std::abs (v - w.last);
        if (d < 0.0015f) continue;
        w.last = v;
        const float amt = juce::jmin (1.f, 0.15f + d * 6.f);
        if (auto* L = const_cast<FxLook*> (w.plate != nullptr ? w.plate->getLook() : nullptr)) L->activity = juce::jmin (1.5f, L->activity + amt * 0.5f);
        skin.activity = juce::jmin (1.5f, skin.activity + amt * 0.25f);
        if (! w.pc->isShowing()) continue;
        const auto b = w.pc->getLocalBounds().toFloat();
        const auto pos = board.getLocalPoint (w.pc.getComponent(), b.getCentre().translated (0.f, -4.f));
        auto existing = std::find_if (skin.pings.begin(), skin.pings.end(), [&] (const Ping& p) { return p.seed == (int) i && p.age < 0.25f; });
        if (existing != skin.pings.end()) { existing->amt = juce::jmin (1.5f, existing->amt + amt * 0.5f); existing->age = 0.f; existing->pos = pos; }
        else if (skin.pings.size() < 40)
        {
            Ping p; p.pos = pos; p.amt = amt; p.radius = juce::jmin (b.getWidth(), b.getHeight()) * 0.38f; p.seed = (int) i;
            skin.pings.push_back (p);
        }
    }
}

// Colours, label ink and transforms for the current skin (Gonzo needs dark text on its light paper)
void MeltdeckEditor::applySkin()
{
    ck::setDaylight ((bool) proc.apvts.state.getProperty ("daylight", false));
    lnf.applySkin (skin.skin);
    const bool light = skin.lightUi();
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (auto* l = dynamic_cast<juce::Label*> (&c))
        {
            auto& props = l->getProperties();
            if (! props.contains ("c0")) props.set ("c0", (juce::int64) l->findColour (juce::Label::textColourId).getARGB());
            const auto c0 = juce::Colour ((juce::uint32) (juce::int64) props["c0"]);
            juce::Colour c1 = c0;
            if (skin.skin == cockpit && c0 == dim) c1 = ck::stencil.brighter (0.25f);
            else if (skin.skin == cockpit && c0 == text) c1 = ck::paper;
            else if (light && c0 == dim) c1 = juce::Colour (0xff5b5248);
            else if (light && c0 == text) c1 = gonzoInk;
            else if (light) for (auto dc : deckCol) if (c0 == dc) c1 = dc.darker (0.55f).withMultipliedSaturation (1.2f);
            l->setColour (juce::Label::textColourId, c1);
        }
        for (auto* ch : c.getChildren()) walk (*ch);
    };
    eachRoot (walk);
    for (auto* st : strips) st->setTransform ({});
    for (int z = 0; z < ui::numZones; ++z) if (! isPoppedOut (z)) boxes[z]->setTransform ({});
    sendLookAndFeelChange();
    for (auto& w : zoneWins) if (w != nullptr) w->sendLookAndFeelChange();
    repaintAll();
}

void MeltdeckEditor::timerCallback()
{
    { static bool done = false; static const bool ap = juce::SystemStats::getEnvironmentVariable ("SIIQ_AUTOPLAY", {}).isNotEmpty();   // dev profiling: SIIQ_AUTOPLAY=<audio file> loads it on decks 1-2 and presses PLAY
      static int n = 0; if (ap && n == 0) { juce::File f (juce::SystemStats::getEnvironmentVariable ("SIIQ_AUTOPLAY", {})); if (f.existsAsFile()) { proc.loadFile (0, f); proc.loadFile (1, f); } }
      if (ap && ! done && ++n == 150) { done = true; proc.sendCommand (MeltdeckProcessor::CmdType::MasterToggle, 0); } }
    {
        // FX drawers slide toward their places
        bool sliding = false;
        if (! fxRow.isEmpty())
        {
            juce::Rectangle<float> t[numDrawers];
            drawerTargets (t);
            for (int k = 0; k < numDrawers && ! sliding; ++k) sliding = drawerR[k] != t[k];
        }
        if (sliding) layoutFxRow (false);
    }
    if (rackDrawer != nullptr)
    {
        // the FX RACK drawer slides (about 0.2 s), then the decks come back when it has gone down
        const float want = rackOpen ? 1.f : 0.f;
        if (rackT != want)
        {
            rackT = want > rackT ? juce::jmin (1.f, rackT + 0.16f) : juce::jmax (0.f, rackT - 0.16f);
            layoutRack();
            if (rackT == 0.f && ! rackOpen)
            {
                rackDrawer->setVisible (false);
                for (auto* m : minis) m->setVisible (false);
                layoutZones();
                repaintAll();
            }
        }
        if (rackOpen)
        {
            rackDrawer->tick();
            for (auto* m : minis) m->tick();
        }
    }
    if (! rackOpen && rackT == 0.f) tickCables();
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto& t = duckTags[i];
        if (t.proc == nullptr) { t.proc = &proc; t.deck = i; t.onMenu = [this] (int dk) { duckRowsMenu (dk); }; board.addChildComponent (t); }
        if (! t.dragging)
        {
            t.setVisible (! duckTagRect[i].isEmpty() && ! rackOpen && rackT == 0.f);
            if (t.isVisible()) t.setBounds ((duckTagRect[i] + tagOff[i]).toNearestInt());
        }
    }
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        if (auto* w = findParentComponentOfClass<juce::DocumentWindow>(); w != nullptr && w->getName() != "SIIIIQ: Looper - Sequencer - Resampler")
            w->setName ("SIIIIQ: Looper - Sequencer - Resampler");   // the standalone window's title bar (beside Options)
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone && titleWin == nullptr)
        if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
        {
            // the window's title bar would draw (and lay out its text again) for every small area the UI repaints
            struct TitleLnf : juce::LookAndFeel_V4
            {
                void drawDocumentWindowTitleBar (juce::DocumentWindow& w, juce::Graphics& g, int wd, int ht, int x1, int x2, const juce::Image* icon, bool left) override
                {
                    if (g.getClipBounds().isEmpty()) return;
                    LookAndFeel_V4::drawDocumentWindowTitleBar (w, g, wd, ht, x1, x2, icon, left);
                }
            };
            titleLnf = std::make_unique<TitleLnf>();
            titleWin = w;
            w->setLookAndFeel (titleLnf.get());
        }
    if (cableHit.at == nullptr)
    {
        cableHit.at = [this] (juce::Point<float> p)
        {
            for (int i = 0; i < Params::numDecks; ++i)
                if (! cablePath[i].isEmpty())
                {
                    juce::Point<float> near;
                    cablePath[i].getNearestPoint (p, near);
                    if (near.getDistanceFrom (p) < 7.f) return i;
                }
            return -1;
        };
        cableHit.cut = [this] (int i)
        {
            juce::PopupMenu m;
            m.addSectionHeader ("CABLE FROM DECK " + juce::String (i + 1));
            m.addItem ("Unplug this cable (the deck goes to the master again)", [safe = juce::Component::SafePointer<MeltdeckEditor> (this), i] { if (safe != nullptr) safe->unplugDeck (i); });
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        };
        unplugDeck = [this] (int i)
        {
            if (auto* prm = proc.apvts.getParameter (Params::d (i, "route"))) prm->setValueNotifyingHost (prm->convertTo0to1 (0.f));
            status.setText ("Deck " + juce::String (i + 1) + " unplugged: it goes to the master again", juce::dontSendNotification);
            repaintAll();
        };
        board.addAndMakeVisible (cableHit);
        ui::rclick::flag (cableHit);
    }
    if (cableHit.getBounds() != board.getLocalBounds()) cableHit.setBounds (board.getLocalBounds());
    {
        // keep the cable overlay, then the DUCK tags, on top. Only reorder when the order is wrong: toFront() repaints, and
        // the overlay covers the whole board, so calling it every tick repainted the whole board every tick
        std::vector<juce::Component*> want { &cableHit };
        for (auto& t : duckTags) if (t.isVisible()) want.push_back (&t);
        const int n = board.getNumChildComponents(), m = (int) want.size();
        bool ok = n >= m;
        for (int k = 0; ok && k < m; ++k) ok = board.getChildComponent (n - m + k) == want[(size_t) k];
        if (! ok) for (auto* c : want) c->toFront (false);
    }
    {
        // hover help goes away after 7 s
        const double tnow = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (tooltips.isVisible()) { if (tipShownAt < 0.0) tipShownAt = tnow; else if (tnow - tipShownAt > 7.0) tooltips.hideTip(); }
        else tipShownAt = -1.0;
    }
    if (! winsRestored && isShowing())
    {
        winsRestored = true;   // containers that had their own window the last time
        for (auto& w : std::map<int, juce::Rectangle<int>> (ui::prefs().windows)) popOut (w.first, w.second);
    }
    if (winsMoved && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) { winsMoved = false; keepLayout(); }
    proc.updateComputerCapture();   // the COMPUTER AUDIO tap runs only while that record source is picked
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = lastTime > 0 ? (float) juce::jlimit (0.0, 0.1, now - lastTime) : 0.033f;
    lastTime = now;
    for (int i = 0; i < Params::numDecks; ++i)
    {
        const bool kOn = proc.apvts.getRawParameterValue (Params::d (i, "kit"))->load() > 0.5f;
        if (kOn && ! kitWasOn[i])
            if (auto* w = proc.apvts.getParameter (Params::d (i, "wrap")); w != nullptr && w->getValue() < 0.5f) w->setValueNotifyingHost (1.f);
        kitWasOn[i] = kOn;
    }
    if (now - lastUndoTick > 0.25)
    {
        lastUndoTick = now;
        proc.undoTick();
        undoBtn.setEnabled (proc.canUndo());
        redoBtn.setEnabled (proc.canRedo());
        bool anyRun = false;
        for (int i = 0; i < Params::numDecks; ++i) anyRun |= proc.getDeck (i).uiPlaying.load() || proc.getDeck (i).uiPending.load();
        allPlayBtn.setToggleState (anyRun, juce::dontSendNotification);
    }
    // the safety net: every 5 s the session is written if anything changed; every 5 min a backup copy is kept too
    if (now - lastAutosave > 5.0)
    {
        lastAutosave = now;
        if (static bool openedAsked = false; ! openedAsked)
        {
            // SIIQ_OPEN_SESSION: start with this session (e.g. open --env SIIQ_OPEN_SESSION=<file> the app)
            openedAsked = true;
            if (const auto t = juce::SystemStats::getEnvironmentVariable ("SIIQ_OPEN_SESSION", {}); t.isNotEmpty())
                if (const juce::File f (t); f.existsAsFile())
                {
                    proc.crashedLastRun = false;
                    status.setText (proc.loadSession (f) ? "Opened " + f.getFileNameWithoutExtension() : juce::String ("Couldn't read that session"), juce::dontSendNotification);
                }
        }
        if (proc.crashedLastRun)
        {
            // first, before this run writes anything: find the last run's newest autosave
            proc.crashedLastRun = false;
            offerCrashRestore();
        }
        proc.autosave();
        if (now - lastBackupTick > 300.0) { lastBackupTick = now; proc.backup ("auto"); }
        if (proc.lastSaveTime.toMilliseconds() > 0)
            saveBtn.setTooltip ("Save progress now (Cmd+S). Shift+click or Shift+Cmd+S = Save as. Autosave is always on: changes are saved "
                                "within 5 s, and backups are kept (MENU > SESSION > Restore a backup). Last save: "
                                + proc.lastSaveTime.formatted ("%H:%M:%S"));
    }
    skin.time = now;

    // ---- sub-hit tremor ----
    const int hits = proc.subHitCount.load();
    if (hits != lastHit)
    {
        lastHit = hits;
        if (skin.tremor)
        {
            skin.shake = juce::jmax (skin.shake, proc.subHitStrength.load());
            skin.sfx = juce::jmax (skin.sfx, proc.subHitStrength.load());
        }
    }
    skin.shake *= std::exp (-dt / 0.07f);
    skin.sfx *= std::exp (-dt / 0.12f);
    {
        // the RA-MA! text lives in the top-left logo area: repaint only there, and end the fade at 0
        // (before, sfx never reached 0, so the whole board was repainted every tick after the first sub hit)
        const bool wasSfx = skin.sfx > 0.f;
        if (skin.sfx < 0.02f) skin.sfx = 0.f;
        if (wasSfx) topPlate.repaint (0, 0, 330, 110);
    }
    if (skin.shake < 0.01f) skin.shake = 0.f;
    juce::Point<float> newOffset;
    float newRot = 0.f;
    if (skin.shake > 0.f && skin.tremor)
    {
        juce::Random& rnd = juce::Random::getSystemRandom();
        const float amp = 3.2f * skin.shake;  // a few pixels: a rattle, not an earthquake
        newOffset = { (rnd.nextFloat() * 2.f - 1.f) * amp, (rnd.nextFloat() * 2.f - 1.f) * amp * 0.7f };
        newRot = (rnd.nextFloat() * 2.f - 1.f) * 0.0018f * skin.shake;
    }
    if (newOffset != shakeOffset || newRot != shakeRot)
    {
        shakeOffset = newOffset;
        shakeRot = newRot;
        applyBoardTransform();
    }

    trackActivity (dt);
    updateMeltdown (dt, now);   // looks are used by every skin (Sewerpunx slime follows Melt, Gonzo tremors, Forest warps)

    {
        // repaint gate inputs: one hash of every parameter, and whether the mouse moved lately
        juce::uint64 h = 1469598103934665603ULL;
        for (auto* prm : proc.getParameters())
        {
            const float v = prm->getValue();
            juce::uint32 b; std::memcpy (&b, &v, 4);
            h = (h ^ b) * 1099511628211ULL;
        }
        uiSig = h;
        ++uiSigTick;
        const auto mp = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
        if (mp != lastMousePos) { lastMousePos = mp; lastMouseMoveT = now; }
        uiMouseMoved = now - lastMouseMoveT < 0.5;
    }
    bool anySound = proc.uiLevel.load() > 1.0e-4f;
    for (int i = 0; i < Params::numDecks; ++i) anySound |= proc.getDeck (i).uiPlaying.load() || proc.getDeck (i).uiPending.load();
    const bool masterLive = anySound || uiSig != masterSig || uiMouseMoved;
    masterSig = uiSig;
    masterQuiet = masterLive ? 0 : masterQuiet + 1;
    const bool drawMaster = masterQuiet < 15 || masterQuiet % 15 == 0;
    for (auto* s : strips) s->refresh();
    if (rackStrip != nullptr) rackStrip->tick();
    {
        // cables: repaint the board when a route or a socket moves
        juce::String key;
        for (int i = 0; i < strips.size(); ++i)
        {
            key << proc.routeOf (i) << ":" << board.getLocalPoint (&strips[i]->outJack, strips[i]->outJack.socketCentre()).toString() << ";";
            if (proc.routeOf (i) >= 0) key << juce::roundToInt (proc.uiDuckDb[i].load() * 2.f) << ";";   // duck flare moves with the gain reduction
        }
        if (key != cableKey) { cableKey = key; repaintAll(); }
    }
    if (drawMaster) masterScope.repaint();
    // skin animation repaints the whole board: at 15 Hz while only the skin moves, 30 Hz during a sub-hit shake
    // cockpit: only the plates' lamps blink, so repaint just those (plus a full pass every 2 s for the slow background drift)
    ++shimmerTick;
    if (skin.shake > 0.f) repaintAll();
    else if (skin.skin == cockpit)
    {
        if (shimmerTick % 60 == 0) repaintAll();
        else
        {
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (! ch->isVisible()) continue;
                    if (auto* pl = dynamic_cast<Plate*> (ch)) pl->repaintLamps();
                    walk (*ch);
                }
            };
            eachRoot (walk);
            if (drawMaster) topPlate.repaint (0, 0, 330, 100);
        }
    }
    else if (skin.shimmer() && (shimmerTick & 1) == 0) repaintAll();
    else topPlate.repaint (0, 0, 330, 100);
    {
        const juce::uint64 k = (uiSig * 31 + (juce::uint64) juce::roundToInt (proc.uiBpm.load() * 100.0)) * 2 + (proc.learnMode.load() ? 1u : 0u);
        if (k != masterBpmKey) { masterBpmKey = k; masterBpm.repaint(); }
    }
    {
        const float lv = proc.uiInLevel.load();
        if (lv > 1.0e-4f || inDrawn > 1.0e-4f || uiMouseMoved) inMeter.repaint();
        inDrawn = lv;
    }

    const int rs = proc.uiRecState.load();
    juce::String rt;
    if (rs == 1) rt = "WAITING FOR BAR...";
    else if (rs == 2) rt = "REC " + juce::String (proc.uiRecSeconds.load(), 1) + "s";
    else if (rs == 3) rt = "FINISHING BAR " + juce::String (proc.uiRecSeconds.load(), 1) + "s";
    else if (proc.encodeState.load() == 1) rt = "ENCODING 320k...";
    else if (proc.encodeState.load() == 3) rt = "ENCODE FAILED (WAV KEPT)";
    recStatus.setText (rt, juce::dontSendNotification);
    {
        const int ts = proc.uiTakeState.load();
        juce::String tt;
        if (ts == 1) tt = "TAKE: WAITING FOR BAR";
        else if (ts == 2) tt = "TAKE " + juce::String (proc.uiTakeSeconds.load(), 1) + "s";
        else if (ts == 3) tt = "TAKE: FINISHING BAR";
        else if (proc.lastTakeFolder != juce::File()) tt = "SAVED " + juce::String (proc.lastTakeFiles.size()) + " FILES";
        if (rt.isNotEmpty()) tt = rt;   // REC news first (one status line for the group)
        takeStatus.setText (tt, juce::dontSendNotification);
        takeStatus.setTooltip (proc.lastTakeFolder != juce::File() ? proc.lastTakeFolder.getFullPathName() + "\n" + proc.lastTakeFiles.joinIntoString (", ") : juce::String());
    }

    if (const int ct = proc.uiCcTarget.exchange (-1); ct >= 0 && ! proc.learnMode.load())
        if (const auto pid = proc.paramForTarget (ct); pid.isNotEmpty())
        {
            // a knob on your controller moved a parameter: show its name and value (over its knob when that is on screen)
            Knob* on = nullptr;
            std::function<void (juce::Component&)> find = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (on != nullptr || ! ch->isVisible()) continue;
                    if (auto* kn = dynamic_cast<Knob*> (ch); kn != nullptr && kn->getWidth() > 0 && kn->getProperties()["pid"].toString() == pid) { on = kn; return; }
                    find (*ch);
                }
            };
            eachRoot (find);
            if (on != nullptr) on->flashValue();
            if (auto* prm = proc.apvts.getParameter (pid))
                knobReadout = proc.describeTarget (ct).toUpperCase() + "   " + (on != nullptr ? on->getTextFromValue (on->getValue()) : prm->getCurrentValueAsText());
            knobReadoutUntil = juce::Time::getMillisecondCounter() + 2500;
        }

    juce::String st;
    if (proc.learnMode.load())
    {
        const int t = proc.getLearnTarget();
        st = t < 0 ? "MIDI LEARN: click a control, then move a knob / hit a pad on your controller."
                   : "MIDI LEARN: waiting for MIDI for  " + proc.describeTarget (t)
                         + (proc.describeMappingFor (t).isNotEmpty() ? "   (now: " + proc.describeMappingFor (t) + ")" : "");
        const int ll = proc.lastLearnedTarget.load();
        if (ll != lastLearned) { lastLearned = ll; repaintAll(); }
    }
    else if (knobReadout.isNotEmpty() && juce::Time::getMillisecondCounter() < knobReadoutUntil)
    {
        st = juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6  ")) + knobReadout;   // the knob being turned, and its value
    }
    else
    {
        st = proc.getExternalIO().getStatus()
             + "   |   Click waveforms to jump. Click a knob's number to type. MIDI: ch1 C2-G4 = hot cues, G#4-B4 = play; ch2-5 = slice hits (velocity). KEYS = play pads from the laptop keyboard.";
    }
    status.setText (st, juce::dontSendNotification);
    virtBtn.setToggleState (proc.getExternalIO().isEnabled(), juce::dontSendNotification);
}

void MeltdeckEditor::openAudioSetup()
{
    if (audioWin != nullptr) { audioWin->toFront (true); return; }
    juce::AudioDeviceManager* dm = nullptr; juce::Value* mute = nullptr; std::function<void()> save;
   #if JucePlugin_Build_Standalone
    if (auto* h = juce::StandalonePluginHolder::getInstance(); h != nullptr && proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        dm = &h->deviceManager; mute = &h->getMuteInputValue();
        save = []
        {
            if (auto* hh = juce::StandalonePluginHolder::getInstance())
            {
                if (hh->settings != nullptr) hh->settings->setValue ("siiqLowLatency", true);   // your own choice now: never changed for you
                hh->saveAudioDeviceState();
            }
        };
    }
   #endif
    auto* panel = new AudioPanel (proc, dm, mute, save);
    panel->setLookAndFeel (&lnf);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (panel);
    o.dialogTitle = "SIIIIQ  //  AUDIO";
    o.dialogBackgroundColour = plate2;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    audioWin = o.launchAsync();
}

//==============================================================================
// Laptop keyboard pads
bool MeltdeckEditor::keyPressed (const juce::KeyPress& key)
{
    // Cmd+S saves progress, Shift+Cmd+S = save as (always on, also with laptop keys off)
    if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'S' || key.getKeyCode() == 's'))
    {
        saveProgress (key.getModifiers().isShiftDown());
        return true;
    }
    {
        const auto m = key.getModifiers();
        const int kc = key.getKeyCode();
        if (m.isCommandDown() && (kc == 'Z' || kc == 'z')) { doUndo (m.isShiftDown()); return true; }
        if (m.isCommandDown() && (kc == 'Y' || kc == 'y')) { doUndo (true); return true; }
        if (m.isCommandDown() && (kc == 'O' || kc == 'o'))
        {
            chooser = std::make_unique<juce::FileChooser> ("Open session", MeltdeckProcessor::sessionsFolder(), "*.siiq");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                if (auto f = fc.getResult(); f.existsAsFile())
                    status.setText (proc.loadSession (f) ? "Opened " + f.getFileNameWithoutExtension() : juce::String ("Couldn't read that session"), juce::dontSendNotification);
            });
            return true;
        }
        if (kc == juce::KeyPress::spaceKey && ! m.isAnyModifierKeyDown()) { proc.sendCommand (MeltdeckProcessor::CmdType::MasterToggle, 0); return true; }
        // Cmd+Space (or Shift+Space, when macOS keeps Cmd+Space for Spotlight): play / pause only the open deck
        if (kc == juce::KeyPress::spaceKey && (m == juce::ModifierKeys::commandModifier || m == juce::ModifierKeys::shiftModifier))
        { proc.sendCommand (MeltdeckProcessor::CmdType::DeckOnly, stackFocus); return true; }
    }
    // the open kit grid gets its hotkeys (Cmd+C / X / V / D, Delete, [ ] - = F M S P, arrows) also when it has no
    // keyboard focus: always for Cmd keys, else while the mouse is over it
    if (auto* kp = strips[stackFocus]->getKitPage(); kp != nullptr && ! kp->showsPads() && ! kp->hasKeyboardFocus (true)
        && (key.getModifiers().isCommandDown() || kp->isMouseOver (true)))
        if (kp->keyPressed (key)) return true;
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;   // leave shortcuts alone
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    // the open deck's kit in pad view (KEYS > PADS on): T Y U / G H J / B N M play its 9 pads, 5 6 7 8 pick the bank
    if (auto* kp = strips[stackFocus]->getKitPage(); kp != nullptr && kp->showsPads() && KitPage::padKeysOn (proc))
    {
        if (ch >= '5' && ch <= '8') { kp->setPadBank ((int) (ch - '5')); return true; }
        for (int pd = 0; pd < 9; ++pd)
            if ((juce::juce_wchar) KitPage::padKeys[pd] == ch)
            {
                if (heldKitKey[pd] == 0)
                {
                    heldKitKey[pd] = key.getKeyCode();
                    heldKitDeck[pd] = stackFocus;
                    heldKitSlot[pd] = kp->slotOf (pd);
                    kp->padKey (pd, true);
                }
                return true;
            }
    }
    if (! keysOn()) return false;
    for (int side = 0; side < 2; ++side)
    {
        const char* row = side == 0 ? Params::keyLeft : Params::keyRight;
        for (int k = 0; k < 16; ++k)
            if ((juce::juce_wchar) row[k] == ch)
            {
                const int idx = side * 16 + k;
                if (heldKeyCode[idx] == 0)   // ignore auto-repeat
                {
                    heldKeyCode[idx] = key.getKeyCode();
                    proc.sendKey (idx, true);
                }
                return true;
            }
    }
    return false;
}

bool MeltdeckEditor::keyStateChanged (bool isKeyDown)
{
    if (isKeyDown) return false;
    bool any = false;
    for (int pd = 0; pd < 9; ++pd)
        if (heldKitKey[pd] != 0 && ! juce::KeyPress::isKeyCurrentlyDown (heldKitKey[pd]))
        {
            heldKitKey[pd] = 0;
            proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, heldKitDeck[pd], heldKitSlot[pd]);
            any = true;
        }
    for (int idx = 0; idx < 32; ++idx)
        if (heldKeyCode[idx] != 0 && ! juce::KeyPress::isKeyCurrentlyDown (heldKeyCode[idx]))
        {
            heldKeyCode[idx] = 0;
            proc.sendKey (idx, false);
            any = true;
        }
    return any;
}

void MeltdeckEditor::releaseAllKeys()
{
    for (int idx = 0; idx < 32; ++idx)
        if (heldKeyCode[idx] != 0) { heldKeyCode[idx] = 0; proc.sendKey (idx, false); }
    for (int pd = 0; pd < 9; ++pd)
        if (heldKitKey[pd] != 0) { heldKitKey[pd] = 0; proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, heldKitDeck[pd], heldKitSlot[pd]); }
}

//==============================================================================
// MiniDeck (while the FX RACK is open)
void DeckStrip::syncCardMode()
{
    cardSeq = (bool) proc.apvts.state.getProperty ("cardSeq" + juce::String (deck), false);
    applyCardMode();
}

void ui::playSequence (MeltdeckProcessor& proc, int deck, int q)
{
    auto& kit = proc.getKit (deck);
    auto* kp = proc.apvts.getParameter (Params::d (deck, "kit"));
    const bool on = kp != nullptr && kp->getValue() > 0.5f;
    if (! on)
    {
        kit.selectPattern (q, false);   // it is the pattern the kit starts with
        if (kp != nullptr) { kp->beginChangeGesture(); kp->setValueNotifyingHost (1.f); kp->endChangeGesture(); }
        return;
    }
    kit.selectPattern (q, kit.uiStep.load() >= 0);
}

void ui::showCueMenu (MeltdeckProcessor& proc, int deck, juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader ("DECK " + juce::String (deck + 1) + "  CUE: when a sequence you pick takes over");
    const char* qn[] { "END of the playing sequence", "Next BAR", "Next 1/2 bar", "Next beat (1/4)", "Next 1/8", "Next 1/16 (from its top)", "NOW (next 1/16, same place in the bar)" };
    const int cur = proc.getKit (deck).cueQ.load();
    for (int q = 0; q < bd::KitPlayer::numCueQ; ++q)
        m.addItem (qn[q], true, cur == q, [&proc, deck, q] { proc.getKit (deck).cueQ.store (q); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

MiniDeck::MiniDeck (MeltdeckProcessor& p, int d, const SkinState& s)
    : proc (p), deck (d), col (deckCol[d]), art (p, d, s), scope (p.getDeck (d).scope, deckCol[d]), spec (p, d, deckCol[d])
{
    addAndMakeVisible (art);
    addAndMakeVisible (spec);
    addAndMakeVisible (scope);
    scope.setInterceptsMouseClicks (false, false);
    for (int c = 0; c < Params::numCues; ++c) addChildComponent (cues.add (new CuePad (p, d, c)));
    for (int q = 0; q < bd::numPats; ++q)
    {
        auto& b = seqTabs[q];
        b.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + q)));
        b.setColour (juce::TextButton::buttonOnColourId, col);
        b.setColour (juce::TextButton::textColourOnId, ck::inkC);
        b.setTooltip ("Sequence " + b.getButtonText() + ": click to play it (KIT ON if it was off; while the kit plays it takes over at the CUE timing). "
                      "Right-click: CUE timing (END, 1 BAR .. 1/16, NOW)");
        b.onClick = [this, q] { playSequence (proc, deck, q); };
        b.onRight = [this, q] { showCueMenu (proc, deck, &seqTabs[q]); };
        addChildComponent (b);
    }
    modeBtn.setColour (juce::TextButton::buttonOnColourId, col);
    modeBtn.setTooltip ("Switch between the kit's SEQUENCE tabs A - D and the 8 HOT CUES");
    modeBtn.onClick = [this]
    {
        proc.apvts.state.setProperty ("cardSeq" + juce::String (deck), ! seqMode, nullptr);
        syncMode();
        if (auto* p = getParentComponent())
            for (auto* c : p->getChildren()) if (auto* st = dynamic_cast<DeckStrip*> (c)) st->syncCardMode();
    };
    addAndMakeVisible (modeBtn);
    syncMode();
}

void MiniDeck::syncMode()
{
    seqMode = (bool) proc.apvts.state.getProperty ("cardSeq" + juce::String (deck), false);
    modeBtn.setButtonText (seqMode ? "SEQ" : "CUES");
    modeBtn.setToggleState (seqMode, juce::dontSendNotification);
    for (auto* c : cues) c->setVisible (! seqMode);
    for (auto& b : seqTabs) b.setVisible (seqMode);
}

void MiniDeck::resized()
{
    auto r = getLocalBounds().reduced (6);
    art.setBounds (r.removeFromLeft (r.getHeight()));
    r.removeFromLeft (6);
    auto pads = r.removeFromBottom (juce::jmin (34, r.getHeight() / 2));
    r.removeFromBottom (4);
    spec.setBounds (r);                                                            // the LOOP CLOCK
    scope.setBounds (art.getBounds().reduced (3, 0).removeFromBottom (14).translated (0, -3));   // a thin scope on the art
    modeBtn.setBounds (pads.removeFromRight (44).reduced (1, 3));
    pads.removeFromRight (3);
    const float cw = pads.getWidth() / (float) Params::numCues;
    for (int c = 0; c < cues.size(); ++c)
        cues[c]->setBounds (juce::Rectangle<float> (pads.getX() + c * cw, (float) pads.getY(), cw, (float) pads.getHeight()).reduced (1.5f, 2.f).toNearestInt());
    const float sw = pads.getWidth() / (float) bd::numPats;
    for (int q = 0; q < bd::numPats; ++q)
        seqTabs[q].setBounds (juce::Rectangle<float> (pads.getX() + q * sw, (float) pads.getY(), sw, (float) pads.getHeight()).reduced (2.f, 2.f).toNearestInt());
}

void MiniDeck::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    g.setColour (ck::inkC.withAlpha (0.92f));
    g.fillRoundedRectangle (r, 6.f);
    g.setColour (col.withAlpha (proc.getDeck (deck).uiPlaying.load() ? 0.9f : 0.4f));
    g.drawRoundedRectangle (r, 6.f, 1.5f);
    g.setFont (ck::mono (9.f));
    g.setColour (col);
    fitText (g, juce::String (deck + 1), r.reduced (8.f, 6.f), juce::Justification::topRight);
}

void MiniDeck::mouseDown (const juce::MouseEvent&) { if (onOpen) onOpen (deck); }

void MiniDeck::tick()
{
    scope.repaint();
    spec.tick();
    if (! seqMode) { for (auto* c : cues) c->tick(); return; }
    auto& kit = proc.getKit (deck);
    const bool running = kit.uiStep.load() >= 0;
    const int playing = running ? kit.uiPat.load() : kit.playPat.load(), cued = kit.cuedPat.load();
    const bool blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
    for (int q = 0; q < bd::numPats; ++q)
    {
        auto& b = seqTabs[q];
        const bool on = q == playing || (q == cued && blink);
        if (b.getToggleState() != on) b.setToggleState (on, juce::dontSendNotification);
        const float a = kit.patternHasNotes (q) ? 1.f : 0.45f;
        if (std::abs (b.getAlpha() - a) > 0.01f) b.setAlpha (a);
    }
}

//==============================================================================
// RACK strip (where the FX row was)
juce::Rectangle<float> RackStrip::chip (int b) const
{
    const float w = getWidth() / (float) rk::numDeckBuses;
    return { b * w, 0.f, w, (float) getHeight() };
}

void RackStrip::tick()
{
    juce::String k;
    for (int b = 0; b < rk::numBuses; ++b)
    {
        for (int q = 0; q < rk::numSlots; ++q) k << proc.rack.typeAt (b, q) << (proc.rackParam (b, q, "on") > 0.5f ? "+" : "-");
        float mx = 0.f;
        for (int q = 0; q < rk::numSlots; ++q) mx = juce::jmax (mx, proc.rack.uiLevel[b][q].load());
        k << juce::roundToInt (mx * 10.f) << ";";
    }
    if (k != sig) { sig = k; repaint(); }
}

void RackStrip::paint (juce::Graphics& g)
{
    for (int b = 0; b < rk::numDeckBuses; ++b)
    {
        auto r = chip (b).reduced (2.f, 2.f);
        const auto col = b == 0 ? ck::lime : deckCol[b - 1];
        juce::StringArray names;
        float act = 0.f;
        int kitDevs = 0;
        auto scan = [&] (int bus, bool list)
        {
            for (int q = 0; q < rk::numSlots; ++q)
                if (const int t = proc.rack.typeAt (bus, q); t >= 0)
                {
                    if (list) names.add (rk::types[t].name);
                    else ++kitDevs;
                    if (proc.rackParam (bus, q, "on") > 0.5f) act = juce::jmax (act, proc.rack.uiLevel[bus][q].load());
                }
        };
        scan (b, true);
        if (b > 0) for (int k = 0; k < rk::kitBusesPerDeck; ++k) scan (rk::kitBus (b - 1, k), false);
        // a small CRT window: dark glass, the chain in phosphor
        g.setColour (juce::Colour (0xff06100c)); g.fillRoundedRectangle (r, 5.f);
        if (act > 0.02f) { g.setColour (col.withAlpha (0.12f + 0.35f * act)); g.fillRoundedRectangle (r, 5.f); }
        g.setColour (col.withAlpha (names.isEmpty() && kitDevs == 0 ? 0.25f : 0.7f)); g.drawRoundedRectangle (r, 5.f, 1.f);
        g.setColour (juce::Colours::black.withAlpha (0.25f));
        for (float y = r.getY() + 1.f; y < r.getBottom(); y += 3.f) g.fillRect (r.getX() + 2.f, y, r.getWidth() - 4.f, 1.f);
        g.setFont (ck::mono (10.f));
        g.setColour (col);
        auto t = r.reduced (8.f, 0.f);
        fitText (g, rk::busName (b), t.removeFromLeft (54.f), juce::Justification::centredLeft);
        g.setColour (ck::paper.withAlpha (names.isEmpty() ? 0.35f : 0.85f));
        juce::String txt = names.isEmpty() ? juce::String ("(empty)") : names.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xe2\x80\xba ")));
        if (kitDevs > 0) txt << "   + KIT " << kitDevs;
        fitText (g, txt, t, juce::Justification::centredLeft);
    }
}

void RackStrip::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() > 4) return;
    for (int b = 0; b < rk::numDeckBuses; ++b)
        if (chip (b).contains (e.position)) { if (onOpenBus) onOpenBus (b); return; }
}

//==============================================================================
// FX RACK drawer
RackDrawer::Row::Row (MeltdeckProcessor& p, int b, int q, int t) : proc (p), bus (b), slot (q), type (t)
{
    const auto& ti = rk::types[t];
    const auto c = juce::Colour (ti.colour);
    onBtn = std::make_unique<ParamControl> (p, rk::id (b, q, "on"), "ON", c);
    addAndMakeVisible (*onBtn);
    for (int k = 0; k <= rk::numKnobs; ++k)
    {
        const bool isMix = k == rk::numKnobs;
        if (! isMix && juce::String (ti.knob[k]).isEmpty()) continue;
        const juce::String what = isMix ? juce::String ("mix") : "k" + juce::String (k + 1);
        auto* pc = knobs.add (new ParamControl (p, rk::id (b, q, what.toRawUTF8()), isMix ? juce::String (t == rk::delay || t == rk::reverb ? "SEND" : "MIX") : juce::String (ti.knob[k]), c));
        pc->getProperties().set ("k", isMix ? -1 : k);
        if (auto* kn = pc->getKnob(); kn != nullptr && ! isMix)
        {
            const int tt = t, kk = k;
            kn->textFromValueFunction = [tt, kk] (double v) { return rk::knobText (tt, kk, (float) v); };
            kn->popupName = ti.knob[k];
        }
        if (auto* kn = pc->getKnob(); kn != nullptr && isMix) kn->setSliderStyle (juce::Slider::LinearVertical);   // MIX / SEND: a soft slider
        addAndMakeVisible (pc);
    }
    removeBtn.setTooltip ("Take this device out of the chain");
    removeBtn.onClick = [this] { auto& pr = proc; const int bb = bus, qq = slot; juce::MessageManager::callAsync ([&pr, bb, qq] { pr.rackSet (bb, qq, -1); }); };
    addAndMakeVisible (removeBtn);
}

void RackDrawer::Row::resized()
{
    auto r = getLocalBounds().reduced (6, 4);
    auto name = r.removeFromLeft (150);
    removeBtn.setBounds (name.getRight() - 24, name.getY() + 4, 20, 20);
    onBtn->setBounds (name.getX() + 8, name.getBottom() - 30, 48, 24);
    r.removeFromLeft (12);
    auto mix = r.removeFromRight (78);
    const int kw = juce::jmin (150, r.getWidth() / rk::numKnobs);   // the same places for every device, so the rows line up
    for (auto* pc : knobs)
    {
        if ((int) pc->getProperties()["k"] < 0) { pc->setBounds (mix.withTrimmedBottom (12)); continue; }
        pc->setBounds (r.removeFromLeft (kw).withTrimmedBottom (12).reduced (4, 0));
    }
    // LIVE VIEW: the space between the knobs and MIX
    scopeArea = r.getWidth() >= 90 ? r.reduced (10, 2).toFloat() : juce::Rectangle<float>();
}

void RackDrawer::Row::paintScope (juce::Graphics& g)
{
    if (scopeArea.isEmpty()) return;
    auto& sc = proc.rack.scopes[slot];
    const auto c = juce::Colour (rk::types[type].colour).interpolatedWith (crt::phos, 0.15f);
    const auto grey = crt::phosDim.brighter (0.5f).withAlpha (0.55f);
    auto area = scopeArea;
    g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (area, 6.f);
    g.setColour (c.withAlpha (0.18f)); g.drawRoundedRectangle (area, 6.f, 1.f);
    area = area.reduced (6.f, 4.f);
    auto label = area.removeFromTop (11.f);
    g.setFont (ck::mono (8.5f));
    g.setColour (grey); g.drawText ("IN", label.removeFromLeft (18.f), juce::Justification::centredLeft);
    g.setColour (c); g.drawText ("OUT", label.removeFromLeft (26.f), juce::Justification::centredLeft);
    g.setColour (crt::phosDim.brighter (0.3f));
    auto wideR = area.withWidth (area.getWidth() * 0.64f), closeR = area.withTrimmedLeft (wideR.getWidth() + 8.f);
    g.drawText ("~1 S", label.withX (wideR.getRight() - 40.f).withWidth (40.f), juce::Justification::centredRight);
    g.drawText ("WAVE SHAPE", label.withX (closeR.getX()).withWidth (closeR.getWidth()), juce::Justification::centredRight);
    for (auto rr : { wideR, closeR })
    {
        g.setColour (c.withAlpha (0.10f)); g.drawHorizontalLine ((int) rr.getCentreY(), rr.getX(), rr.getRight());
    }
    // the wide view: min / max per block, oldest at the left
    {
        constexpr int N = rk::Rack::Scope::envN;
        const int w0 = sc.envW.load (std::memory_order_acquire);
        float pk = 0.05f;
        for (int i = 0; i < N; ++i)
            pk = juce::jmax (pk, juce::jmax (std::abs (sc.inLo[i].load (std::memory_order_relaxed)), std::abs (sc.inHi[i].load (std::memory_order_relaxed)),
                                             std::abs (sc.outLo[i].load (std::memory_order_relaxed)), std::abs (sc.outHi[i].load (std::memory_order_relaxed))));
        const float half = wideR.getHeight() * 0.5f * 0.92f / pk, cy = wideR.getCentreY(), dx = wideR.getWidth() / (float) N;
        juce::Path pin, pout;
        for (int pass = 0; pass < 2; ++pass)
        {
            auto& path = pass == 0 ? pin : pout;
            auto& lo = pass == 0 ? sc.inLo : sc.outLo;
            auto& hi = pass == 0 ? sc.inHi : sc.outHi;
            for (int i = 0; i < N; ++i)
            {
                const float v = hi[(w0 + i) % N].load (std::memory_order_relaxed), x = wideR.getX() + i * dx;
                if (i == 0) path.startNewSubPath (x, cy - v * half); else path.lineTo (x, cy - v * half);
            }
            for (int i = N - 1; i >= 0; --i) path.lineTo (wideR.getX() + i * dx, cy - lo[(w0 + i) % N].load (std::memory_order_relaxed) * half);
            path.closeSubPath();
        }
        g.setColour (grey.withAlpha (0.30f)); g.fillPath (pin);
        g.setColour (c.withAlpha (0.45f)); g.fillPath (pout);
        g.setColour (c.withAlpha (0.9f)); g.strokePath (pout, juce::PathStrokeType (0.8f));
        g.setColour (grey.withAlpha (0.7f)); g.strokePath (pin, juce::PathStrokeType (0.7f));   // the input stays readable under a loud output
    }
    // the close view: the raw samples from a rising zero crossing of the input (so the shape stands still)
    {
        constexpr int N = rk::Rack::Scope::rawN, M = 400;
        const int w0 = sc.rawW.load (std::memory_order_acquire);
        auto in = [&] (int i) { return sc.rawIn[((i % N) + N) % N].load (std::memory_order_relaxed); };
        auto out = [&] (int i) { return sc.rawOut[((i % N) + N) % N].load (std::memory_order_relaxed); };
        int start = w0 - M - 1;
        for (int j = start; j > w0 - N + 2; --j) if (in (j - 1) <= 0.f && in (j) > 0.f) { start = j; break; }
        float pk = 0.05f;
        for (int i = 0; i < M; ++i) pk = juce::jmax (pk, std::abs (in (start + i)), std::abs (out (start + i)));
        const float half = closeR.getHeight() * 0.5f * 0.92f / pk, cy = closeR.getCentreY(), dx = closeR.getWidth() / (float) (M - 1);
        juce::Path pin, pout;
        for (int i = 0; i < M; ++i)
        {
            const float x = closeR.getX() + i * dx;
            if (i == 0) { pin.startNewSubPath (x, cy - in (start) * half); pout.startNewSubPath (x, cy - out (start) * half); }
            else { pin.lineTo (x, cy - in (start + i) * half); pout.lineTo (x, cy - out (start + i) * half); }
        }
        g.setColour (grey); g.strokePath (pin, juce::PathStrokeType (1.f));
        g.setColour (c); g.strokePath (pout, juce::PathStrokeType (1.4f));
    }
}

void RackDrawer::Row::paint (juce::Graphics& g)
{
    const auto& ti = rk::types[type];
    const auto c = juce::Colour (ti.colour).interpolatedWith (crt::phos, 0.25f);
    auto r = getLocalBounds().toFloat().reduced (2.f, 2.f);
    // a panel on the screen: faint phosphor outline, the device name glowing
    g.setColour (c.withAlpha (0.05f + 0.10f * lvl)); g.fillRoundedRectangle (r, 8.f);
    g.setColour (c.withAlpha (0.30f)); g.drawRoundedRectangle (r, 8.f, 1.f);
    auto nb = r.withWidth (154.f).reduced (4.f);
    g.setColour (c.withAlpha (0.10f)); g.fillRoundedRectangle (nb, 6.f);
    g.setFont (ck::mono (15.f));
    g.setColour (c.withAlpha (0.25f));
    fitText (g, ti.name, nb.reduced (12.f, 6.f).withHeight (20.f).translated (0.f, 1.f), juce::Justification::centredLeft);
    g.setColour (c);
    fitText (g, ti.name, nb.reduced (12.f, 6.f).withHeight (20.f), juce::Justification::centredLeft);
    g.setFont (ck::mono (9.f)); g.setColour (crt::phosDim.brighter (0.4f));
    fitText (g, "SLOT " + juce::String (slot + 1), nb.reduced (12.f, 6.f).withTrimmedTop (22.f).withHeight (12.f), juce::Justification::centredLeft);
    // activity lamp: how much the device is changing the sound now
    auto lamp = juce::Rectangle<float> (9.f, 9.f).withCentre ({ nb.getRight() - 14.f, nb.getBottom() - 18.f });
    if (lvl > 0.02f) ck::glowRect (g, lamp, c, juce::jlimit (0.2f, 1.f, lvl));
    g.setColour (lvl > 0.02f ? c : ck::slateHi); g.fillEllipse (lamp);
    paintScope (g);
}

void RackDrawer::Row::paintOverChildren (juce::Graphics& g)
{
    // the real value under each knob
    g.setFont (ck::mono (9.f));
    for (auto* pc : knobs)
    {
        const int k = (int) pc->getProperties()["k"];
        const float v = proc.rackParam (bus, slot, k < 0 ? "mix" : ("k" + juce::String (k + 1)).toRawUTF8());
        g.setColour (crt::phos.withAlpha (0.85f));
        fitText (g, k < 0 ? juce::String (juce::roundToInt (v * 100.f)) + "%" : rk::knobText (type, k, v),
                 pc->getBounds().toFloat().withY ((float) pc->getBottom()).withHeight (12.f), juce::Justification::centred);
    }
}

RackDrawer::RackDrawer (MeltdeckProcessor& p, const SkinState& s) : proc (p), skin (s)
{
    setLookAndFeel (&crtLook);   // the rack is "digital": a CRT screen with soft knobs, sliders and toggles
    for (int b = 0; b < rk::numDeckBuses; ++b)
    {
        auto& t = busTabs[b];
        t.setButtonText (rk::busName (b));
        t.setColour (juce::TextButton::buttonOnColourId, b == 0 ? ck::lime : deckCol[b - 1]);
        t.setTooltip (b == 0 ? "The MAIN chain: on the master bus (after the decks are mixed, before the limiter)"
                             : "Deck " + juce::String (b) + ": its own chain (TRACK) and its 4 kit buses (KIT A - D)");
        t.onClick = [this, b]
        {
            // a deck tab keeps the part of the deck you looked at last (TRACK or a KIT bus)
            const int last = (int) proc.apvts.state.getProperty ("rackSub" + juce::String (b), 0);
            setBus (b == 0 || last <= 0 ? b : rk::kitBus (b - 1, last - 1));
        };
        addAndMakeVisible (t);
    }
    for (int k = 0; k <= rk::kitBusesPerDeck; ++k)
    {
        auto& t = subTabs[k];
        t.setButtonText (k == 0 ? juce::String ("TRACK") : "KIT " + rk::kitLetter (k - 1));
        t.setTooltip (k == 0 ? "The deck's own chain: all of the deck (track + kit), after its FX inserts, before its TRACK EQ"
                             : "KIT " + rk::kitLetter (k - 1) + ": a chain for the kit ranks and slices you send here "
                               "(in the KIT, right-click a rank: SEND TO FX BUS). It joins the kit after the chain");
        t.onClick = [this, k]
        {
            const int d = rk::deckOfBus (bus);
            if (d < 0) return;
            setBus (k == 0 ? d + 1 : rk::kitBus (d, k - 1));
        };
        addChildComponent (t);
    }
    addBtn.setTooltip ("Add a device to the end of this chain (8 at most)");
    addBtn.onClick = [this]
    {
        juce::PopupMenu m;
        for (int t = 0; t < rk::numTypes; ++t) m.addItem (t + 1, rk::types[t].name);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addBtn), [sp = juce::Component::SafePointer<RackDrawer> (this)] (int r)
        { if (sp != nullptr && r > 0) sp->addDevice (r - 1); });
    };
    copyBtn.setTooltip ("Copy this whole chain, with its settings, to another bus (its chain is replaced). Each copy then has its own settings");
    copyBtn.onClick = [this]
    {
        juce::PopupMenu m;
        for (int b = 0; b < rk::numBuses; ++b) if (b != bus) m.addItem (b + 1, rk::busName (b));   // (MAIN, the decks, every KIT bus)
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&copyBtn), [sp = juce::Component::SafePointer<RackDrawer> (this)] (int r)
        { if (sp != nullptr && r > 0) { sp->proc.backup ("before rack copy"); sp->proc.rackCopyBus (sp->bus, r - 1); } });
    };
    clearBtn.setTooltip ("Take every device out of this chain");
    clearBtn.onClick = [this] { proc.backup ("before rack clear"); proc.rackClear (bus); };
    closeBtn.setTooltip ("Close the FX RACK (the decks come back)");
    closeBtn.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : { &addBtn, &copyBtn, &clearBtn, &closeBtn }) addAndMakeVisible (b);
    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible (view);
    setBus ((int) proc.apvts.state.getProperty ("rackBus", 0));
}

RackDrawer::~RackDrawer() { proc.rack.scopeBus.store (-1); setLookAndFeel (nullptr); }

void RackDrawer::setBus (int b)
{
    bus = juce::jlimit (0, rk::numBuses - 1, b);
    proc.apvts.state.setProperty ("rackBus", bus, nullptr);
    const int d = rk::deckOfBus (bus), sub = rk::kitOfBus (bus) + 1;   // sub: 0 = TRACK, 1..4 = KIT A-D
    if (d >= 0) proc.apvts.state.setProperty ("rackSub" + juce::String (d + 1), sub, nullptr);
    for (int i = 0; i < rk::numDeckBuses; ++i) busTabs[i].setToggleState (i == (d < 0 ? 0 : d + 1), juce::dontSendNotification);
    for (int k = 0; k <= rk::kitBusesPerDeck; ++k)
    {
        subTabs[k].setVisible (d >= 0);
        subTabs[k].setToggleState (k == sub, juce::dontSendNotification);
        subTabs[k].setColour (juce::TextButton::buttonOnColourId, d >= 0 ? deckCol[d] : ck::lime);
    }
    builtSig.clear();
    rebuild();
    repaint();
}

std::vector<int> RackDrawer::chain() const
{
    std::vector<int> c;
    for (int q = 0; q < rk::numSlots; ++q) if (proc.rack.typeAt (bus, q) >= 0) c.push_back (q);
    return c;
}

void RackDrawer::addDevice (int type)
{
    // the first empty slot after the last device (the chain stays in order)
    int last = -1;
    for (int q = 0; q < rk::numSlots; ++q) if (proc.rack.typeAt (bus, q) >= 0) last = q;
    int at = -1;
    for (int q = last + 1; q < rk::numSlots && at < 0; ++q) at = q;
    if (at < 0) for (int q = 0; q < rk::numSlots && at < 0; ++q) if (proc.rack.typeAt (bus, q) < 0) at = q;
    if (at < 0) return;   // full
    proc.rackSet (bus, at, type);
    rebuild();
}

void RackDrawer::rebuild()
{
    juce::String sig = juce::String (bus) + ":";
    for (int q = 0; q < rk::numSlots; ++q) sig << proc.rack.typeAt (bus, q) << ",";
    if (sig == builtSig) return;
    builtSig = sig;
    rows.clear();
    int y = 0;
    for (int q : chain())
    {
        auto* r = rows.add (new Row (proc, bus, q, proc.rack.typeAt (bus, q)));
        holder.addAndMakeVisible (r);
        r->setBounds (0, y, juce::jmax (100, view.getWidth() - 10), rowH);
        y += rowH + 6;
    }
    holder.setSize (juce::jmax (100, view.getWidth() - 10), juce::jmax (1, y));
    addBtn.setEnabled ((int) rows.size() < rk::numSlots);
    repaint();
}

void RackDrawer::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (30);
    for (auto& t : busTabs) t.setBounds (top.removeFromLeft (86).reduced (2, 0));
    closeBtn.setBounds (top.removeFromRight (80).reduced (2, 0));
    top.removeFromRight (12);
    clearBtn.setBounds (top.removeFromRight (64).reduced (2, 0));
    copyBtn.setBounds (top.removeFromRight (84).reduced (2, 0));
    top.removeFromLeft (18);
    for (auto& t : subTabs) t.setBounds (top.removeFromLeft (juce::jmin (76, top.getWidth() / (1 + rk::kitBusesPerDeck))).reduced (2, 2));
    r.removeFromTop (8);
    listArea = r.removeFromLeft (listW);
    addBtn.setBounds (listArea.getX(), listArea.getY(), listArea.getWidth() - 8, 28);
    r.removeFromLeft (8);
    view.setBounds (r);
    builtSig.clear();
    rebuild();
}

juce::Rectangle<float> RackDrawer::listItem (int i) const
{
    return { (float) listArea.getX(), (float) listArea.getY() + 36.f + i * 34.f, (float) listArea.getWidth() - 8.f, 30.f };
}

void RackDrawer::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    // the TV: a dark bezel, then the glass (a faint phosphor glow from the middle)
    g.setColour (juce::Colour (0xff111312)); g.fillRoundedRectangle (r, 12.f);
    const auto scr = r.reduced (4.f);
    {
        juce::ColourGradient cg (juce::Colour (0xff0b1d18), scr.getCentreX(), scr.getCentreY(), crt::glass, scr.getX(), scr.getY(), true);
        g.setGradientFill (cg);
        g.fillRoundedRectangle (scr, 10.f);
    }
    const int bd0 = rk::deckOfBus (bus);
    const auto busCol = (bd0 < 0 ? ck::lime : deckCol[bd0]).interpolatedWith (crt::phos, 0.3f);
    g.setColour (busCol.withAlpha (0.35f));
    g.drawRoundedRectangle (scr, 10.f, 1.5f);
    // grab line at the top (the drawer edge)
    g.setColour (crt::phosDim);
    g.fillRoundedRectangle (r.getCentreX() - 30.f, 3.f, 60.f, 3.f, 1.5f);
    // the chain list
    const auto c = chain();
    g.setFont (ck::mono (11.f));
    for (int i = 0; i < (int) c.size(); ++i)
    {
        const int q = c[(size_t) i];
        const int t = proc.rack.typeAt (bus, q);
        auto it = listItem (i);
        if (dragFrom == i) it = it.withY (dragY - 15.f);
        const auto tc = juce::Colour (rk::types[t].colour).interpolatedWith (crt::phos, 0.25f);
        const bool on = proc.rackParam (bus, q, "on") > 0.5f;
        g.setColour (tc.withAlpha (on ? 0.10f : 0.04f)); g.fillRoundedRectangle (it, 6.f);
        g.setColour (tc.withAlpha (on ? 0.55f : 0.2f)); g.drawRoundedRectangle (it, 6.f, 1.f);
        g.setColour (on ? tc : crt::phosDim);
        fitText (g, rk::types[t].name, it.reduced (12.f, 0.f).withTrimmedRight (40.f), juce::Justification::centredLeft);
        auto lamp = juce::Rectangle<float> (10.f, 10.f).withCentre ({ it.getRight() - 30.f, it.getCentreY() });
        g.setColour (on ? tc : ck::slateHi); g.fillEllipse (lamp);
        g.setColour (crt::phosDim.brighter (0.5f));
        fitText (g, juce::String::charToString (0xd7), juce::Rectangle<float> (it.getRight() - 18.f, it.getY(), 16.f, it.getHeight()), juce::Justification::centred);
    }
    if (dragFrom >= 0 && dragTo >= 0)
    {
        const auto d = listItem (dragTo);
        g.setColour (busCol); g.fillRect (d.getX(), d.getY() - 3.f, d.getWidth(), 2.f);
    }
    if (c.empty())
    {
        g.setColour (crt::phosDim.brighter (0.4f)); g.setFont (ck::mono (11.f));
        fitText (g, "EMPTY CHAIN", listItem (0), juce::Justification::centred);
        auto vr = view.getBounds().toFloat();
        g.setFont (ck::mono (13.f));
        g.setColour (crt::phos.withAlpha (0.7f));
        const juce::String more = rk::kitOfBus (bus) >= 0 ? " To send a kit rank (or one slice) here: in the KIT, right-click the rank > SEND TO FX BUS." : "";
        g.drawFittedText (rk::busName (bus) + ": no devices yet. Press + FX to add one (up to 8). The same device can sit on every bus, each with its own settings." + more,
                          vr.reduced (40.f).toNearestInt(), juce::Justification::centred, 4, 0.8f);
    }
    g.setColour (crt::phosDim.brighter (0.4f)); g.setFont (ck::mono (9.f));
    fitText (g, juce::String ((int) c.size()) + " / " + juce::String (rk::numSlots) + "  DRAG TO REORDER",
             juce::Rectangle<float> ((float) listArea.getX(), (float) listArea.getBottom() - 14.f, (float) listArea.getWidth() - 8.f, 12.f), juce::Justification::centredLeft);
}

void RackDrawer::paintOverChildren (juce::Graphics& g)
{
    crt::glassOver (g, getLocalBounds().toFloat().reduced (4.f), (float) (juce::Time::getMillisecondCounterHiRes() * 0.001));
}

void RackDrawer::mouseDown (const juce::MouseEvent& e)
{
    const auto c = chain();
    for (int i = 0; i < (int) c.size(); ++i)
    {
        const auto it = listItem (i);
        if (! it.contains (e.position)) continue;
        const int q = c[(size_t) i];
        if (e.position.x > it.getRight() - 20.f) { proc.rackSet (bus, q, -1); rebuild(); return; }          // x
        if (e.position.x > it.getRight() - 40.f) { proc.setRackParam (bus, q, "on", proc.rackParam (bus, q, "on") > 0.5f ? 0.f : 1.f); repaint(); return; }   // lamp
        dragFrom = i; dragTo = -1; dragY = e.position.y;
        // scroll its knobs into view
        if (i < rows.size()) view.setViewPosition (0, juce::jmax (0, rows[i]->getY() - 4));
        return;
    }
}

void RackDrawer::mouseDrag (const juce::MouseEvent& e)
{
    if (dragFrom < 0 || e.getDistanceFromDragStart() < 4) return;
    const int n = (int) chain().size();
    dragY = e.position.y;
    dragTo = juce::jlimit (0, juce::jmax (0, n - 1), (int) std::floor ((e.position.y - listItem (0).getY() + 15.f) / 34.f));
    repaint();
}

void RackDrawer::mouseUp (const juce::MouseEvent&)
{
    if (dragFrom >= 0 && dragTo >= 0 && dragTo != dragFrom)
    {
        const auto c = chain();
        if (dragFrom < (int) c.size() && dragTo < (int) c.size()) proc.rackMove (bus, c[(size_t) dragFrom], c[(size_t) dragTo]);
        rebuild();
    }
    dragFrom = dragTo = -1;
    repaint();
}

void RackDrawer::tick()
{
    rebuild();   // a change from elsewhere (undo, a session, the tests)
    proc.rack.scopeBus.store (isVisible() ? bus : -1);   // LIVE VIEW: only the bus on screen keeps its sound
    for (auto* r : rows)
    {
        if (! r->scopeArea.isEmpty()) r->repaint (r->scopeArea.getSmallestIntegerContainer().expanded (1));
        const float l = proc.rack.uiLevel[bus][r->slot].load();
        if (std::abs (l - r->lvl) > 0.02f) { r->lvl = l; r->repaint (0, 0, 170, r->getHeight()); }
    }
    static int n = 0;
    if (++n % 4 == 0) repaint();   // the knob values, the list, and the CRT glass (its band rolls down)
}

//==============================================================================
// Spectro: now the LOOP CLOCK (see the header)
Spectro::Spectro (MeltdeckProcessor& p, int d, juce::Colour c) : proc (p), deck (d), col (c)
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
    setTooltip ("LOOP CLOCK: where this deck is in its loop (the kit pattern, the LOOP, or 1 bar). Use it to time the next sequence");
}

double Spectro::loopBeats() const
{
    auto prm = [this] (const char* id) { return proc.apvts.getRawParameterValue (Params::d (deck, id))->load(); };
    auto& kit = proc.getKit (deck);
    if (prm ("kit") > 0.5f && kit.getKitForGui() != nullptr) return juce::jmax (1, kit.patSteps (kit.uiPatG[0].load())) / 4.0;
    if (prm ("loop") > 0.5f) return juce::jmax (0.0625, (double) prm ("loopLen"));
    return Params::barBeatsFor ((int) proc.apvts.getRawParameterValue ("timeSig")->load());
}

void Spectro::tick()
{
    for (auto* c = (juce::Component*) this; c->getParentComponent() != nullptr; c = c->getParentComponent()) if (! c->isVisible()) return;   // hidden: no work
    if (getWidth() <= 0) return;
    auto prm = [this] (const char* id) { return proc.apvts.getRawParameterValue (Params::d (deck, id))->load(); };
    auto& d = proc.getDeck (deck);
    auto& kit = proc.getKit (deck);
    const bool wasLive = live;
    live = d.uiPlaying.load();
    barBeats = Params::barBeatsFor ((int) proc.apvts.getRawParameterValue ("timeSig")->load());
    lenBeats = loopBeats();
    const double beat = proc.uiBeat.load();
    cued = -1; cueFrac = -1.0; pat = -1;
    if (prm ("kit") > 0.5f && kit.getKitForGui() != nullptr && kit.uiStepG[0].load() >= 0)
    {
        // the kit pattern (DRUMS page): its own step, so a pattern that started mid-bar still reads right
        mode = 2;
        pat = kit.uiPatG[0].load();
        const int ps = juce::jmax (1, kit.patSteps (pat));
        const double sub = (beat * 4.0) - std::floor (beat * 4.0);
        const double st = juce::jlimit (0.0, (double) ps, kit.uiStepG[0].load() + (live ? sub : 0.0));
        frac = st / ps;
        cued = kit.cuedG[0].load();
        if (cued >= 0)
        {
            // where it takes over: END = the end; else the next 1 bar / 1/2 / beat / 1/8 / 1/16 of the master clock
            const int q = kit.cueQ.load();
            if (q == 0) cueFrac = 1.0;
            else
            {
                const long long qs = kit.cueQSteps (q), abs = (long long) std::floor (beat * 4.0 + 1.0e-6);
                const long long to = qs - (((abs % qs) + qs) % qs);
                cueFrac = std::fmod ((kit.uiStepG[0].load() + (double) to) / ps, 1.0);
            }
        }
    }
    else if (prm ("loop") > 0.5f && d.uiLoopLen.load() > 0.0)
    {
        mode = 1;
        const double ll = d.uiLoopLen.load(), ls = d.uiLoopStart.load();
        frac = juce::jlimit (0.0, 1.0, (d.uiPos.load() - ls) / ll);
    }
    else
    {
        mode = 0;
        frac = std::fmod (std::fmod (beat, lenBeats) + lenBeats, lenBeats) / lenBeats;
    }
    const int px = (int) (frac * getWidth()), bt = (int) std::floor (frac * lenBeats);
    if (px != lastPx || bt != lastBeat || live != wasLive || cued >= 0)
    {
        if (live && px != lastPx) ++columnsDrawn;
        lastPx = px; lastBeat = bt;
        repaint();
    }
}

void Spectro::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.fillAll (juce::Colour (0xff07080c));
    const float a = live ? 1.f : 0.45f;
    const double lb = juce::jmax (0.0625, lenBeats), bb = juce::jmax (0.25, barBeats);
    const int bars = juce::jmax (1, (int) std::ceil (lb / bb - 1.0e-6));
    auto xAt = [&] (double beats) { return r.getX() + (float) (beats / lb) * r.getWidth(); };
    auto lane = r.reduced (2.f, 0.f).withTrimmedTop (13.f).withTrimmedBottom (12.f);
    const double nowB = frac * lb;
    const int curBar = (int) std::floor (nowB / bb), curBeat = (int) std::floor (nowB);
    // bars: blocks (the bar now brighter), with their numbers
    for (int b = 0; b < bars; ++b)
    {
        const float x0 = xAt (b * bb) + 1.f, x1 = xAt (juce::jmin (lb, (b + 1) * bb)) - 1.f;
        auto br = juce::Rectangle<float> (x0, lane.getY(), juce::jmax (1.f, x1 - x0), lane.getHeight());
        g.setColour (col.withAlpha ((b == curBar ? 0.22f : (b % 2 == 0 ? 0.10f : 0.06f)) * a));
        g.fillRoundedRectangle (br, 2.f);
        if (br.getWidth() > 12.f)
        {
            g.setFont (ck::mono (8.f));
            g.setColour (juce::Colours::white.withAlpha ((b == curBar ? 0.9f : 0.4f) * a));
            g.drawText (juce::String (b + 1), br.reduced (2.f, 1.f), juce::Justification::topLeft, false);
        }
    }
    // played so far
    g.setColour (col.withAlpha (0.45f * a));
    g.fillRect (lane.withWidth (juce::jmax (0.f, xAt (nowB) - lane.getX())).withTrimmedTop (lane.getHeight() * 0.55f));
    // beats: ticks; the beat now lit
    for (int k = 0; k < (int) std::ceil (lb - 1.0e-6); ++k)
    {
        const float x = xAt (k);
        const bool barLine = std::fmod ((double) k, bb) < 1.0e-6;
        if (k == curBeat && live)
        {
            g.setColour (col.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (x, lane.getY(), xAt (juce::jmin (lb, k + 1.0)) - x, lane.getHeight()).reduced (1.f, 2.f));
        }
        if (k > 0)
        {
            g.setColour (juce::Colours::white.withAlpha ((barLine ? 0.6f : 0.18f) * a));
            g.fillRect (x - (barLine ? 1.f : 0.5f), barLine ? lane.getY() : lane.getBottom() - lane.getHeight() * 0.35f, barLine ? 2.f : 1.f,
                        barLine ? lane.getHeight() : lane.getHeight() * 0.35f);
        }
    }
    // the cue point: where a cued pattern takes over
    if (cued >= 0 && cueFrac >= 0.0)
    {
        const float x = juce::jmin (r.getRight() - 2.f, xAt (cueFrac * lb));
        const bool blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
        g.setColour (juce::Colours::white.withAlpha (blink ? 0.95f : 0.55f));
        g.fillRect (x - 1.f, r.getY() + 11.f, 2.f, r.getHeight() - 22.f);
        g.setFont (ck::mono (9.f));
        const juce::String t = juce::String::charToString ((juce::juce_wchar) ('A' + cued));
        g.drawText (t, juce::Rectangle<float> (x - 16.f, lane.getBottom() - 12.f, 14.f, 12.f), juce::Justification::centredRight, false);
    }
    // the playhead
    if (live)
    {
        const float x = xAt (nowB);
        g.setColour (juce::Colours::white);
        g.fillRect (x - 1.f, r.getY() + 10.f, 2.f, r.getHeight() - 20.f);
    }
    // top: what loops and where (pattern, bar n / N); bottom: the countdown to the end
    g.setFont (ck::mono (9.f));
    g.setColour (juce::Colours::white.withAlpha (0.85f * a));
    juce::String head = mode == 2 ? juce::String::charToString ((juce::juce_wchar) ('A' + juce::jmax (0, pat))) + "  " : (mode == 1 ? juce::String ("LOOP  ") : juce::String());
    if (mode != 0) head << "BAR " << (curBar + 1) << "/" << bars;
    else head << "BEAT " << (curBeat + 1) << "/" << (int) std::round (bb);
    g.drawText (head, r.reduced (4.f, 1.f).removeFromTop (12.f), juce::Justification::left, true);
    const double left = juce::jmax (0.0, lb - nowB);
    const juce::String cnt = mode == 0 ? juce::String() : (left >= bb ? juce::String (left / bb, 1) + " BARS LEFT" : juce::String (left, 1) + " BEATS LEFT");
    g.setColour ((left <= 1.0 && live ? juce::Colours::white : juce::Colours::white.withAlpha (0.6f)) .withMultipliedAlpha (a));
    g.drawText (cnt, r.reduced (4.f, 1.f).removeFromBottom (11.f), juce::Justification::right, true);
    g.setColour (col.withAlpha (0.55f));
    g.drawRect (r, 1.f);
}
