#include "PluginEditor.h"
#include "BinaryData.h"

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

void Knob::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    resetClick = e.mods.isAltDown();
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
    if (resetClick) { resetClick = false; return; }
    juce::Slider::mouseUp (e);
    if (! dragged && onClickToType && ! (learnActive && learnActive())) onClickToType();
}

//==============================================================================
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
    label.setMinimumHorizontalScale (0.6f);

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
        slider->setTooltip ("Drag (slow = fine). Click the number to type, e.g. 128, 1/4, 2 bars, 50%. Alt-click resets. Shift-drag ignores magnets.");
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
    typer->grabKeyboardFocus();
}

void ParamControl::finishTyping (bool commit)
{
    if (typer == nullptr) return;
    if (commit && typer->getText().trim().isNotEmpty())
        slider->setValue (slider->getValueFromText (typer->getText()), juce::sendNotificationSync);
    juce::Component::SafePointer<ParamControl> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe) safe->typer.reset(); }); // don't delete it inside its own callback
    typer->setVisible (false);
}

void ParamControl::resized()
{
    auto r = getLocalBounds();
    if (button) { button->setBounds (r); return; }
    if (label.isVisible()) label.setBounds (r.removeFromBottom (10));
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
    juce::Path p;
    for (int x = 0; x < show; ++x)
    {
        const float v = juce::jlimit (-1.f, 1.f, buf.data[(size_t) ((start + x) & (N - 1))]);
        const float px = r.getX() + r.getWidth() * x / (show - 1), py = r.getCentreY() - v * r.getHeight() * 0.44f;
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
void ArtView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
    auto s = proc.getDeck (deck).getSampleForGui();
    g.setColour (ink);
    g.fillRoundedRectangle (r.translated (2.5f, 2.5f), 6.f);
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
            g.drawText (juce::String (deck + 1), r.translated (2.f, 2.f), juce::Justification::centred);
            g.setColour (juce::Colours::white);
            g.drawText (juce::String (deck + 1), r, juce::Justification::centred);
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
    if (zoom <= 0) { v0 = 0.0; v1 = len; return true; }
    const double spb = proc.getDeck (deck).gridFor (*s).spbAt (proc.getDeck (deck).uiPos.load());
    const double span = zoomBeats[juce::jlimit (0, 5, zoom)] * spb;
    v0 = proc.getDeck (deck).uiPos.load() - span * 0.5;   // playhead stays centred while zoomed
    v1 = v0 + span;
    return true;
}

void Waveform::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (ink);
    g.fillRoundedRectangle (r, 5.f);
    auto& d = proc.getDeck (deck);
    auto s = d.getSampleForGui();
    double v0 = 0, v1 = 1;
    if (s == nullptr || s->peaks.empty() || ! getView (v0, v1))
    {
        g.setColour (dim);
        g.setFont (bold (12.f));
        g.drawText ("DROP AUDIO HERE / LOAD / RECORD INTO THIS DECK", r, juce::Justification::centred);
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
                g.drawText (juce::String (k / 4 + 1), juce::Rectangle<float> (x + 2.f, r.getY() + 1.f, 30.f, 10.f), juce::Justification::left);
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
        g.drawText ("CHOP", cr.reduced (3.f, 1.f), juce::Justification::topRight);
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
        g.drawText (mash > 0.01f ? "GLITCH  MASH" : "GLITCH", gr.reduced (3.f, 1.f), juce::Justification::bottomRight);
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
                    g.setColour (stemCol[st].withAlpha (0.1f));
                    g.drawVerticalLine ((int) px, juce::jmax (r.getY(), y - hgt), y);
                    continue;
                }
                const float h = juce::jmin (y - r.getY(), hgt * stemGain[st]);
                auto c = rainbow ? juce::Colour::fromHSV (std::fmod (t * 0.12f + x / (float) W * 0.8f + k * 0.18f, 1.f), 0.85f, 1.f, 1.f) : stemCol[st];
                g.setColour (c.withAlpha (0.9f));
                g.drawVerticalLine ((int) px, y - h, y);
                y -= h;
            }
            g.setColour (juce::Colours::white.withAlpha (0.5f));
            g.fillRect (px, y - 1.f, 1.f, 1.f);
        }
        else
        {
            juce::Colour c = s->binColours.empty() ? juce::Colours::white : s->binColours[(size_t) best];
            if (rainbow) c = juce::Colour::fromHSV (std::fmod (t * 0.12f + x / (float) W * 0.8f, 1.f), 0.85f, 1.f, 1.f);
            const float h = juce::jmin (1.f, amp) * H;
            g.setColour (c.withAlpha (0.9f));
            g.drawVerticalLine ((int) px, base - h, base);
            g.setColour (c.brighter (0.6f));
            g.fillRect (px, base - h, 1.f, 1.2f);
        }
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
            g.drawText (juce::String (k + 1), tag, juce::Justification::centred);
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
        g.drawText (juce::String (cIdx + 1), tag, juce::Justification::centred);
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
        g.drawText ("FREQ COLOUR", r.reduced (5.f, 2.f), juce::Justification::topRight);
    }
    g.setColour (juce::Colour (0xff3a3f4a));
    g.drawRoundedRectangle (r, 5.f, 1.f);
}

void Waveform::seekTo (float x)
{
    double v0 = 0, v1 = 1;
    auto s = proc.getDeck (deck).getSampleForGui();
    if (proc.learnMode.load() || getWidth() <= 0 || s == nullptr || ! getView (v0, v1)) return;
    const double pos = v0 + (v1 - v0) * x / getWidth();
    proc.sendCommand (MeltdeckProcessor::CmdType::Seek, deck, 0, juce::jlimit (0.0, 1.0, pos / s->length()));
}
void Waveform::mouseDown (const juce::MouseEvent& e)
{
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
    seekTo ((float) e.x);
}
void Waveform::mouseDrag (const juce::MouseEvent& e)
{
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
    if (zoom == 0) seekTo ((float) e.x);   // zoomed view scrolls with the playhead, so drag-seek only when unzoomed
}
void Waveform::mouseUp (const juce::MouseEvent& e)
{
    if (loopDrag && ! e.mouseWasDraggedSinceMouseDown()) seekTo ((float) e.x);
    loopDrag = false;
    repaint();
}

//==============================================================================
BigBpm::BigBpm (MeltdeckProcessor& p, int d, juce::Colour c) : proc (p), deck (d), accent (c)
{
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
    g.setColour (ink);
    g.fillRoundedRectangle (r.translated (2.f, 2.f), 5.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0b1210), r.getX(), r.getY(), juce::Colour (0xff050807), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.f);
    // LCD scanlines
    g.setColour (juce::Colours::white.withAlpha (0.025f));
    for (float y = r.getY() + 1; y < r.getBottom(); y += 2.f) g.drawHorizontalLine ((int) y, r.getX() + 2, r.getRight() - 2);

    const float master = (float) proc.uiBpm.load();
    const float v = param()->convertFrom0to1 (param()->getValue());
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
    g.drawText (deck < 0 ? "BPM" : (synced ? "MASTER" : "TRACK BPM"), r.reduced (5.f, 2.f).removeFromTop (12.f), juce::Justification::left);
    const float shown = showsMaster() ? master : v;
    g.setColour (numCol.withAlpha (0.25f));
    g.setFont (bold (juce::jmin (30.f, r.getHeight() * 0.52f)));
    auto numArea = r.reduced (4.f, 0.f).withTrimmedTop (r.getHeight() * 0.18f).withTrimmedBottom (r.getHeight() * 0.24f);
    g.drawText ("888.8", numArea.translated (0.f, 0.f), juce::Justification::centred);   // ghost segments
    g.setColour (numCol);
    g.drawText (juce::String (shown, 1), numArea, juce::Justification::centred);
    g.setFont (bold (8.5f));
    g.setColour (deck >= 0 && sub.contains ("ON GRID") ? stemCol[0].withAlpha (0.85f) : dim);
    if (deck >= 0 && synced) g.setColour (dim.brighter (0.3f));
    g.drawText (sub, r.reduced (4.f, 2.f).removeFromBottom (11.f), juce::Justification::centred);

    if (deck >= 0)
    {
        auto lamp = lampArea();
        g.setColour (synced ? stemCol[0] : panel2);
        g.fillRoundedRectangle (lamp, 3.f);
        g.setColour (ink);
        g.drawRoundedRectangle (lamp, 3.f, 1.2f);
        g.setFont (bold (8.5f));
        g.setColour (synced ? ink : dim);
        g.drawText ("SYNC", lamp, juce::Justification::centred);
    }
    g.setColour (accent.withAlpha (0.6f));
    g.drawRoundedRectangle (r, 5.f, 1.4f);
    drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
}

void BigBpm::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    if (proc.learnMode.load()) return;
    if (deck >= 0 && lampArea().contains (e.position))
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
        juce::MessageManager::callAsync ([safe] { if (safe) safe->typer.reset(); });
    };
    typer->onReturnKey = [finish] { finish (true); };
    typer->onEscapeKey = [finish] { finish (false); };
    typer->onFocusLost = [finish] { finish (true); };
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
    g.drawText (srcName + (silent ? "  NO SIGNAL" : "  " + juce::String (juce::roundToInt (db)) + " dB"), r.reduced (3.f, 0.f).removeFromBottom (r.getHeight() * 0.55f),
                juce::Justification::centredLeft);
}

//==============================================================================
CuePad::CuePad (MeltdeckProcessor& p, int d, int c) : proc (p), deck (d), cue (c)
{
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
        g.drawText ("S", juce::Rectangle<float> (r.getX() + 2.f, r.getY() + 2.f, 11.f, 10.f), juce::Justification::centred);
    }
    const auto key = padKeyLabel (proc, deck, cue);
    if (key.isNotEmpty())
    {
        auto kb = juce::Rectangle<float> (r.getRight() - 13.f, r.getY() + 2.f, 11.f, 10.f);
        g.setColour (ink.withAlpha (0.75f));
        g.fillRoundedRectangle (kb, 2.f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (bold (8.f));
        g.drawText (key, kb, juce::Justification::centred);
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
            g.drawText (juce::String (cue + 1), r.translated (down ? 1.f : 0.f, down ? 1.f : 0.f), juce::Justification::centred);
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
    g.setColour (ink);
    g.fillRoundedRectangle (r.translated (down ? 1.f : 2.5f, down ? 1.f : 2.5f), 4.f);
    if (down) r.translate (1.5f, 1.5f);
    auto c = set ? deckCol[deck] : panel2;
    if (down) c = c.brighter (0.5f);
    g.setGradientFill (juce::ColourGradient (c.brighter (0.2f), r.getX(), r.getY(), c.darker (0.3f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 4.f);
    g.setColour (ink);
    g.drawRoundedRectangle (r, 4.f, 1.8f);
    g.setColour (set ? ink : dim);
    g.setFont (bold (13.f));
    g.drawText (juce::String (cue + 1), r, juce::Justification::centred);
    drawLearnOverlay (g, *this, proc, (int) getProperties()["lt"]);
}

void CuePad::mouseDown (const juce::MouseEvent& e)
{
    if (proc.learnMode.load()) return; // editor handles learn selection
    if (e.mods.isShiftDown() || e.mods.isPopupMenu()) { proc.sendCommand (MeltdeckProcessor::CmdType::CueClear, deck, cue); return; }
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
    // grip: a down-right arrow out of a tray ("take it out")
    auto ic = (label.isEmpty() ? b : b.removeFromLeft (b.getHeight())).reduced (b.getHeight() * 0.24f);
    juce::Path a;
    a.startNewSubPath (ic.getX(), ic.getCentreY());
    a.lineTo (ic.getRight(), ic.getCentreY());
    a.startNewSubPath (ic.getRight() - ic.getWidth() * 0.38f, ic.getY() + ic.getHeight() * 0.12f);
    a.lineTo (ic.getRight(), ic.getCentreY());
    a.lineTo (ic.getRight() - ic.getWidth() * 0.38f, ic.getBottom() - ic.getHeight() * 0.12f);
    g.strokePath (a, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (label.isNotEmpty())
    {
        g.setFont (ck::mono (9.5f));
        g.drawText (label, b.withTrimmedRight (3.f), juce::Justification::centredLeft, false);
    }
}

void DragOut::mouseDrag (const juce::MouseEvent& e)
{
    if (started || e.getDistanceFromDragStart() < 5 || makeFile == nullptr) return;
    if (ready != nullptr && ! ready()) return;
    started = true;
    auto f = makeFile();
    if (! f.existsAsFile()) return;
    flashUntil = juce::Time::getMillisecondCounter() + 600;
    repaint();
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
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
        g.drawText (label, juce::Rectangle<float> (d + 5.f, 0.f, getWidth() - d - 5.f, (float) getHeight()), juce::Justification::centredLeft, false);
    }
}

//==============================================================================
namespace
{
const juce::Colour kitRowCol[] { ck::red, ck::orange, ck::lime, ck::sky, ck::tan, ck::pink, juce::Colour (0xffb98cff), ck::cyan.withRotatedHue (0.05f),
                                 ck::green.brighter (0.4f), deckCol[0] };
const char* kitKnobNames[] { "VOL", "PIT", "ATK", "SUS", "LO", "MID", "HI" };
}

KitPage::KitPage (MeltdeckProcessor& p, int d, juce::Colour c, const SkinState& s)
    : proc (p), deck (d), col (c), skin (s), dragAll (c, "DRAG KIT OUT")
{
    onBtn = std::make_unique<ParamControl> (p, Params::d (d, "kit"), "Kit On", c);
    lenBox = std::make_unique<ParamControl> (p, Params::d (d, "kitLen"), "Length", c);
    trackBtn = std::make_unique<ParamControl> (p, Params::d (d, "kitTrack"), "Track", c);
    lenBox->setLabelVisible (false);
    onBtn->getButton()->setTooltip ("Play the breakdown kit in place of the track (it follows this deck's play / pause)");
    trackBtn->getButton()->setTooltip ("Keep the track playing under the kit");
    for (auto* ctl : std::initializer_list<juce::Component*> { onBtn.get(), lenBox.get(), trackBtn.get(), &grooveBtn, &diceAllBtn, &clearBtn, &scanBtn,
                                                             &prevBtn, &nextBtn, &status, &dragAll })
        addAndMakeVisible (ctl);
    status.setFont (ck::mono (10.f));
    status.setColour (juce::Label::textColourId, ck::phos);
    status.setJustificationType (juce::Justification::centredLeft);
    auto& kit = proc.getKit (d);
    grooveBtn.setTooltip ("Back to the track's own groove");
    grooveBtn.onClick = [this] { proc.getKit (deck).loadGroove(); repaint(); };
    diceAllBtn.setTooltip ("Roll a new part on every row (from the track's groove and its hits)");
    diceAllBtn.onClick = [this] { for (int r = 0; r < bd::numRows; ++r) proc.getKit (deck).randomizeRow (r, totalSteps(), rnd); repaint(); };
    clearBtn.setTooltip ("Clear every row");
    clearBtn.onClick = [this] { proc.getKit (deck).clearPattern(); repaint(); };
    scanBtn.setTooltip ("Break the track down again (keeps your pattern)");
    scanBtn.onClick = [this] { proc.breakDown (deck); };
    prevBtn.onClick = [this] { page = juce::jmax (0, pageFirst() / 32 - 1); manualUntil = juce::Time::getMillisecondCounter() + 4000; repaint(); };
    nextBtn.onClick = [this] { page = juce::jmin ((totalSteps() - 1) / 32, pageFirst() / 32 + 1); manualUntil = juce::Time::getMillisecondCounter() + 4000; repaint(); };
    dragAll.setTooltip ("Drag the whole kit (pattern length, at the master tempo) into your DAW as a WAV");
    dragAll.ready = [this] { return proc.getKit (deck).getKitForGui() != nullptr; };
    dragAll.makeFile = [this] { return proc.renderKitToFile (deck, (1 << bd::numRows) - 1, "Kit"); };

    for (int r = 0; r < bd::numRows; ++r)
    {
        auto rc = kitRowCol[r];
        auto& q = kit.rs[r];
        std::atomic<float>* vals[] { &q.vol, &q.pitch, &q.attack, &q.sustain, &q.low, &q.mid, &q.high };
        const double lo[] { 0.0, -24.0, -1.0, -1.0, -15.0, -15.0, -15.0 }, hi[] { 1.5, 24.0, 1.0, 1.0, 15.0, 15.0, 15.0 };
        const double def[] { 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
        for (int k = 0; k < 7; ++k)
        {
            auto* kn = knobs.add (new Knob());
            addAndMakeVisible (kn);
            kn->setRange (lo[k], hi[k], k == 1 ? 1.0 : 0.0);
            kn->defaultValue = def[k];
            kn->setDoubleClickReturnValue (true, def[k]);
            kn->setColour (juce::Slider::rotarySliderFillColourId, rc);
            kn->setValue (vals[k]->load(), juce::dontSendNotification);
            kn->setPopupDisplayEnabled (true, true, nullptr);
            auto* target = vals[k];
            kn->onValueChange = [kn, target] { target->store ((float) kn->getValue()); };
            const char* full[] { "Volume", "Pitch (semitones)", "Attack: soften / punch", "Sustain: shorten / stretch", "Low EQ (dB)", "Mid EQ (dB)", "High EQ (dB)" };
            kn->setTooltip (juce::String (bd::rowNames[r]) + " " + full[k] + ". Double-click resets.");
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
        auto* m = mk (muteB, "M", rec);
        m->setToggleState (q.mute.load(), juce::dontSendNotification);
        m->onClick = [this, r, m] { proc.getKit (deck).rs[r].mute.store (m->getToggleState()); };
        auto* so = mk (soloB, "S", learn);
        so->setToggleState (q.solo.load(), juce::dontSendNotification);
        so->onClick = [this, r, so] { proc.getKit (deck).rs[r].solo.store (so->getToggleState()); };
        auto* dc = diceB.add (new juce::TextButton ("?"));
        addAndMakeVisible (dc);
        dc->setTooltip ("Dice: roll a new " + juce::String (bd::rowNames[r]).toLowerCase() + " part");
        dc->onClick = [this, r] { proc.getKit (deck).randomizeRow (r, totalSteps(), rnd); repaint(); };
        auto* dg = drags.add (new DragOut (rc));
        addAndMakeVisible (dg);
        dg->setTooltip ("Drag this row (pattern length, master tempo) into your DAW as a WAV");
        dg->ready = [this, r] { return proc.getKit (deck).rowHasHits (r); };
        dg->makeFile = [this, r] { return proc.renderKitToFile (deck, 1 << r, juce::String (bd::rowNames[r]).toLowerCase().replaceCharacter (' ', '_')); };
    }
}

KitPage::Cols KitPage::cols() const
{
    Cols c {};
    const float W = (float) getWidth();
    c.name = 0.f; c.hitL = 60.f; c.hitName = c.hitL + 14.f; c.hitR = c.hitName + 96.f; c.dice = c.hitR + 16.f;
    c.grid = c.dice + 28.f;
    c.drag = W - 24.f; c.s = c.drag - 24.f; c.m = c.s - 22.f; c.knobs = c.m - 7 * 25.f - 4.f;
    c.gridW = c.knobs - 8.f - c.grid;
    return c;
}

void KitPage::resized()
{
    auto c = cols();
    auto h = getLocalBounds().removeFromTop (26);
    onBtn->setBounds (h.removeFromLeft (64).reduced (1, 0));
    trackBtn->setBounds (h.removeFromLeft (58).reduced (1, 0));
    lenBox->setBounds (h.removeFromLeft (80).reduced (1, 0));
    // over the grid: < status / bars ... GROOVE DICE ALL CLEAR RESCAN >
    prevBtn.setBounds ((int) c.grid, h.getY(), 22, 24);
    nextBtn.setBounds ((int) (c.grid + c.gridW) - 22, h.getY(), 22, 24);
    auto rb = juce::Rectangle<int> ((int) c.grid + 26, h.getY(), (int) c.gridW - 52, 24);
    scanBtn.setBounds (rb.removeFromRight (64).reduced (1, 0));
    clearBtn.setBounds (rb.removeFromRight (56).reduced (1, 0));
    diceAllBtn.setBounds (rb.removeFromRight (72).reduced (1, 0));
    grooveBtn.setBounds (rb.removeFromRight (68).reduced (1, 0));
    rb.removeFromRight (6);
    status.setBounds (rb);
    dragAll.setBounds ((int) c.knobs + 2, h.getY(), getWidth() - (int) c.knobs - 2, 24);
    for (int r = 0; r < bd::numRows; ++r)
    {
        auto rr = rowRect (r);
        const int y = (int) rr.getY(), rh = (int) rr.getHeight();
        for (int k = 0; k < 7; ++k) knobs[r * 7 + k]->setBounds ((int) c.knobs + k * 25, y, 25, rh);
        muteB[r]->setBounds ((int) c.m, y + 3, 20, rh - 6);
        soloB[r]->setBounds ((int) c.s, y + 3, 20, rh - 6);
        drags[r]->setBounds ((int) c.drag + 2, y + 3, 22, rh - 6);
        diceB[r]->setBounds ((int) c.dice, y + 3, 22, rh - 6);
    }
}

int KitPage::pageFirst() const
{
    const int total = totalSteps();
    const int pages = juce::jmax (1, (total + 31) / 32);
    const int ps = proc.getKit (deck).uiStep.load();
    if (ps >= 0 && juce::Time::getMillisecondCounter() > manualUntil) return juce::jlimit (0, pages - 1, ps / 32) * 32;
    return juce::jlimit (0, pages - 1, page) * 32;
}

void KitPage::setSel (int row, int sel, bool audition)
{
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    if (k == nullptr || k->rows[row].empty()) return;
    const int n = (int) k->rows[row].size();
    sel = ((sel % n) + n) % n;
    kit.rs[row].sel.store (sel);
    if (audition) proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, row * 256 + sel);
    repaint();
}

void KitPage::tick()
{
    auto& kit = proc.getKit (deck);
    const int st = kit.uiState.load();
    auto k = kit.getKitForGui();
    juce::String t;
    if (st == 1) t = "BREAKING DOWN...";
    else if (k == nullptr) t = proc.getDeck (deck).getSampleForGui() != nullptr ? "WAITING" : "DROP A TRACK";
    else
    {
        int rows = 0, hits = 0;
        for (auto& r : k->rows) { rows += r.empty() ? 0 : 1; hits += (int) r.size(); }
        t = juce::String (k->fromStems ? "FROM STEMS" : "FROM MIX") + "  " + juce::String (rows) + " ROWS / " + juce::String (hits) + " HITS";
    }
    status.setText (t, juce::dontSendNotification);
    const int first = pageFirst();
    page = first / 32;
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
        muteB[r]->setToggleState (q.mute.load(), juce::dontSendNotification);
        soloB[r]->setToggleState (q.solo.load(), juce::dontSendNotification);
        const bool has = k != nullptr && ! k->rows[r].empty();
        for (int kk = 0; kk < 7; ++kk) knobs[r * 7 + kk]->setAlpha (has ? 1.f : 0.3f);
        diceB[r]->setEnabled (has);
    }
    prevBtn.setEnabled (totalSteps() > 32);
    nextBtn.setEnabled (totalSteps() > 32);
    repaint();
}

void KitPage::paint (juce::Graphics& g)
{
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    auto c = cols();
    const bool on = proc.apvts.getRawParameterValue (Params::d (deck, "kit"))->load() > 0.5f;
    const int total = totalSteps(), first = pageFirst(), count = juce::jmin (32, total - first);
    const int playing = kit.uiStep.load();
    const float cw = c.gridW / 32.f;

    // header line 2: bar readout over the grid, knob names over the chain
    g.setFont (ck::mono (9.f));
    g.setColour (ck::stencil);
    const float ly = 28.f;
    {
        const int bars = total / bd::stepsPerBar;
        juce::String rd = "BARS " + juce::String (first / bd::stepsPerBar + 1) + "-" + juce::String (juce::jmin (bars, first / bd::stepsPerBar + 2))
                        + " / " + juce::String (bars);
        g.drawText (rd, juce::Rectangle<float> (c.hitL, 28.f - 2.f, c.dice - c.hitL + 24.f, 11.f), juce::Justification::centredRight);
        // whole-pattern position strip
        auto strip = juce::Rectangle<float> (c.grid, ly, c.gridW, 6.f);
        g.setColour (ck::inkC); g.fillRect (strip);
        g.setColour (col.withAlpha (0.5f));
        g.fillRect (strip.getX() + strip.getWidth() * first / (float) total, strip.getY(), strip.getWidth() * count / (float) total, strip.getHeight());
        if (playing >= 0) { g.setColour (ck::paper); g.fillRect (strip.getX() + strip.getWidth() * playing / (float) total, strip.getY() - 1.f, 2.f, strip.getHeight() + 2.f); }
    }
    g.setColour (ck::stencil);
    for (int kk = 0; kk < 7; ++kk) g.drawText (kitKnobNames[kk], juce::Rectangle<float> (c.knobs + kk * 25.f, ly - 2.f, 25.f, 11.f), juce::Justification::centred);
    g.drawText ("M", juce::Rectangle<float> (c.m, ly - 2.f, 20.f, 11.f), juce::Justification::centred);
    g.drawText ("S", juce::Rectangle<float> (c.s, ly - 2.f, 20.f, 11.f), juce::Justification::centred);
    g.drawText ("HIT", juce::Rectangle<float> (c.hitL, ly - 2.f, 60.f, 11.f), juce::Justification::centredLeft);

    bool anySolo = false;
    for (auto& q : kit.rs) anySolo |= q.solo.load();
    for (int r = 0; r < bd::numRows; ++r)
    {
        auto rr = rowRect (r);
        auto rc = kitRowCol[r];
        const bool has = k != nullptr && ! k->rows[r].empty();
        const bool audible = has && ! kit.rs[r].mute.load() && (! anySolo || kit.rs[r].solo.load());
        if (r % 2 == 0) { g.setColour (ck::inkC.withAlpha (0.25f)); g.fillRect (rr); }
        // name + level
        const float lvl = juce::jlimit (0.f, 1.f, kit.uiRowLevel[r].load() * 1.6f);
        auto nm = juce::Rectangle<float> (c.name + 2.f, rr.getY() + 3.f, c.hitL - 6.f, rr.getHeight() - 6.f);
        g.setColour (ck::inkC); g.fillRoundedRectangle (nm, 3.f);
        if (lvl > 0.02f && audible) ck::glowRect (g, nm.withWidth (nm.getWidth() * lvl), rc, 0.5f * lvl + 0.2f);
        g.setColour (has ? (audible ? rc : rc.withAlpha (0.45f)) : ck::stencil.withAlpha (0.35f));
        g.setFont (ck::mono (10.5f));
        g.drawText (bd::rowNames[r], nm.reduced (5.f, 0.f), juce::Justification::centredLeft);
        // hit selector: < name >
        auto lcd = juce::Rectangle<float> (c.hitName, rr.getY() + 3.f, c.hitR - c.hitName, rr.getHeight() - 6.f);
        g.setColour (ck::screen); g.fillRect (lcd);
        g.setColour (ck::slateLo); g.drawRect (lcd, 1.f);
        g.setColour (has ? ck::stencil : ck::stencil.withAlpha (0.25f));
        g.setFont (ck::mono (11.f));
        g.drawText ("<", juce::Rectangle<float> (c.hitL, rr.getY(), 14.f, rr.getHeight()), juce::Justification::centred);
        g.drawText (">", juce::Rectangle<float> (c.hitR, rr.getY(), 14.f, rr.getHeight()), juce::Justification::centred);
        if (has)
        {
            const int sel = juce::jlimit (0, (int) k->rows[r].size() - 1, kit.rs[r].sel.load());
            g.setColour (ck::phos);
            g.setFont (ck::mono (10.f));
            g.drawText (k->rows[r][(size_t) sel].name, lcd.reduced (4.f, 0.f), juce::Justification::centredLeft);
            g.setColour (ck::phos.withAlpha (0.5f));
            g.drawText (juce::String (sel + 1) + "/" + juce::String (k->rows[r].size()), lcd.reduced (4.f, 0.f), juce::Justification::centredRight);
        }
        else
        {
            g.setColour (ck::stencil.withAlpha (0.3f));
            g.setFont (ck::mono (10.f));
            g.drawText (kit.uiState.load() == 1 ? "..." : "--", lcd.reduced (4.f, 0.f), juce::Justification::centredLeft);
        }
        // steps
        for (int kk = 0; kk < 32; ++kk)
        {
            const int st = first + kk;
            auto cell = juce::Rectangle<float> (c.grid + kk * cw, rr.getY(), cw, rr.getHeight()).reduced (cw > 14.f ? 1.5f : 1.f, 3.f);
            if (st >= total) { g.setColour (ck::inkC.withAlpha (0.4f)); g.fillRect (cell); continue; }
            const int v = kit.pat[r][st].load();
            const bool beat = st % 4 == 0;
            if (skin.skin == cockpit)
                drawCockpitStep (g, cell, v != 0, (has ? rc : ck::stencil).withAlpha (on && audible ? 1.f : 0.45f), beat, false);
            else
            {
                g.setColour (v != 0 ? rc : juce::Colour (beat ? 0xff3a3f4a : 0xff2a2e36));
                g.fillRoundedRectangle (cell, 2.f);
            }
            if (v != 0 && has && k->rows[r].size() > 1)
            {
                g.setColour (ck::inkC);
                g.setFont (ck::mono (juce::jlimit (7.f, 10.f, cw * 0.5f)));
                g.drawText (juce::String (v), cell, juce::Justification::centred);
            }
            if (st == playing)
            {
                g.setColour (ck::paper.withAlpha (0.85f));
                ck::brackets (g, cell.expanded (1.f, 2.f), 3.f, 1.2f);
            }
            if (kk > 0 && st % bd::stepsPerBar == 0)
            {
                g.setColour (ck::stencil.withAlpha (0.5f));
                g.fillRect (cell.getX() - (cw > 14.f ? 1.5f : 1.f) - 0.5f, rr.getY() + 1.f, 1.f, rr.getHeight() - 2.f);
            }
        }
    }
}

void KitPage::mouseDown (const juce::MouseEvent& e)
{
    dragRow = -1;
    lastStep = -1;
    const auto p = e.position;
    if (p.y < headH) return;
    const int r = (int) ((p.y - headH) / rowH);
    if (r < 0 || r >= bd::numRows) return;
    auto c = cols();
    auto& kit = proc.getKit (deck);
    auto k = kit.getKitForGui();
    const bool has = k != nullptr && ! k->rows[r].empty();
    if (p.x >= c.hitL && p.x < c.hitName) { setSel (r, kit.rs[r].sel.load() - 1, true); return; }
    if (p.x >= c.hitR && p.x < c.dice) { setSel (r, kit.rs[r].sel.load() + 1, true); return; }
    if ((p.x >= c.hitName && p.x < c.hitR) || p.x < c.hitL) { if (has) setSel (r, kit.rs[r].sel.load(), true); return; }
    if (p.x >= c.grid && p.x < c.grid + c.gridW && has)
    {
        const int st = pageFirst() + (int) ((p.x - c.grid) / (c.gridW / 32.f));
        if (st >= totalSteps()) return;
        const int want = kit.rs[r].sel.load() + 1;
        const int cur = kit.pat[r][st].load();
        // click: place the row's hit; clicking the same hit clears it. Drag keeps doing what the click did.
        dragVal = (cur == want && ! e.mods.isAltDown()) ? 0 : want;
        dragRow = r;
        kit.pat[r][st].store ((int8_t) dragVal);
        lastStep = st;
        if (dragVal != 0 && kit.uiStep.load() < 0) proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, deck, r * 256 + dragVal - 1);
        manualUntil = juce::Time::getMillisecondCounter() + 2500;
        repaint();
    }
}

void KitPage::mouseDrag (const juce::MouseEvent& e)
{
    if (dragRow < 0) return;
    auto c = cols();
    const int st = pageFirst() + (int) ((e.position.x - c.grid) / (c.gridW / 32.f));
    if (st == lastStep || st < 0 || st >= totalSteps() || e.position.x < c.grid || e.position.x >= c.grid + c.gridW) return;
    lastStep = st;
    proc.getKit (deck).pat[dragRow][st].store ((int8_t) dragVal);
    manualUntil = juce::Time::getMillisecondCounter() + 2500;
    repaint();
}

void KitPage::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // scroll over a hit name to flip through the row's hits
    auto c = cols();
    if (e.position.y < headH || e.position.x < c.hitL || e.position.x >= c.dice) return;
    const int r = (int) ((e.position.y - headH) / rowH);
    if (r < 0 || r >= bd::numRows) return;
    setSel (r, proc.getKit (deck).rs[r].sel.load() + (w.deltaY > 0 ? -1 : 1), false);
}

DeckStrip::DeckStrip (MeltdeckProcessor& p, int d, const SkinState& s)
    : Plate (s, deckCol[d], 11 + d * 17), proc (p), deck (d), col (deckCol[d]),
      art (p, d, s), scope (p.getDeck (d).scope, deckCol[d]),
      bpm (p, d, deckCol[d]),
      playBtn (p, "PLAY", p.targetForPlay (d)), stopBtn (p, "STOP", -1), wave (p, d, s), vis (s, deckCol[d], 11 + d * 17)
{
    addAndMakeVisible (vis);
    vis.setLabel ("VIS-" + juce::String (d + 1) + "  SIGNAL MONITOR");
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
    for (auto* c : std::initializer_list<juce::Component*> { &title, &info, &trackTitle, &trackArtist, &stemStatus, &art, &scope,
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
    zoomKnob.setValue ((double) (int) proc.apvts.state.getProperty ("zoom" + juce::String (d), 0), juce::dontSendNotification);
    wave.zoom = (int) zoomKnob.getValue();
    zoomKnob.onValueChange = [this]
    {
        wave.zoom = (int) zoomKnob.getValue();
        proc.apvts.state.setProperty ("zoom" + juce::String (deck), wave.zoom, nullptr);
        wave.repaint();
    };
    zoomKnob.setTooltip ("Waveform zoom: whole track / 32 / 16 / 8 / 4 / 1 bar");
    zoomLabel.setText ("ZOOM", juce::dontSendNotification);
    zoomLabel.setFont (bold (9.f));
    zoomLabel.setColour (juce::Label::textColourId, dim);
    zoomLabel.setJustificationType (juce::Justification::centred);

    playBtn.setColour (juce::TextButton::buttonOnColourId, col);
    stemsBtn.setColour (juce::TextButton::buttonOnColourId, stemCol[0]);
    loadBtn.onClick = [this] { chooseFile(); };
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
        if (t != pgKit) add (pageCtrls[t], tabIds[t], (juce::String (tabNames[t]) + " On").toRawUTF8(), col);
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

    // Pages
    auto page = [&] (int pg, const char* id, const char* label) { add (pageCtrls[pg], id, label, col); };
    page (pgLoop, "loopLen", "Loop Len");
    pageHelp[pgLoop] = "LOOP: repeats the next Loop Len from the grid point at the playhead.";
    page (pgRepeat, "repLen", "Repeat Len");
    pageHelp[pgRepeat] = "REPEAT: beat-repeats Repeat Len; the track keeps running underneath (slip).";
    page (pgStutter, "stutRate", "Rate"); page (pgStutter, "stutRoll", "Roll"); page (pgStutter, "stutDecay", "Decay");
    pageHelp[pgStutter] = "STUTTER: retriggers a grid slice of Rate. Roll speeds it up while held, Decay fades each hit.";
    page (pgChop, "chopRate", "Step"); page (pgChop, "chopLen", "Len"); page (pgChop, "chopPos", "Pos");
    pageHelp[pgChop] = "CHOP: every Step, plays a grid slice picked from a Len-long window placed by Pos.";
    page (pgGlitch, "glitchGrid", "Step"); page (pgGlitch, "glitchLen", "Len"); page (pgGlitch, "glitchPos", "Pos");
    page (pgGlitch, "glitchAmt", "Chance"); page (pgGlitch, "glitchSize", "Size"); page (pgGlitch, "mash", "Mash");
    page (pgGlitch, "glitchMode", "Mode");
    pageHelp[pgGlitch] = "GLITCH: like Chop, but each Step rolls Chance and plays a glitch (Mode). Mash corrupts it.";
    page (pgTime, "tdDepth", "Depth"); page (pgTime, "tdMode", "Mode");
    pageHelp[pgTime] = "TIME: tape stop, wobble, half time, warp or rewind while held.";
    page (pgSeq, "seqRate", "Step");
    pageHelp[pgSeq] = "";   // the SEQ page shows the six effect lanes; the sequencer itself is under the waveform
    page (pgPads, "sliceMode", "Slice By"); page (pgPads, "sliceRange", "Range"); page (pgPads, "sliceGrid", "Space"); page (pgPads, "slices", "Track Cuts");
    page (pgPads, "hitLen", "Length"); page (pgPads, "hitMode", "Trigger"); page (pgPads, "hitQ", "Hit Quant");
    page (pgPads, "hitVoices", "Voices");
    page (pgPads, "sliceSnap", "Snap");
    pageHelp[pgPads] = "PADS: pads, MIDI (ch 2-5) and KEYS play slices, taken from cue 1 over Range, Space apart. Length: To Next slice, a note value, or Hold.";
    page (pgMore, "cueMode", "Cue Mode"); page (pgMore, "wrap", "Wrap"); page (pgMore, "hitVel", "Velocity");
    pageHelp[pgMore] = "Cue Mode: Trigger or Gate (plays while held). Wrap: loop the whole sample. Velocity: hits follow how hard you play.";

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
    takeDrag.setTooltip ("Drag this deck's file from the last TAKE into your DAW (arm the deck and record a TAKE first)");
    takeDrag.ready = [this] { return proc.lastTakeFile (deck + 1).existsAsFile(); };
    takeDrag.makeFile = [this] { return proc.lastTakeFile (deck + 1); };
    addAndMakeVisible (takeDrag);
    muteBtn = std::make_unique<ParamControl> (p, Params::d (d, "mute"), "M", rec);
    soloBtn = std::make_unique<ParamControl> (p, Params::d (d, "solo"), "S", learn);
    armBtn = std::make_unique<ParamControl> (p, Params::d (d, "arm"), "Arm", rec);
    armBtn->getButton()->setTooltip ("Arm: this deck gets its own file when you record a TAKE (top bar)");
    addAndMakeVisible (*armBtn);
    muteBtn->getButton()->setTooltip ("Mute this deck");
    soloBtn->getButton()->setTooltip ("Solo: only soloed decks are heard");
    addAndMakeVisible (*muteBtn);
    addAndMakeVisible (*soloBtn);
    helpLabel.setFont (juce::FontOptions (11.f));
    helpLabel.setColour (juce::Label::textColourId, dim);
    helpLabel.setJustificationType (juce::Justification::centredLeft);
    helpLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (helpLabel);

    for (int st = 0; st < Params::numStems; ++st)
    {
        add (stemKnobs, Params::stemVolIDs[st], Params::stemShort[st], stemCol[st])->setLabelVisible (false);
        auto* m = add (stemMutes, Params::stemMuteIDs[st], Params::stemShort[st], panel2);
        // lit in the stem colour while audible, dark when muted
        m->getButton()->setColour (juce::TextButton::buttonColourId, stemCol[st]);
        m->getButton()->setColour (juce::TextButton::textColourOffId, ink);
        m->getButton()->setColour (juce::TextButton::textColourOnId, dim);
        m->getButton()->setTooltip (juce::String (Params::stemNames[st]) + ": click to mute");
    }
    setFocus ((int) proc.apvts.state.getProperty ("focus" + juce::String (d), (int) pgChop));
}

void DeckStrip::setFocus (int pg)
{
    focus = juce::jlimit (0, (int) numPages - 1, pg);
    proc.apvts.state.setProperty ("focus" + juce::String (deck), focus, nullptr);
    for (int p = 0; p < numPages; ++p)
        for (auto* c : pageCtrls[p]) c->setVisible (p == focus && ! collapsed);
    seqGrid->setVisible (focus == pgSeq && ! collapsed);
    seqClear.setVisible (focus == pgSeq && ! collapsed);
    kitPage->setVisible (focus == pgKit && ! collapsed);
    seqStrip->setVisible (focus != pgKit && ! collapsed);
    for (auto* pd : pads) pd->setVisible (collapsed || focus != pgKit);
    helpLabel.setText (pageHelp[focus], juce::dontSendNotification);
    helpLabel.setVisible (focus != pgSeq && focus != pgKit && ! collapsed);
    resized();
    repaint();
}

void DeckStrip::paintOverChildren (juce::Graphics& g)
{
    // focused tab: a bar under it in the deck colour
    juce::Component* ft = focus < pgMore ? (juce::Component*) tabs[focus] : (juce::Component*) &moreTab;
    if (ft != nullptr && ! collapsed)
    {
        auto b = ft->getBounds().toFloat();
        g.setColour (col);
        g.fillRoundedRectangle (b.getX() + 4.f, b.getBottom() + 1.f, b.getWidth() - 8.f, 3.f, 1.5f);
    }
    if (dragOver)
    {
        g.setColour (col);
        g.drawRoundedRectangle (body().reduced (2.f), 8.f, 3.f);
    }
}

void DeckStrip::setCollapsed (bool c)
{
    collapsed = c;
    for (auto* comp : std::initializer_list<juce::Component*> { &info, &trackArtist, &stemStatus, &stemsBtn, &gridBtn, &zoomKnob, &zoomLabel,
                                                               &loadBtn, &moreTab, stretchBox.get(), seqStrip.get(), armBtn.get(), &takeDrag })
        comp->setVisible (! c);
    for (auto* t : tabs) t->setVisible (! c);
    for (auto* t : sideToggles) t->setVisible (! c);
    for (auto* k : mixKnobs) k->setVisible (! c);
    for (auto* k : stemKnobs) k->setVisible (! c);
    for (auto* k : stemMutes) k->setVisible (! c);
    vis.compact = c;
    vis.setLabel (c ? juce::String() : "VIS-" + juce::String (deck + 1) + "  SIGNAL MONITOR");
    setFocus (focus);   // page controls follow, and relayout
}

void DeckStrip::mouseDown (const juce::MouseEvent&)
{
    if (collapsed && onSelect != nullptr && ! proc.learnMode.load()) onSelect();
}

// Screen bezels and the deck's name tag, drawn on the plate under the controls
void DeckStrip::paint (juce::Graphics& g)
{
    Plate::paint (g);
    if (skin.skin != cockpit) return;
    drawScreenBezel (g, wave.getBounds().toFloat(), collapsed ? 3.f : 5.f);
    drawScreenBezel (g, art.getBounds().toFloat(), collapsed ? 3.f : 4.f);
    // name tag: black stencil plate behind the title, like the map labels
    auto t = title.getBounds().toFloat().reduced (1.f, 2.f);
    juce::Path tag;
    tag.addQuadrilateral (t.getX() + 6.f, t.getY(), t.getRight(), t.getY(), t.getRight() - 6.f, t.getBottom(), t.getX(), t.getBottom());
    g.setColour (ck::inkC); g.fillPath (tag);
    g.setColour (col.withAlpha (0.6f)); g.strokePath (tag, juce::PathStrokeType (1.f));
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
    if (collapsed) layoutCard (body().toNearestInt().reduced (14, 8));
    else           layoutOpen (body().toNearestInt().reduced (16, 10));
}

// Slim card: art, name, transport + mute/solo, waveform, the 8 pads, tempo, mini screen
void DeckStrip::layoutCard (juce::Rectangle<int> r)
{
    const int h = r.getHeight();
    auto artBox = r.removeFromLeft (h).reduced (2);
    art.setBounds (artBox);
    scope.setBounds (artBox.reduced (3, 0).removeFromBottom (14).translated (0, -3));
    r.removeFromLeft (10);
    auto infoCol = r.removeFromLeft (236);
    auto row1 = infoCol.removeFromTop (h / 2 + 2);
    title.setBounds (row1.removeFromLeft (72));
    playBtn.setBounds (row1.removeFromLeft (60).reduced (1));
    stopBtn.setBounds (row1.removeFromLeft (50).reduced (1));
    muteBtn->setBounds (row1.removeFromLeft (26).reduced (1));
    soloBtn->setBounds (row1.removeFromLeft (26).reduced (1));
    trackTitle.setBounds (infoCol);
    r.removeFromLeft (10);
    vis.setBounds (r.removeFromRight (150).expanded (0, 4));
    r.removeFromRight (6);
    outJack.setBounds (r.removeFromRight (46).withSizeKeepingCentre (46, 24));
    r.removeFromRight (6);
    bpm.setBounds (r.removeFromRight (96));
    r.removeFromRight (10);
    auto padRow = r.removeFromRight (Params::numCues * 40).withSizeKeepingCentre (Params::numCues * 40, juce::jmin (32, h));
    for (auto* p : pads) p->setBounds (padRow.removeFromLeft (40));
    r.removeFromRight (10);
    wave.setBounds (r.reduced (2, 3));
}

// The open deck: the full console
void DeckStrip::layoutOpen (juce::Rectangle<int> r)
{
    // header: name tag, track, transport, mute / solo / arm ... stretch + key / rev / quant, file info
    auto row1 = r.removeFromTop (26);
    title.setBounds (row1.removeFromLeft (84));
    row1.removeFromLeft (8);
    info.setBounds (row1.removeFromRight (74));
    auto sideArea = row1.removeFromRight (3 * 54 + 64);
    stretchBox->setBounds (sideArea.removeFromLeft (64).reduced (1, 0));
    for (auto* t : sideToggles) t->setBounds (sideArea.removeFromLeft (54).reduced (1, 0));
    row1.removeFromRight (10);
    outJack.setBounds (row1.removeFromRight (48).reduced (0, 1));
    row1.removeFromRight (2);
    takeDrag.setBounds (row1.removeFromRight (58).reduced (1));
    row1.removeFromRight (6);
    armBtn->setBounds (row1.removeFromRight (46).reduced (1));
    soloBtn->setBounds (row1.removeFromRight (30).reduced (1));
    muteBtn->setBounds (row1.removeFromRight (30).reduced (1));
    row1.removeFromRight (8);
    gridBtn.setBounds (row1.removeFromRight (54).reduced (1));
    stemsBtn.setBounds (row1.removeFromRight (92).reduced (1));
    stopBtn.setBounds (row1.removeFromRight (54).reduced (1));
    playBtn.setBounds (row1.removeFromRight (64).reduced (1));
    loadBtn.setBounds (row1.removeFromRight (54).reduced (1));
    row1.removeFromRight (8);
    trackTitle.setBounds (row1.removeFromLeft (row1.getWidth() * 2 / 3));
    trackArtist.setBounds (row1);
    r.removeFromTop (10);

    // left column: artwork (scope over its bottom), big tempo, zoom
    auto left = r.removeFromLeft (120);
    auto artBox = left.removeFromTop (112).withSizeKeepingCentre (108, 108);
    art.setBounds (artBox);
    scope.setBounds (artBox.reduced (6, 0).removeFromBottom (24).translated (0, -6));
    left.removeFromTop (10);
    bpm.setBounds (left.removeFromTop (96));
    left.removeFromTop (8);
    auto zoomCol = left.removeFromTop (76).withSizeKeepingCentre (64, 76);
    zoomLabel.setBounds (zoomCol.removeFromBottom (12));
    zoomKnob.setBounds (zoomCol);
    r.removeFromLeft (14);

    // right column: the VIS screen, mixer, stems
    auto right = r.removeFromRight (340);
    r.removeFromRight (14);
    const int waveH = 204;
    const bool kitView = focus == pgKit;
    vis.setBounds (right.removeFromTop (waveH + 6).translated (0, -3));
    right.removeFromTop (8);
    auto mix = right.removeFromTop (132);
    const int mw = mix.getWidth() / 3, mh = mix.getHeight() / 2;
    for (int k = 0; k < mixKnobs.size(); ++k)
        mixKnobs[k]->setBounds (mix.getX() + (k % 3) * mw, mix.getY() + (k / 3) * mh, mw, mh);
    right.removeFromTop (6);
    stemStatus.setBounds (right.removeFromTop (14));
    auto stemBlock = right.removeFromTop (88);
    auto stemBtns = stemBlock.removeFromBottom (24);
    const int sw = stemBlock.getWidth() / Params::numStems;
    for (int st = 0; st < Params::numStems; ++st)
    {
        stemKnobs[st]->setBounds (stemBlock.removeFromLeft (sw));
        stemMutes[st]->setBounds (stemBtns.removeFromLeft (sw).reduced (3, 0));
    }

    // centre: the big screen, pads, the sequencer, then the effect pages
    // KIT view: a shorter screen and no pads / strip, so the breakdown rows get the room
    const int kitRowsH = KitPage::headH + bd::numRows * KitPage::rowH;
    wave.setBounds (r.removeFromTop (kitView ? juce::jmax (90, r.getHeight() - kitRowsH - 46) : waveH).reduced (2, 0));
    r.removeFromTop (kitView ? 8 : 12);
    if (! kitView)
    {
        auto padRow = r.removeFromTop (36);
        const int pw = padRow.getWidth() / Params::numCues;
        for (auto* p : pads) p->setBounds (padRow.removeFromLeft (pw));
        r.removeFromTop (8);
        seqStrip->setBounds (r.removeFromTop (52));
        r.removeFromTop (10);
    }
    auto tRow = r.removeFromTop (26);
    const int tw = tRow.getWidth() / (tabs.size() + 1);
    for (auto* t : tabs) t->setBounds (tRow.removeFromLeft (tw).reduced (2, 0));
    moreTab.setBounds (tRow.reduced (2, 0));
    r.removeFromTop (8);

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

void DeckStrip::refresh()
{
    vis.setLook (getLook());
    auto& d = proc.getDeck (deck);
    auto s = d.getSampleForGui();
    info.setText (s ? juce::String (s->length() / s->sampleRate, 1) + "s " + s->file.getFileExtension().substring (1).toUpperCase() : "EMPTY", juce::dontSendNotification);
    // "Artist – Title" on the main line; album on the dim line beside it
    trackTitle.setText (s ? (s->info.artist.isNotEmpty() ? s->info.artist + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 ")) : juce::String())
                              + s->info.title : juce::String(), juce::dontSendNotification);
    trackTitle.setTooltip (trackTitle.getText());
    trackArtist.setText (s ? s->info.album : juce::String(), juce::dontSendNotification);
    playBtn.setToggleState (d.uiPlaying.load(), juce::dontSendNotification);
    for (int t = 0; t < tabs.size(); ++t)
        if (tabParam[t] != nullptr) tabs[t]->setToggleState (tabParam[t]->load() > 0.5f, juce::dontSendNotification);
    playBtn.setButtonText (d.uiPlaying.load() ? "PAUSE" : "PLAY");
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
    else stat = s != nullptr ? "Press STEMS to split" : "";
    stemsBtn.setButtonText (btn);
    stemsBtn.setToggleState (s != nullptr && s->hasStems, juce::dontSendNotification);
    stemsBtn.setEnabled (s != nullptr && ! s->hasStems && st != StemSeparator::running && st != StemSeparator::building);
    stemStatus.setText (stat, juce::dontSendNotification);
    stemStatus.setTooltip (stat);
    const bool hasStems = s != nullptr && s->hasStems;
    for (auto* k : stemKnobs) k->setAlpha (hasStems ? 1.f : 0.45f);
    mixKnobs[4]->setAlpha (proc.apvts.getRawParameterValue (Params::d (deck, "sync"))->load() > 0.5f ? 0.35f : 1.f);   // Rate only matters with Sync off
    if (focus == pgSeq) seqGrid->repaint();
    if (focus == pgKit && ! collapsed) kitPage->tick();
    else seqStrip->tick();
    for (auto* m : stemMutes) m->setAlpha (hasStems ? 1.f : 0.45f);

    wave.repaint();
    art.repaint();
    scope.repaint();
    bpm.repaint();
    for (auto* p : pads) p->repaint();
}

void DeckStrip::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load sample into deck " + juce::String (deck + 1), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f.existsAsFile() && ! proc.loadFile (deck, f))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Meltdeck", "Couldn't read " + f.getFileName());
    });
}

void DeckStrip::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();
    if (! files.isEmpty()) proc.loadFile (deck, juce::File (files[0]));
    if (collapsed && onSelect != nullptr) onSelect();   // dropping a track on a card opens that deck
}

//==============================================================================
FxUnit::FxUnit (MeltdeckProcessor& p, int u, const juce::StringArray& ids, const juce::StringArray& labels, juce::Colour c, const SkinState& s, int seed)
    : Plate (s, c, seed), proc (p), unit (u), vis (s, c, seed)
{
    vis.compact = true;
    addAndMakeVisible (vis);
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

void FxUnit::refresh()
{
    vis.setLook (getLook());
    const bool sq = proc.apvts.getRawParameterValue (Params::fxSeqID (unit))->load() > 0.5f;
    lane->setAlpha (sq ? 1.f : 0.35f);
    lane->repaint();
    // while M is on the deck targets don't apply (they come back when M goes off): show them greyed
    const bool master = proc.apvts.getRawParameterValue (Params::targetID (unit, 0))->load() > 0.5f;
    for (int t = 1; t < targets.size(); ++t) targets[t]->setAlpha (master ? 0.35f : 1.f);
}

void FxUnit::paintOverChildren (juce::Graphics&) {}

void FxUnit::resized()
{
    auto r = body().toNearestInt().reduced (14, 8);
    auto head = r.removeFromTop (22);
    seqBtn->setBounds (head.removeFromRight (42).reduced (1, 0));
    head.removeFromRight (2);
    outJack.setBounds (head.removeFromRight (20));
    head.removeFromRight (2);
    controls[0]->setBounds (head);
    r.removeFromTop (3);
    vis.setBounds (r.removeFromRight (juce::jmin (54, r.getWidth() / 4)).withTrimmedBottom (14));
    r.removeFromRight (4);
    // target row: M 1 2 3 4 (lit = this unit runs there)
    auto tgt = r.removeFromTop (16);
    const int tw = juce::jmin (30, tgt.getWidth() / Params::numFxTargets);
    for (auto* t : targets) t->setBounds (tgt.removeFromLeft (tw).reduced (1, 0));
    auto laneRow = r.removeFromBottom (11);
    lane->setBounds (laneRow);
    r.removeFromBottom (3);
    r.removeFromTop (2);
    const int w = r.getWidth() / juce::jmax (1, controls.size() - 1);
    for (int i = 1; i < controls.size(); ++i) controls[i]->setBounds (r.removeFromLeft (w).reduced (1, 0));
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
            g.drawText (names[ln], juce::Rectangle<float> (r.getX(), y, (float) labelW - 4.f, lh), juce::Justification::centredRight);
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
        g.drawText (autoBrush ? juce::String ("AUTO") : "PAD " + juce::String (brush (0)), br, juce::Justification::centred);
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
                g.drawText (juce::String (v), cell, juce::Justification::centred);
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
                g.drawText (juce::String (v), cell, juce::Justification::centred);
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
    g.drawText ("BAR " + juce::String (first / perBar + 1) + (count > perBar ? "-" + juce::String ((first + count - 1) / perBar + 1) : juce::String())
                    + " / " + juce::String (nBars),
                juce::Rectangle<float> (238.f, getHeight() * 0.5f, 54.f, getHeight() * 0.5f), juce::Justification::centred);
    juce::ignoreUnused (lane);
}

void SeqStrip::mouseDown (const juce::MouseEvent& e)
{
    dragMode = 0;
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
    if (e.mods.isPopupMenu() || e.mods.isAltDown()) { setStep (st, 0); dragMode = 2; }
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
        g.drawText (Params::laneNames[ln], juce::Rectangle<float> (r.getX(), y, (float) labelW - 4.f, lh), juce::Justification::centredRight);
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
                         "How hard all three bands are squashed (threshold, ratio and makeup together)",
                         "Low band level (below the low crossover, 160 Hz)", "Mid band level", "High band level (above 3 kHz)",
                         "Soft clipper after the bands: drives into it for loudness and bite" };
    for (int i = 0; i < 6; ++i)
    {
        auto* pc = controls.add (new ParamControl (p, ids[i], lbl[i], ck::lime));
        addAndMakeVisible (pc);
        if (auto* b = pc->getButton()) b->setTooltip (tips[i]);
    }
}

void SquashUnit::resized()
{
    auto r = body().toNearestInt().reduced (14, 8);
    controls[0]->setBounds (r.removeFromTop (22));
    r.removeFromTop (4);
    r.removeFromBottom (14);   // gain-reduction meters
    const int w = r.getWidth() / 5;
    for (int i = 1; i < 6; ++i) controls[i]->setBounds (r.removeFromLeft (w).reduced (1, 0));
}

void SquashUnit::paintOverChildren (juce::Graphics& g)
{
    // gain reduction per band under its knob, glowing down from the top
    for (int k = 0; k < 3; ++k)
    {
        auto kb = controls[2 + k]->getBounds().toFloat();
        auto m = juce::Rectangle<float> (kb.getX() + 4.f, kb.getBottom() + 4.f, kb.getWidth() - 8.f, 6.f);
        g.setColour (ck::inkC); g.fillRect (m);
        const float gr = juce::jlimit (0.f, 1.f, proc.squash.uiGr[k].load() / 18.f);
        if (gr > 0.01f) ck::glowRect (g, m.withWidth (m.getWidth() * gr), k == 0 ? ck::orange : (k == 1 ? ck::lime : ck::cyan), 0.8f);
    }
    auto ab = controls[1]->getBounds().toFloat();
    g.setColour (ck::stencil);
    g.setFont (ck::mono (8.f));
    g.drawText ("GR", juce::Rectangle<float> (ab.getX(), ab.getBottom() + 2.f, ab.getWidth(), 10.f), juce::Justification::centred);
}

void TopPlate::paintOverChildren (juce::Graphics& g)
{
    // Manga title: inked, offset shadow, hologram fill
    const float x = 24.f, y = 46.f;
    juce::GlyphArrangement ga;
    ga.addLineOfText (bold (33.f), "MELTDECK!", x, y);
    juce::Path p;
    ga.createPath (p);
    p.applyTransform (juce::AffineTransform::shear (-0.18f, 0.f).translated (8.f, 0.f));
    g.setColour (ink);
    g.fillPath (p, juce::AffineTransform::translation (4.f, 4.f));
    g.strokePath (p, juce::PathStrokeType (6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    auto pb = p.getBounds();
    const float t = (float) skin.time;
    juce::ColourGradient gr (juce::Colours::white, pb.getX(), pb.getY(), juce::Colours::white, pb.getRight(), pb.getBottom(), false);
    gr.clearColours();
    for (int k = 0; k <= 6; ++k)
    {
        juce::Colour c = juce::Colours::white;
        if (skin.skin == cockpit)        c = k % 3 == 0 ? ck::cyan : (k % 3 == 1 ? ck::paper : ck::lime);
        else if (skin.skin == rainbro)   c = juce::Colour::fromHSV (std::fmod (k / 6.f + t * 0.15f + skin.holoX * 0.3f, 1.f), 0.85f, 1.f, 1.f);
        else if (skin.skin == sewerpunx) c = juce::Colour (0xff8cff2e).interpolatedWith (juce::Colour (0xffb08a3a), 0.5f + 0.5f * std::sin (k * 1.3f + t * 0.7f));
        else if (skin.skin == forest)  c = juce::Colour (0xffd8dccb).interpolatedWith (juce::Colour (0xff9fc46a), 0.5f + 0.5f * std::sin (k * 1.1f + t * 0.5f));
        else if (skin.skin == gonzo)   c = juce::Colours::white;
        else if (skin.shimmer())         c = juce::Colour::fromHSV (std::fmod (k / 6.f * 0.7f + t * 0.06f + skin.holoX * 0.3f, 1.f), 0.45f, 1.f, 1.f);
        gr.addColour (k / 6.0, c);
    }
    g.setGradientFill (gr);
    g.fillPath (p);

    // beat lights + tempo
    const double beat = proc.uiBeat.load();
    const int b = ((int) std::floor (beat) % 4 + 4) % 4;
    for (int i = 0; i < 4; ++i)
    {
        auto e = juce::Rectangle<float> (34.f + i * 18.f, 68.f, 12.f, 12.f);
        g.setColour (ink);
        g.fillEllipse (e.translated (1.5f, 1.5f));
        g.setColour (i == b ? (i == 0 ? rec : learn) : panel2);
        g.fillEllipse (e);
        g.setColour (ink);
        g.drawEllipse (e, 1.5f);
    }
    g.setColour (dim);
    g.setFont (bold (12.f));

    // "DON!" onomatopoeia when the sub hits
    if (skin.sfx > 0.02f && skin.tremor)
    {
        const float a = skin.sfx;
        juce::GlyphArrangement sfx;
        sfx.addLineOfText (bold (26.f), juce::String::fromUTF8 ("\xe3\x83\x89\xe3\x83\xb3!"), 0, 0);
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
    if (skin.skin == cockpit) { drawCockpitOverlay (g, all, skin); if (overlay) overlay (g); return; }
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

void Board::paint (juce::Graphics& g)
{
    if (skin.skin == cockpit) { drawCockpitBackground (g, getLocalBounds().toFloat(), skin); return; }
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

    addAndMakeVisible (board);
    board.setSize (designW, designH);
    board.addAndMakeVisible (topPlate);
    for (int i = 0; i < Params::numDecks; ++i)
    {
        board.addAndMakeVisible (strips.add (new DeckStrip (p, i, skin)));
        strips.getLast()->setLook (&skin.deck[i]);
        strips.getLast()->onSelect = [this, i] { setStackFocus (i, true); };
    }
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

    // pickwhip: deck OUT sockets route decks, FX sockets switch targets
    for (int i = 0; i < strips.size(); ++i)
    {
        strips[i]->outJack.onWire = [this, i] (juce::Point<int> sp, bool up) { wire (false, i, sp, up); };
        strips[i]->outJack.onClick = [this, i]
        { if (auto* prm = proc.apvts.getParameter (Params::d (i, "route"))) prm->setValueNotifyingHost (0.f); board.repaint(); };
    }
    for (int u = 0; u < fxUnits.size(); ++u)
        fxUnits[u]->outJack.onWire = [this, u] (juce::Point<int> sp, bool up) { wire (true, u, sp, up); };
    board.overlay = [this] (juce::Graphics& g) { drawCables (g); };

    topPlate.addAndMakeVisible (masterDrag);
    masterDrag.setTooltip ("Drag the master from the last TAKE into your DAW (record a TAKE first; armed decks come as their own files)");
    masterDrag.ready = [this] { return proc.lastTakeFile (0).existsAsFile(); };
    masterDrag.makeFile = [this] { return proc.lastTakeFile (0); };

    auto top = [&] (const char* id, const char* label, juce::Colour c)
    { topPlate.addAndMakeVisible (topControls.add (new ParamControl (p, id, label, c))); };
    top ("hostSync", "Host Tempo", learn); top ("mgain", "Volume", learn);
    top ("recTarget", "Rec To", rec); top ("recSource", "Rec Source", rec); top ("recQuant", "Bar Sync", rec); top ("recFormat", "Format", rec);
    top ("rec", "REC", rec); top ("inMon", "In Monitor", rec);
    top ("fxSeqRate", "FX Step", fxCol);
    top ("keysLeft", "Keys L", deckCol[0]); top ("keysRight", "Keys R", deckCol[1]);
    top ("take", "TAKE", rec); top ("takeMaster", "Mix", rec);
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
    folderBtn.onClick = [this] { showFilesMenu(); };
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
    for (auto* b : std::initializer_list<juce::Component*> { &learnBtn, &clearMapBtn, &virtBtn, &setupBtn, &folderBtn, &tremorBtn, &magnetBtn, &masterScope, &masterBpm, &inMeter })
        topPlate.addAndMakeVisible (b);

    status.setFont (bold (11.f));
    status.setColour (juce::Label::textColourId, dim);
    recStatus.setFont (bold (12.f));
    recStatus.setColour (juce::Label::textColourId, rec);
    board.addAndMakeVisible (status);
    topPlate.addAndMakeVisible (recStatus);
    topPlate.setLook (&skin.top);

    layoutBoard();
    // every parameter control, with the plate it sits on, for the activity tracker
    {
        std::function<void (juce::Component&, Plate*)> collect = [&] (juce::Component& c, Plate* plate)
        {
            if (auto* p = dynamic_cast<Plate*> (&c)) plate = p;
            if (auto* pc = dynamic_cast<ParamControl*> (&c); pc != nullptr && pc->param != nullptr)
                watched.push_back ({ pc, plate, pc->param->getValue() });
            for (auto* ch : c.getChildren()) collect (*ch, plate);
        };
        collect (board, nullptr);
    }
    applySkin();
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
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void MeltdeckEditor::paint (juce::Graphics& g) { g.fillAll (ink); }

void MeltdeckEditor::resized() { applyBoardTransform(); }

void MeltdeckEditor::applyBoardTransform()
{
    const float s = juce::jmin (getWidth() / (float) designW, getHeight() / (float) designH);
    const float ox = (getWidth() - designW * s) * 0.5f, oy = (getHeight() - designH * s) * 0.5f;
    board.setTransform (juce::AffineTransform::rotation (shakeRot, designW * 0.5f, designH * 0.5f)
                            .scaled (s)
                            .translated (ox + shakeOffset.x * s, oy + shakeOffset.y * s));
}

void MeltdeckEditor::layoutBoard()
{
    auto r = juce::Rectangle<int> (0, 0, designW, designH).reduced (10);
    status.setBounds (r.removeFromBottom (16).reduced (10, 0));
    r.removeFromBottom (4);

    // ---- top plate ----
    topPlate.setBounds (r.removeFromTop (100));
    auto t = topPlate.body().toNearestInt().reduced (14, 7);
    masterBpm.setBounds (t.getX() + 222, t.getY() + 2, 92, t.getHeight() - 4);
    t.removeFromLeft (322); // title + master BPM
    auto rowA = t.removeFromTop (44);
    t.removeFromTop (2);
    auto rowB = t;
    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w, bool toggle = false)
    {
        auto cell = row.removeFromLeft (w).reduced (3, 0);
        c.setBounds (toggle ? cell.withSizeKeepingCentre (cell.getWidth(), 26) : cell);
    };
    place (rowA, *topControls[0], 100, true);   // host tempo
    place (rowA, *topControls[1], 58);          // volume
    rowA.removeFromLeft (8);
    place (rowA, learnBtn, 104, true);
    place (rowA, clearMapBtn, 92, true);
    place (rowA, virtBtn, 108, true);
    place (rowA, setupBtn, 92, true);
    place (rowA, folderBtn, 64, true);
    place (rowA, magnetBtn, 84, true);
    place (rowA, tremorBtn, 80, true);
    rowA.removeFromLeft (8);
    place (rowA, *topControls[11], 64, true);   // TAKE
    place (rowA, *topControls[12], 50, true);   // Mix in takes
    place (rowA, takeStatus, 170);
    rowA.removeFromLeft (4);
    masterDrag.setBounds (rowA.removeFromLeft (84).withSizeKeepingCentre (84, 26));

    place (rowB, *topControls[2], 80);          // rec to
    place (rowB, *topControls[3], 140);         // rec source
    place (rowB, *topControls[4], 84, true);    // bar sync
    place (rowB, *topControls[5], 110);         // format
    place (rowB, *topControls[6], 64, true);    // REC
    place (rowB, *topControls[7], 56);          // in monitor
    place (rowB, inMeter, 140);
    place (rowB, recStatus, 140);
    place (rowB, *topControls[8], 70);          // FX lane step
    place (rowB, keysBtn, 58, true);
    place (rowB, *topControls[9], 66);          // keys left deck
    place (rowB, *topControls[10], 66);         // keys right deck
    masterScope.setBounds (rowB.reduced (4, 2));

    r.removeFromTop (6);
    // ---- fx row ----
    auto fxArea = r.removeFromBottom (132);
    squashUnit->setBounds (fxArea.removeFromRight (236));
    const int fw = fxArea.getWidth() / fxUnits.size();
    for (auto* u : fxUnits) u->setBounds (fxArea.removeFromLeft (fw));
    r.removeFromBottom (4);

    deckArea = r;
    setStackFocus (stackFocus, false);
}

// The deck stack: the open deck gets the room, the others sit above / below it as slim cards, in deck order
void MeltdeckEditor::setStackFocus (int d, bool animate)
{
    stackFocus = juce::jlimit (0, (int) strips.size() - 1, d);
    proc.apvts.state.setProperty ("stackFocus", stackFocus, nullptr);
    const int cardH = 76, gap = 6;
    const int openH = deckArea.getHeight() - (strips.size() - 1) * (cardH + gap);
    auto r = deckArea;
    for (int i = 0; i < strips.size(); ++i)
    {
        auto* st = strips[i];
        const bool open = i == stackFocus;
        auto b = r.removeFromTop (open ? openH : cardH);
        r.removeFromTop (gap);
        if (st->isCollapsed() == open) st->setCollapsed (! open);
        if (animate) juce::Desktop::getInstance().getAnimator().animateComponent (st, b, 1.f, 170, false, 0.4, 0.0);
        else st->setBounds (b);
    }
}

// A cable being dragged out of a socket: drop it on a deck (anywhere on its plate) or on the top bar (master)
void MeltdeckEditor::wire (bool fromFx, int index, juce::Point<int> screenPos, bool released)
{
    const auto p = board.getLocalPoint (nullptr, screenPos).toFloat();
    if (! released)
    {
        wireLive = true; wireFx = fromFx; wireSrc = index; wireEnd = p;
        board.repaint();
        return;
    }
    wireLive = false;
    int dest = -1;
    for (int i = 0; i < strips.size(); ++i) if (strips[i]->getBounds().toFloat().contains (p)) dest = i;
    const bool master = topPlate.getBounds().toFloat().contains (p) || (! fromFx && dest == index);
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
    board.repaint();
}

void MeltdeckEditor::drawCables (juce::Graphics& g)
{
    auto socket = [this] (ui::RouteJack& j) { return board.getLocalPoint (&j, j.socketCentre()); };
    auto cable = [&g] (juce::Point<float> a, juce::Point<float> b, juce::Colour c, bool live)
    {
        // hangs out to the right of the sockets, like a patch cable
        const float reach = juce::jlimit (40.f, 160.f, std::abs (b.y - a.y) * 0.45f + 30.f);
        juce::Path p;
        p.startNewSubPath (a);
        p.cubicTo (a.x + reach, a.y + 18.f, b.x + reach, b.y - 18.f, b.x, b.y);
        g.setColour (ui::ck::inkC.withAlpha (0.85f));
        g.strokePath (p, juce::PathStrokeType (live ? 5.f : 6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        ui::ck::glowStroke (g, p, c, live ? 1.8f : 2.4f, live ? 0.7f : 1.f);
        ui::ck::glowDot (g, a, 3.5f, c);
        ui::ck::glowDot (g, b, live ? 3.f : 4.5f, c);
    };
    for (int i = 0; i < strips.size(); ++i)
        if (const int d = proc.routeOf (i); d >= 0)
            cable (socket (strips[i]->outJack), socket (strips[d]->outJack), ui::deckCol[i], false);
    if (wireLive && wireSrc >= 0)
    {
        auto& j = wireFx ? fxUnits[wireSrc]->outJack : strips[wireSrc]->outJack;
        cable (socket (j), wireEnd, j.col, true);
    }
}

void MeltdeckEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto pos = e.getEventRelativeTo (this).position;
    skin.holoX = juce::jlimit (0.f, 1.f, pos.x / (float) juce::jmax (1, getWidth()));
}

void MeltdeckEditor::mouseDown (const juce::MouseEvent& e)
{
    if (! proc.learnMode.load()) return;
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
    {
        if (c->getProperties().contains ("lt"))
        {
            const int t = (int) c->getProperties()["lt"];
            if (t >= 0) { proc.setLearnTarget (t); board.repaint(); }
            return;
        }
    }
}

// Writes the manual that's built into the app/plugin next to the recordings and opens it in the browser
static void openManual()
{
    auto f = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Meltdeck/Meltdeck Manual.html");
    f.getParentDirectory().createDirectory();
    f.replaceWithData (BinaryData::Manual_html, (size_t) BinaryData::Manual_htmlSize);
    f.startAsProcess();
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
            "Deletes every separated stem folder in ~/Music/Meltdeck/Stems. Decks keep the stems they have loaded until you load a new track.",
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
        if (bt != lastUnitBeat[u] && impact[u] > 0.2f)
        {
            Ping p; p.pos = board.getLocalPoint (fxUnits[u], fxUnits[u]->getLocalBounds().getCentre().toFloat());
            p.amt = juce::jmin (1.2f, impact[u]); p.radius = 36.f; p.seed = 9200 + u;
            if (skin.pings.size() < 48) skin.pings.push_back (p);
        }
        lastUnitBeat[u] = bt;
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

        // FX units on this deck: routed to it as inserts, or master FX when the deck feeds the FX bus
        for (int u = 0; u < Params::numFx; ++u)
        {
            const bool insert = proc.apvts.getRawParameterValue (Params::targetID (u, d + 1))->load() > 0.5f;
            const bool master = proc.apvts.getRawParameterValue (Params::targetID (u, 0))->load() > 0.5f;
            if (insert || (master && playing))
                target[unitVis[u]] = juce::jmax (target[unitVis[u]], impact[u]);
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
                const auto wb = strips[d]->getWaveBoundsInParent().toFloat();
                const auto pos = board.getLocalPoint (strips[d], juce::Point<float> (wb.getX() + L.eventPos * wb.getWidth(), wb.getCentreY()));
                Ping p; p.pos = pos; p.amt = 0.5f + 0.5f * juce::jmin (1.f, L.drive); p.radius = 26.f; p.seed = 9000 + d;
                if (skin.pings.size() < 48) skin.pings.push_back (p);
            }
            // on each beat, a busy deck pulses from its effect page
            const long long bt = (long long) std::floor (beat);
            if (bt != lastPulseBeat[d] && L.drive > 0.25f && playing)
            {
                const auto pb = strips[d]->getPageBoundsInParent().toFloat();
                Ping p; p.pos = board.getLocalPoint (strips[d], pb.getCentre()); p.amt = juce::jmin (1.2f, L.drive);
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
        auto* st = strips[d];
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
        else if (! st->getTransform().isIdentity())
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
        const float v = w.pc->param->getValue();
        const float d = std::abs (v - w.last);
        if (d < 0.0015f) continue;
        w.last = v;
        const float amt = juce::jmin (1.f, 0.15f + d * 6.f);
        if (auto* L = const_cast<FxLook*> (w.plate != nullptr ? w.plate->getLook() : nullptr)) L->activity = juce::jmin (1.5f, L->activity + amt * 0.5f);
        skin.activity = juce::jmin (1.5f, skin.activity + amt * 0.25f);
        if (! w.pc->isShowing()) continue;
        const auto b = w.pc->getLocalBounds().toFloat();
        const auto pos = board.getLocalPoint (w.pc, b.getCentre().translated (0.f, -4.f));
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
    walk (board);
    for (auto* st : strips) st->setTransform ({});
    sendLookAndFeelChange();
    board.repaint();
}

void MeltdeckEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = lastTime > 0 ? (float) juce::jlimit (0.0, 0.1, now - lastTime) : 0.033f;
    lastTime = now;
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

    for (auto* s : strips) s->refresh();
    for (auto* u : fxUnits) u->refresh();
    squashUnit->repaint();
    {
        // cables: repaint the board when a route or a socket moves
        juce::String key;
        for (int i = 0; i < strips.size(); ++i)
            key << proc.routeOf (i) << ":" << board.getLocalPoint (&strips[i]->outJack, strips[i]->outJack.socketCentre()).toString() << ";";
        if (key != cableKey) { cableKey = key; board.repaint(); }
    }
    masterScope.repaint();
    if (skin.shimmer() || skin.shake > 0.f || skin.sfx > 0.f) board.repaint();
    else topPlate.repaint (0, 0, 330, 100);
    masterBpm.repaint();
    inMeter.repaint();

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
        takeStatus.setText (tt, juce::dontSendNotification);
        takeStatus.setTooltip (proc.lastTakeFolder != juce::File() ? proc.lastTakeFolder.getFullPathName() + "\n" + proc.lastTakeFiles.joinIntoString (", ") : juce::String());
    }

    juce::String st;
    if (proc.learnMode.load())
    {
        const int t = proc.getLearnTarget();
        st = t < 0 ? "MIDI LEARN: click a control, then move a knob / hit a pad on your controller."
                   : "MIDI LEARN: waiting for MIDI for  " + proc.describeTarget (t)
                         + (proc.describeMappingFor (t).isNotEmpty() ? "   (now: " + proc.describeMappingFor (t) + ")" : "");
        const int ll = proc.lastLearnedTarget.load();
        if (ll != lastLearned) { lastLearned = ll; board.repaint(); }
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
    if (! proc.getExternalIO().isEnabled()) { proc.setExternalIOEnabled (true); virtBtn.setToggleState (true, juce::dontSendNotification); }
    auto* sel = new juce::AudioDeviceSelectorComponent (proc.getExternalIO().getDeviceManager(), 0, 2, 0, 2, false, false, true, false);
    sel->setSize (520, 420);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (sel);
    o.dialogTitle = "Meltdeck Virtual Out / External In";
    o.dialogBackgroundColour = plate2;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

//==============================================================================
// Laptop keyboard pads
bool MeltdeckEditor::keyPressed (const juce::KeyPress& key)
{
    if (! keysOn()) return false;
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;   // leave shortcuts alone
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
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
}
