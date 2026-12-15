#include <set>
// Headless test: load a track, separate stems, play through the engine, check stem muting, snapshot the UI.
#include "../Source/StemSeparator.h"
#include "../Source/AudioPanel.h"
#include "../Source/Interp.h"
#include <typeinfo>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Updater.h"
#include "../Source/RightClick.h"

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }


// A RIGHT-CLICK IS NOT A CLICK, with real mouse events (NSEvents through the app's queue, as a mouse or trackpad makes them):
// over the whole window JUCE must see no press, drag or release at all, nothing may change, and the menus must still open
static juce::String rightClickReal (MeltdeckProcessor& proc, juce::AudioProcessorEditor& ed, int step, juce::String& info)
{
    using rightclick::Phase;
    struct Spy : juce::MouseListener
    {
        int downs = 0, drags = 0, ups = 0;
        void mouseDown (const juce::MouseEvent&) override { ++downs; }
        void mouseDrag (const juce::MouseEvent&) override { ++drags; }
        void mouseUp (const juce::MouseEvent&) override { ++ups; }
        int all() const { return downs + drags + ups; }
    } spy;
    auto menuWin = [] { for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i) if (auto* c = juce::Desktop::getInstance().getComponent (i); c->getName() == "menu" && c->isVisible()) return c; return (juce::Component*) nullptr; };
    auto closeAll = [&] { juce::PopupMenu::dismissAllActiveMenus(); juce::ModalComponentManager::getInstance()->cancelAllModalComponents(); pump (8); };
    auto click = [&] (juce::Component& c, juce::Point<int> p, bool ctrl)
    {
        rightclick::post (c, p, Phase::down, ctrl); rightclick::post (c, p.translated (6, 4), Phase::drag, ctrl);
        rightclick::post (c, p.translated (6, 4), Phase::up, ctrl);
        pump (12);
    };
    juce::StringArray bad;
    closeAll();
    // 1: a plain button in a window that has no guard: left = 1 click (so the events do arrive), right and Ctrl = none
    {
        struct Box : juce::Component { juce::TextButton b { "x" }; } box;
        int clicks = 0;
        box.b.onClick = [&] { ++clicks; };
        box.addAndMakeVisible (box.b); box.setBounds (200, 200, 100, 60); box.setAlwaysOnTop (true); box.b.setBounds (0, 0, 100, 60);
        box.addToDesktop (0); box.setVisible (true); pump (60);
        juce::Desktop::getInstance().addGlobalMouseListener (&spy);
        click (box, { 50, 30 }, false); pump (40);
        click (box, { 50, 30 }, true); pump (40);
        if (clicks != 0 || spy.all() != 0) bad.add ("button got " + juce::String (clicks) + " clicks, " + juce::String (spy.all()) + " events");
        // the control: the same events with the layer off do reach JUCE (and click the button)
        rightclick::testOff = true;
        click (box, { 50, 30 }, false);
        for (int i = 0; i < 200 && spy.ups == 0; ++i) pump (5);
        rightclick::testOff = false;
        info << "control without the fix: " << spy.all() << " events, " << clicks << " click(s); ";
        if (spy.downs == 0 || spy.ups == 0) bad.add ("control: the events never reach JUCE, so the test proves nothing");
        closeAll();
        // 2: a menu: opens on release only; a right-click on an item picks nothing and closes it
        int picked = -1, opens = 0;
        ui::rclick::setMenu (box.b, [&] { ++opens; juce::PopupMenu m; m.addItem (1, "ITEM ONE"); m.addItem (2, "ITEM TWO"); m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&box), [&] (int r) { picked = r; }); });
        spy = Spy();
        rightclick::post (box, { 50, 30 }, Phase::down); pump (400);
        if (opens != 0) bad.add ("menu opened while the button was held");
        rightclick::post (box, { 50, 30 }, Phase::up);
        for (int i = 0; i < 20 && menuWin() == nullptr; ++i) pump (3);
        if (opens != 1) bad.add ("menu did not open on release (" + juce::String (opens) + ")");
        if (auto* mw = menuWin())
        {
            info << "menu item right-clicked; "; click (*mw, { mw->getWidth() / 2, 14 }, false); pump (300);
            if (picked > 0) bad.add ("right-click picked menu item " + juce::String (picked));
            if (menuWin() != nullptr) bad.add ("menu still open");
        }
        else bad.add ("no menu window to right-click");
        if (spy.all() != 0) bad.add ("menu test: " + juce::String (spy.all()) + " events got through");
        closeAll();
    }
    // 3: the whole main window
    spy = Spy();
    ed.setTopLeftPosition (-6000, 100);
    ed.addToDesktop (0); ed.setVisible (true); pump (200);
    auto state = [&]
    {
        juce::String s;
        for (auto* p : proc.getParameters()) s << juce::String (p->getValue(), 4) << ",";
        for (int d = 0; d < Params::numDecks; ++d)
        {
            auto& k = proc.getKit (d);
            s << "|" << k.editPat.load() << "," << k.padBank.load() << "," << k.padLearn.load() << "," << (int) proc.getDeck (d).uiPlaying.load() << ":";
            for (int r = 0; r < bd::numRows; ++r) { s << k.rs[r].sel.load() << "," << (int) k.rs[r].mute.load() << "," << k.rs[r].duckSrc.load() << ","; for (int st = 0; st < 32; ++st) s << (int) k.pat[k.editPat.load()][r][st].load(); }
        }
        return s;
    };
    for (int i = 0; i < 100; ++i)   // wait until the new window takes events
    {
        const int t0 = rightclick::taken;
        click (ed, { 400, 300 }, false); pump (30); closeAll();
        if (rightclick::taken - t0 == 3) { info << "window ready after " << i + 1 << "; "; break; }
    }
    int tried = 0, opened = 0, changed = 0, missed = 0;
    const int passed0 = rightclick::passed;
    auto before = state();
    for (int y = 14; y < ed.getHeight() - 14; y += step)
        for (int x = 14; x < ed.getWidth() - 14; x += step)
        {
            const int t0 = rightclick::taken;
            click (ed, { x, y }, (tried & 3) == 3);   // every 4th one is a Ctrl-click
            for (int i = 0; i < 200 && rightclick::taken - t0 < 3; ++i) pump (5);   // (a busy moment: the queue comes later)
            if (rightclick::taken - t0 < 3) ++missed;   // never sent on at all (a window was still closing): no control got it either
            ++tried;
            if (menuWin() != nullptr || juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0) ++opened;
            closeAll();
            if (const auto now = state(); now != before) { if (changed++ < 8) bad.add ("changed at " + juce::String (x) + "," + juce::String (y)); before = now; }
        }
    if (spy.all() != 0) bad.add (juce::String (spy.downs) + " presses, " + juce::String (spy.drags) + " drags, " + juce::String (spy.ups) + " releases got through");
    // the corners once more, by themselves
    for (auto c : { juce::Point<int> (3, 3), juce::Point<int> (ed.getWidth() - 12, 3), juce::Point<int> (3, ed.getHeight() - 9), juce::Point<int> (3, 3), juce::Point<int> (12, 3) })
    {
        const int t0 = rightclick::taken;
        click (ed, c, false); pump (60); closeAll();
        if (rightclick::taken - t0 < 3) bad.add ("corner " + c.toString() + " taken " + juce::String (rightclick::taken - t0));
    }
    if (rightclick::passed != passed0) bad.add (juce::String (rightclick::passed - passed0) + " events were let through");
    if (missed > 3) bad.add (juce::String (missed) + " right-clicks never arrived");
    if (opened < tried / 10) bad.add ("only " + juce::String (opened) + " menus opened");
    juce::Desktop::getInstance().removeGlobalMouseListener (&spy);
    ed.removeFromDesktop();
    info << tried << " right-clicks, " << opened << " menus, " << (rightclick::passed - passed0) << " let through, " << missed << " never arrived, " << spy.all() << " events got through, " << changed << " changes";
    return bad.joinIntoString ("; ");
}

static double sinePhase = 0.0;
static bool feedSine = false;

static float lastPeak = 0.f;
static float lastBlockPeak (MeltdeckProcessor&) { return lastPeak; }
static double rms (MeltdeckProcessor& p, int blocks)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    double sum = 0; long n = 0; bool bad = false;
    for (int b = 0; b < blocks; ++b)
    {
        buf.clear();
        if (feedSine)   // simulate a mic / audio-interface input
            for (int i = 0; i < 512; ++i)
            {
                const float v = 0.3f * (float) std::sin (sinePhase);
                sinePhase += juce::MathConstants<double>::twoPi * 440.0 / 44100.0;
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
        p.processBlock (buf, midi);
        lastPeak = juce::jmax (buf.getMagnitude (0, 0, 512), buf.getMagnitude (1, 0, 512));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i) { const float v = buf.getSample (c, i); if (! std::isfinite (v)) bad = true; sum += v * v; ++n; }
    }
    if (bad) std::cout << "  !! NaN/Inf in output\n";
    return std::sqrt (sum / (double) juce::jmax (1L, n));
}

// Fraction of output samples that are (near) silent: the gate's off-steps show up here
static double silentFraction (MeltdeckProcessor& p, int blocks)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    long quiet = 0, n = 0;
    for (int b = 0; b < blocks; ++b)
    {
        buf.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < 512; ++i, ++n)
            if (std::abs (buf.getSample (0, i)) < 1.0e-4f && std::abs (buf.getSample (1, i)) < 1.0e-4f) ++quiet;
    }
    return (double) quiet / (double) juce::jmax (1L, n);
}

static void setParam (MeltdeckProcessor& p, const juce::String& id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

// SLICE QUANTIZE (edges on the track's beat grid) and TAKE LANES on the deck's LOOP. bad = what is wrong
static juce::String quantTakesCheck (MeltdeckProcessor& proc, juce::String& info, const juce::File& png)
{
    juce::StringArray bad;
    auto must = [&] (bool ok, const juce::String& what) { info << "\n      " << (ok ? "ok   " : "BAD  ") << what; if (! ok) bad.add (what); };
    auto snap = [&] (juce::Component& c, const char* n) { auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 2.f); auto f = png.getSiblingFile (n); f.deleteFile(); if (auto os = f.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img, *os); } };
    const double sr = 44100.0, spb = sr * 0.5, anchor = 1234.0;   // 120 BPM, beat 1 at 1234
    auto q = std::make_shared<SampleData>();
    q->sampleRate = sr; q->name = "takes"; q->file = juce::File ("/tmp/siiq_takes_test.wav");
    const int n = (int) (sr * 16);
    q->buffer.setSize (2, n); q->buffer.clear();
    for (int k = 0; k < Params::numStems; ++k)
    {
        auto& st = q->stems[(size_t) k];
        st.setSize (2, n); st.clear();
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < n; ++i)
            {
                const bool bar1 = i < (int) (anchor + 4 * spb);
                const float a = k == 1 ? (bar1 ? 0.05f : 0.4f) : k == 2 ? (bar1 ? 0.1f : 0.f) : 0.f;   // drums: quiet, then loud. bass: only in bar 1
                st.setSample (c, i, a * (float) std::sin (juce::MathConstants<double>::twoPi * (k == 1 ? 1000.0 : 200.0) * i / sr));
            }
            q->buffer.addFrom (c, 0, st, c, 0, n);
        }
    }
    q->hasStems = true;
    auto& d = proc.getDeck (0);
    auto set = [&] (const char* id, float v) { setParam (proc, Params::d (0, id), v); };
    d.setSample (q);
    set ("sbpm", 120.f); set ("keylock", 0.f); set ("sync", 0.f); set ("gain", 1.f); set ("kit", 0.f);
    d.gridAnchor.store (anchor);
    setParam (proc, "hostSync", 0.f); setParam (proc, "launchQ", 0.f); setParam (proc, "pauseToStart", 1.f); setParam (proc, "bpm", 120.f);
    rms (proc, 4);

    // ---- slice quantize
    auto kd = std::make_shared<bd::KitData>(); kd->src = q; kd->fromStems = true;
    for (int r : { (int) bd::vox, (int) bd::brk })
        for (int i = 0; i < 3; ++i) { bd::Hit h; h.start = anchor + spb * (1 + i) + 700.0; h.len = spb * 1.07; h.name = "s" + juce::String (i + 1); kd->rows[r].push_back (h); }
    auto& kit = proc.getKit (0);
    kit.setKit (kd, true);
    kit.analysedFrom = q;
    auto offGrid = [&] (double pos, int per) { const double b = d.gridBeatAt (pos) * per; return std::abs (b - std::round (b)) * spb / per; };   // samples from the nearest line
    auto hit = [&] (int r, int i) { return kit.getKitForGui()->rows[r][(size_t) i]; };
    {
        ui::SliceStartPanel se (proc, 0, bd::vox, 0, juce::Colours::orange, nullptr);
        se.resized();
        must (proc.sliceQuant() == 4 && se.quantButton().getToggleState(), "QUANTIZE is on from the start, 1/16");
        must (! se.takesShown(), "no TAKE LANES key on a one-shot slice (VOX)");
        must (hit (bd::vox, 0).start == kd->rows[bd::vox][0].start, "opening SLICE EDIT moves nothing");
        auto v = se.viewArea();
        auto drag = [&] (double from, double to, bool alt)
        {
            const juce::Point<float> a (se.xOf (from), v.getCentreY()), b (se.xOf (to), v.getCentreY());
            const juce::ModifierKeys m (juce::ModifierKeys::leftButtonModifier | (alt ? juce::ModifierKeys::altModifier : 0));
            auto src = juce::Desktop::getInstance().getMainMouseSource(); const auto now = juce::Time::getCurrentTime();
            se.mouseDown ({ src, a, m, 0.f, 0.f, 0.f, 0.f, 0.f, &se, &se, now, a, now, 1, false });
            se.mouseDrag ({ src, b, m, 0.f, 0.f, 0.f, 0.f, 0.f, &se, &se, now, a, now, 1, true });
            se.mouseUp ({ src, b, m, 0.f, 0.f, 0.f, 0.f, 0.f, &se, &se, now, a, now, 1, true });
        };
        auto h = hit (bd::vox, 0);
        drag (h.start, h.start + spb * 0.31, false);
        h = hit (bd::vox, 0);
        must (offGrid (h.start, 4) < 1.0, "drag START: it lands on a 1/16 line (" + juce::String (offGrid (h.start, 4), 2) + " samples off)");
        drag (h.start + h.len, h.start + h.len + spb * 0.3, false);
        h = hit (bd::vox, 0);
        must (offGrid (h.start + h.len, 4) < 1.0, "drag END: on a 1/16 line");
        const double s0 = h.start;
        se.nudgeRight().onClick();
        h = hit (bd::vox, 0);
        must (std::abs (h.start - s0 - spb / 4) < 1.5, "the outer nudge moves one grid step");
        se.lengthKnob().setValue (333.0, juce::sendNotificationSync);
        h = hit (bd::vox, 0);
        must (offGrid (h.start + h.len, 4) < 1.0 && h.len > 64.0, "LENGTH: the end lands on the grid (" + juce::String (h.len / sr * 1000.0, 1) + " ms)");
        drag (h.start, h.start + spb * 0.11, true);
        h = hit (bd::vox, 0);
        must (offGrid (h.start, 4) > 100.0, "Alt-drag is free");
        snap (se, "slice_quant.png");
        se.toGridButton().onClick();
        h = hit (bd::vox, 0);
        must (offGrid (h.start, 4) < 1.0 && offGrid (h.start + h.len, 4) < 1.0, "PUT ON GRID: both edges on the grid");
        se.quantButton().setToggleState (false, juce::dontSendNotification); se.quantButton().onClick();
        drag (h.start, h.start + spb * 0.11, false);
        must (proc.sliceQuant() == 0 && offGrid (hit (bd::vox, 0).start, 4) > 100.0, "QUANTIZE off: free, as before");
        se.quantButton().setToggleState (true, juce::dontSendNotification); se.quantButton().onClick();
        must (hit (bd::vox, 1).start == kd->rows[bd::vox][1].start && hit (bd::brk, 0).start == kd->rows[bd::brk][0].start, "the other slices did not move");
        se.goTo (bd::brk, 0);
        must (se.takesShown(), "a BREAK slice has the TAKE LANES key");
        snap (se, "slice_quant_break.png");
    }

    // ---- take lanes on the LOOP
    set ("loopLen", 4.f); d.startPoint.store (anchor); set ("loop", 0.f);
    proc.sendCommand (MeltdeckProcessor::CmdType::Stop, 0); rms (proc, 4);
    {
        ui::TakeLanesPanel off (proc, 0, -1, 0, juce::Colours::orange);
        must (! off.addTakeAt (-1.0), "LOOP off: the window only asks for LOOP ON");
    }
    set ("loop", 1.f); rms (proc, 4);
    proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
    rms (proc, 8);
    auto level = [&] (double hz)   // the 1 kHz (drums) or 200 Hz (bass) part over one loop
    {
        std::vector<float> x; juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
        for (int i = 0; i < 172; ++i) { b.clear(); proc.processBlock (b, m); x.insert (x.end(), b.getReadPointer (0), b.getReadPointer (0) + 512); }
        double sum = 0; int c = 0;
        for (size_t a = 0; a + 2205 <= x.size(); a += 2205, ++c) { double re = 0, im = 0; for (int i = 0; i < 2205; ++i) { const double ph = juce::MathConstants<double>::twoPi * hz * i / sr; re += x[a + (size_t) i] * std::cos (ph); im += x[a + (size_t) i] * std::sin (ph); } sum += 2.0 * std::sqrt (re * re + im * im) / 2205.0; }
        return sum / juce::jmax (1, c);
    };
    const double dr0 = level (1000.0), ba0 = level (200.0);
    {
        ui::TakeLanesPanel tl (proc, 0, -1, 0, juce::Colours::orange);
        must (tl.addTakeAt (anchor + 4 * spb), "LOOP on: a take from bar 2 is added");
        tl.setCells (4);
        for (int c = 0; c < 4; ++c) tl.pick (1, 1, c, false, false);   // DRUMS from bar 2, the rest stays
        rms (proc, 8);
        snap (tl, "loop_takes.png");
        const double dr1 = level (1000.0), ba1 = level (200.0);
        must (std::abs (dr1 / dr0 - 8.0) < 0.6 && std::abs (ba1 / ba0 - 1.0) < 0.06, "the loop plays bar 2's drums under bar 1's bass (drums x" + juce::String (dr1 / dr0, 2) + " want 8, bass x" + juce::String (ba1 / ba0, 2) + " want 1)");
    }
    {
        // DRAG LOOP prints the takes of the loop that runs
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 1, (anchor + spb) / (double) n); rms (proc, 4);
        set ("loop", 0.f); rms (proc, 4); proc.sendCommand (MeltdeckProcessor::CmdType::Stop, 0); rms (proc, 4); set ("loop", 1.f); rms (proc, 4);
        double rmsOut = -1.0;
        for (const auto& f : proc.exportLoop (0, 1, 0))
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (f)));
            if (rd != nullptr) { juce::AudioBuffer<float> b (2, (int) rd->lengthInSamples); rd->read (&b, 0, b.getNumSamples(), 0, true, true); rmsOut = b.getRMSLevel (0, 0, b.getNumSamples()); rd.reset(); }
        }
        const double want = std::sqrt (0.4 * 0.4 * 0.5 + 0.1 * 0.1 * 0.5);
        must (std::abs (rmsOut / want - 1.0) < 0.08, "DRAG LOOP prints the takes (rms " + juce::String (rmsOut, 3) + ", want " + juce::String (want, 3) + ")");
    }
    // the session keeps it: forget everything but the saved text, as a reload does
    const auto text = proc.apvts.state.getProperty ("loopTakes0").toString();
    d.setSample (q); d.gridAnchor.store (anchor); d.startPoint.store (anchor);
    proc.loopTakesFor[0].reset();
    proc.syncLoopTakes (0);
    proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0); rms (proc, 12);
    const double dr2 = level (1000.0);
    must (text.isNotEmpty() && std::abs (dr2 / dr0 - 8.0) < 0.6, "the session keeps the loop's takes (drums x" + juce::String (dr2 / dr0, 2) + ")");
    set ("loopLen", 2.f); rms (proc, 8);
    const double dr3 = level (1000.0);
    must (std::abs (dr3 / dr0 - 1.0) < 0.1, "another loop length: the track as it is (drums x" + juce::String (dr3 / dr0, 2) + ")");
    set ("loopLen", 4.f); rms (proc, 8);
    must (proc.setLoopTakes (0, d.uiLoopStart.load(), d.uiLoopLen.load(), nullptr), "TAKES OFF");
    rms (proc, 8);
    const double dr4 = level (1000.0);
    must (std::abs (dr4 / dr0 - 1.0) < 0.1 && proc.apvts.state.getProperty ("loopTakes0").toString().isEmpty(), "TAKES OFF: the loop is the track again");
    return bad.joinIntoString ("; ");
}

// PLAY starts at START, exactly: what you hear (a 440 tone before START must not sound; the 60 ms 2640 marker right at START
// must sound whole) and what you see (the playhead is never drawn before START, also while the deck waits or is stopped)
static juce::String startCheck (MeltdeckProcessor& proc, juce::String& info)
{
    const int D = 1;
    const double bpm = 100.0, spb = 44100.0 * 60.0 / bpm, start = spb * 4.0;
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siiq_start.wav");
    {
        juce::AudioBuffer<float> b (2, 44100 * 12);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double hz = i < (int) start ? 440.0 : i < (int) start + 2646 ? 2640.0 : 1320.0;
            const float v = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / 44100.0);
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 44100.0, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    if (! proc.loadFile (D, f)) return "no load";
    auto& d = proc.getDeck (D);
    auto set = [&] (const char* id, float v) { setParam (proc, Params::d (D, id), v); };
    for (int i = 0; i < Params::numDecks; ++i) if (proc.getDeck (i).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, i);
    for (auto id : { "kit", "loop", "repeat", "chop", "glitch", "tdist", "stutter", "pitch" }) if (proc.apvts.getParameter (Params::d (D, id)) != nullptr) set (id, 0.f);
    set ("sbpm", (float) bpm); set ("gain", 1.f);
    setParam (proc, "hostSync", 0.f); setParam (proc, "bpm", (float) bpm); setParam (proc, "pauseToStart", 1.f);
    rms (proc, 30);
    d.gridAnchor.store (0.0); d.startPoint.store (start);
    auto energy = [] (const std::vector<float>& x, double hz)
    {
        double best = 0;   // the loudest 1024-sample window
        for (size_t a = 0; a + 1024 <= x.size(); a += 256)
        {
            double re = 0, im = 0;
            for (int i = 0; i < 1024; ++i) { const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / 1024.0), ph = juce::MathConstants<double>::twoPi * hz * i / 44100.0; re += x[a + (size_t) i] * w * std::cos (ph); im += x[a + (size_t) i] * w * std::sin (ph); }
            best = juce::jmax (best, std::sqrt (re * re + im * im));
        }
        return best;
    };
    juce::StringArray bad;
    for (int key = 0; key < 2; ++key)
        for (int sync = 0; sync < 2; ++sync)
            for (float q : { 0.f, 3.f })
            {
                setParam (proc, "launchQ", q); set ("keylock", (float) key); set ("sync", (float) sync);
                double early = 0, mark = 1.0e9, full = 0, seen = 0, stopped = 0;
                for (int k = 0; k < 14; ++k)
                {
                    rms (proc, 20 + 5 * k);   // a different moment of the beat every time
                    if (k > 0) stopped = juce::jmax (stopped, std::abs (d.uiPos.load() - start));
                    proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, D);
                    std::vector<float> x; juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
                    for (int b = 0; b < 130; ++b)
                    {
                        buf.clear(); proc.processBlock (buf, midi);
                        x.insert (x.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
                        seen = juce::jmax (seen, start - d.uiPos.load());
                    }
                    full = juce::jmax (full, energy (x, 1320.0));
                    early = juce::jmax (early, energy (x, 440.0));
                    mark = juce::jmin (mark, energy (x, 2640.0));
                    proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, D);
                    rms (proc, 4);
                }
                const juce::String name = juce::String (key ? "KEY " : "") + (sync ? "SYNC " : "") + (q > 0 ? "LAUNCH " : "") + ":";
                const juce::String r = name + " before START " + juce::String (100.0 * early / full, 1) + "%, first 60 ms " + juce::String (100.0 * mark / full, 0) + "%, line early by " + juce::String (seen / 44.1, 0) + " ms (stopped " + juce::String (stopped / 44.1, 0) + " ms)";
                info << "\n      " << r;
                if (early > 0.06 * full || mark < 0.6 * full || seen > 2.0 || stopped > 2.0) bad.add (r);
            }
    setParam (proc, "launchQ", 0.f); set ("keylock", 1.f); set ("sync", 1.f);
    f.deleteFile();
    return bad.joinIntoString ("; ");
}

// old-style 16-step lane pattern (bit n = step n) into the deck's sequencer
static void setMask (Deck& d, int lane, uint32_t mask)
{
    for (int st = 0; st < Params::maxSeqSteps; ++st) d.seqLit[lane][st].store (st < 16 ? (uint8_t) ((mask >> st) & 1u) : 0);
}

int main (int argc, char** argv)
{
    // the tests never touch your Music/SIIIIQ folder: sessions, recordings and the slice bank go to a scratch home
    const auto testHome = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siiq_test_home");
    testHome.deleteRecursively();
    setenv ("SIIQ_HOME", testHome.getFullPathName().toRawUTF8(), 1);
    if (auto* ph = std::getenv ("SIIQ_PROBE_HOME")) setenv ("SIIQ_HOME", ph, 1);   // (probes: a copy of a real home, for its stems)
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc >= 3 && juce::String (argv[1]) == "loadsession")
    {
        // does a session file load? (works on a copy; prints what each deck holds)
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        const juce::File src (juce::String::fromUTF8 (argv[2]));
        auto cp = testHome.getChildFile ("probe.siiq");
        testHome.createDirectory();
        src.copyFileTo (cp);
        const bool ok = proc.loadSession (cp);
        std::cout << "loadSession: " << (ok ? "OK" : "FAILED") << "\n";
        for (int i = 0; i < (std::getenv ("SIIQ_PROBE_HOME") ? 500 : 60); ++i) { rms (proc, 2); pump (50); }
        for (int d = 0; d < Params::numDecks; ++d)
        {
            auto s = proc.getDeck (d).getSampleForGui();
            std::cout << "deck " << d + 1 << ": " << (s != nullptr ? s->file.getFullPathName().toStdString() : std::string ("(empty)")) << "\n";
            auto k = proc.getKit (d).getKitForGui();
            if (k == nullptr) continue;
            int ed = 0;
            for (int r = 0; r < bd::numRows; ++r) for (auto& h : k->rows[r]) ed += h.edited();
            const auto v = proc.apvts.state.getProperty ("sliceEdits" + juce::String (d)).toString();
            auto items = juce::StringArray::fromTokens (v.fromFirstOccurrenceOf ("|", false, false), ";", {});
            items.removeEmptyStrings();
            std::cout << "   slices edited in the kit: " << ed << " of " << items.size() << " saved; fromStems " << k->fromStems << " canMix " << k->canMix() << " kitStems " << k->usedKitStems << "\n";
            for (auto& it : items)
            {
                auto f = juce::StringArray::fromTokens (it, ":", {});
                const int r = f[0].getIntValue(), i = f[1].getIntValue();
                const bool have = r >= 0 && r < bd::numRows && i < (int) k->rows[r].size();
                std::cout << "     " << r << ":" << i << " saved cut " << f[2] << "  now " << (have ? juce::String (k->rows[r][(size_t) i].cutStart >= 0 ? k->rows[r][(size_t) i].cutStart : k->rows[r][(size_t) i].start, 1) : juce::String ("(no such slice)"))
                          << " edited " << (have && k->rows[r][(size_t) i].edited()) << " (rank has " << (r < bd::numRows ? (int) k->rows[r].size() : 0) << ")\n";
            }
        }
        return ok ? 0 : 1;
    }
    if (argc >= 3 && juce::String (argv[1]) == "takesprobe")
    {
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        juce::String info;
        const auto bad = quantTakesCheck (proc, info, juce::File (juce::String::fromUTF8 (argv[2])));
        std::cout << (bad.isEmpty() ? "PASS" : "FAIL") << info << "\n";
        return bad.isEmpty() ? 0 : 1;
    }
    if (argc >= 2 && juce::String (argv[1]) == "startprobe")
    {
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        juce::String info;
        const auto bad = startCheck (proc, info);
        std::cout << (bad.isEmpty() ? "PASS" : "FAIL") << info << "\n";
        return bad.isEmpty() ? 0 : 1;
    }
    if (argc >= 3 && juce::String (argv[1]) == "rightclick")
    {
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        proc.loadFile (0, juce::File (juce::String::fromUTF8 (argv[2])));
        for (int i = 0; i < 200; ++i) { rms (proc, 1); pump (20); }
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (MeltdeckEditor::designW, MeltdeckEditor::designH);
        pump (500);
        juce::String info;
        const auto bad = rightClickReal (proc, *ed, argc >= 4 ? juce::String (argv[3]).getIntValue() : 26, info);
        std::cout << (bad.isEmpty() ? "PASS " : "FAIL ") << info << "\n" << bad << "\n";
        return bad.isEmpty() ? 0 : 1;
    }
    if (argc >= 3 && juce::String (argv[1]) == "melrow")
    {
        // per deck: the session's slices with the MELODY rank cut as chops (v3), as the session keeps them (kitHits)
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        auto cp = testHome.getChildFile ("probe.siiq");
        testHome.createDirectory();
        juce::File (juce::String::fromUTF8 (argv[2])).copyFileTo (cp);
        if (! proc.loadSession (cp)) { std::cout << "can't load\n"; return 1; }
        for (int i = 0; i < 500; ++i) { rms (proc, 2); pump (50); }
        for (int d = 0; d < Params::numDecks; ++d)
        {
            auto s = proc.getDeck (d).getSampleForGui();
            auto k = proc.getKit (d).getKitForGui();
            if (s == nullptr || k == nullptr) continue;
            auto a = bd::analyse (s, proc.getDeck (d).gridFor (*s), -1, -1, false, 3);
            bd::KitData nk (*k);
            nk.rows[bd::notes] = a->rows[bd::notes];
            std::cout << "MELROW " << d << " " << (int) a->rows[bd::notes].size() << " " << MeltdeckProcessor::hitsToString (nk) << "\n";
        }
        return 0;
    }
    if (argc >= 3 && juce::String (argv[1]) == "melprobe")
    {
        // MELODY: the old cut (v2) and the chops (v3) on a copy of a session
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        auto cp = testHome.getChildFile ("probe.siiq");
        testHome.createDirectory();
        juce::File (juce::String::fromUTF8 (argv[2])).copyFileTo (cp);
        if (! proc.loadSession (cp)) { std::cout << "can't load\n"; return 1; }
        for (int i = 0; i < 500; ++i) { rms (proc, 2); pump (50); }
        for (int d = 0; d < Params::numDecks; ++d)
        {
            auto s = proc.getDeck (d).getSampleForGui();
            auto k = proc.getKit (d).getKitForGui();
            if (s == nullptr || k == nullptr) continue;
            std::cout << "deck " << d + 1 << ": " << s->file.getFileName() << " (" << juce::String (s->length() / s->sampleRate, 1) << " s, stems " << (int) k->fromStems << ")\n";
            const auto grid = proc.getDeck (d).gridFor (*s);
            for (int ver : { 2, 3 })
            {
                auto a = bd::analyse (s, grid, -1, -1, false, ver);
                juce::String line;
                for (auto& h : a->rows[bd::notes]) line << juce::String (h.start / s->sampleRate, 2) << "+" << juce::String (h.len / s->sampleRate, 2) << " ";
                std::cout << "   v" << ver << " MELODY (" << (int) a->rows[bd::notes].size() << ") " << line << "\n";
            }
        }
        return 0;
    }
    if (argc >= 4 && juce::String (argv[1]) == "voxprobe")
    {
        // VOX / ADLIB slices before and after the voice check (on a copy of a session), and the slice editor's stem lanes as a picture
        MeltdeckProcessor proc;
        proc.prepareToPlay (44100.0, 512);
        auto cp = testHome.getChildFile ("probe.siiq");
        testHome.createDirectory();
        juce::File (juce::String::fromUTF8 (argv[2])).copyFileTo (cp);
        if (! proc.loadSession (cp)) { std::cout << "can't load\n"; return 1; }
        for (int i = 0; i < 500; ++i) { rms (proc, 2); pump (50); }
        for (int d = 0; d < Params::numDecks; ++d)
        {
            auto s = proc.getDeck (d).getSampleForGui();
            auto k = proc.getKit (d).getKitForGui();
            if (s == nullptr || k == nullptr || ! k->canMix()) continue;
            std::cout << "deck " << d + 1 << ": " << s->file.getFileName() << "\n";
            const auto grid = proc.getDeck (d).gridFor (*s);
            for (int ver : { 1, 2 })
            {
                auto a = bd::analyse (s, grid, -1, -1, false, ver);
                for (int r : { (int) bd::vox, (int) bd::adlib })
                {
                    juce::String line;
                    for (auto& h : a->rows[r])
                    {
                        const double secs = juce::jlimit (0.08, 0.6, h.len / s->sampleRate);
                        auto en = [&] (const juce::AudioBuffer<float>& b) { double e = 0; const int i0 = (int) h.start, i1 = juce::jmin (b.getNumSamples(), i0 + (int) (secs * s->sampleRate));
                                                                            for (int c = 0; c < b.getNumChannels(); ++c) { auto* p = b.getReadPointer (c); for (int i = i0; i < i1; ++i) e += p[i] * p[i]; } return (float) e; };
                        const float ev = en (a->bufferOf (0)), em = en (s->buffer);
                        line << juce::String (h.start / s->sampleRate, 1) << "s:" << juce::String (ev / (em + 1e-12f), 2) << " ";
                    }
                    std::cout << "   v" << ver << " " << bd::rowNames[r] << " (" << (int) a->rows[r].size() << ") " << line << "\n";
                }
            }
            if (! k->rows[bd::vox].empty())
            {
                ui::SliceStartPanel se (proc, d, bd::vox, 0, juce::Colours::lightblue, nullptr);
                se.setVisible (true);
                pump (100);
                auto img = se.createComponentSnapshot (se.getLocalBounds(), true, 2.f);
                juce::File out (juce::String::fromUTF8 (argv[3]) + "_d" + juce::String (d + 1) + ".png");
                out.deleteFile(); juce::FileOutputStream os (out); juce::PNGImageFormat().writeImageToStream (img, os);
            }
        }
        return 0;
    }
    if (argc >= 3 && juce::String (argv[1]) == "mixprobe")
    {
        // a session (on a copy) playing: how hard the master limiter works, and the mix's punch (crest)
        MeltdeckProcessor proc;
        const double rate = 44100.0;
        proc.prepareToPlay (rate, 512);
        auto cp = testHome.getChildFile ("probe.siiq");
        testHome.createDirectory();
        juce::File (juce::String::fromUTF8 (argv[2])).copyFileTo (cp);
        if (! proc.loadSession (cp)) { std::cout << "can't load\n"; return 1; }
        for (int i = 0; i < 300; ++i) { rms (proc, 1); pump (40); }
        for (int d = 0; d < Params::numDecks; ++d)
        {
            auto& dk = proc.getDeck (d);
            if (dk.getSampleForGui() == nullptr) continue;
            std::cout << "deck " << d + 1 << ": gain " << proc.apvts.getRawParameterValue (Params::d (d, "gain"))->load()
                      << " keylock " << proc.apvts.getRawParameterValue (Params::d (d, "keylock"))->load()
                      << " sync " << proc.apvts.getRawParameterValue (Params::d (d, "sync"))->load()
                      << " kit " << proc.apvts.getRawParameterValue (Params::d (d, "kit"))->load()
                      << " playing " << dk.uiPlaying.load() << "\n";
            if (! dk.uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, d);
        }
        std::cout << "master bpm " << proc.apvts.getRawParameterValue ("bpm")->load() << ", mgain " << proc.apvts.getRawParameterValue ("mgain")->load()
                  << ", squash " << proc.apvts.getRawParameterValue ("mb_on")->load() << "\n";
        rms (proc, 100);
        juce::AudioBuffer<float> blk (2, 512);
        juce::MidiBuffer midi;
        const int blocks = (int) (15.0 * rate / 512);
        int over1 = 0, over3 = 0, over6 = 0; double sumDb = 0, crestSum = 0; int crestN = 0; float worst = 0.f;
        for (int b = 0; b < blocks; ++b)
        {
            blk.clear();
            proc.processBlock (blk, midi);
            const float l = proc.uiLimitDb.load();
            sumDb += l; worst = juce::jmin (worst, l);
            over1 += l < -1.f; over3 += l < -3.f; over6 += l < -6.f;
            const double pk = juce::jmax (blk.getMagnitude (0, 0, 512), blk.getMagnitude (1, 0, 512));
            const double r = 0.5 * (blk.getRMSLevel (0, 0, 512) + blk.getRMSLevel (1, 0, 512));
            if (r > 1e-4) { crestSum += 20.0 * std::log10 (pk / r); ++crestN; }
        }
        std::cout << "limiter: mean " << juce::String (sumDb / blocks, 1) << " dB, worst " << juce::String (worst, 1) << " dB, time over 1/3/6 dB: "
                  << juce::String (100.0 * over1 / blocks, 0) << "% / " << juce::String (100.0 * over3 / blocks, 0) << "% / " << juce::String (100.0 * over6 / blocks, 0)
                  << "%, crest " << juce::String (crestSum / juce::jmax (1, crestN), 1) << " dB\n";
        return 0;
    }
    if (argc >= 3 && juce::String (argv[1]) == "stretchlab")
    {
        // keylock engine settings: a round trip (pitch down by t, then back up) should give back the file.
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (juce::String::fromUTF8 (argv[2]))));
        if (r == nullptr) return 1;
        const double sr = r->sampleRate;
        const int N = (int) (10.0 * sr);
        juce::AudioBuffer<float> in (2, N);
        r->read (&in, 0, N, (juce::int64) (r->lengthInSamples * 0.3), true, true);
        auto run = [&] (signalsmith::stretch::SignalsmithStretch<float>& st, const juce::AudioBuffer<float>& x, float tr, float tl, juce::AudioBuffer<float>& y)
        {
            st.reset();
            st.setTransposeFactor (tr, tl);
            const int lat = st.inputLatency() + st.outputLatency();
            juce::AudioBuffer<float> xin (2, N + lat); xin.clear();
            for (int c = 0; c < 2; ++c) xin.copyFrom (c, 0, x, c, 0, N);
            juce::AudioBuffer<float> yo (2, N + lat); yo.clear();
            for (int pos = 0; pos < N + lat; pos += 512)
            {
                const int n = juce::jmin (512, N + lat - pos);
                const float* ins[2] { xin.getReadPointer (0, pos), xin.getReadPointer (1, pos) };
                float* outs[2] { yo.getWritePointer (0, pos), yo.getWritePointer (1, pos) };
                st.process (ins, n, outs, n);
            }
            y.setSize (2, N);
            for (int c = 0; c < 2; ++c) y.copyFrom (c, 0, yo, c, lat, N);
        };
        auto score = [&] (const juce::AudioBuffer<float>& y)
        {
            const int a = (int) (1.0 * sr), b = N - (int) (1.0 * sr);
            double e = 0, sg = 0, hy = 0, hx = 0;
            const float k = (float) std::exp (-juce::MathConstants<double>::twoPi * 4000.0 / sr);
            for (int c = 0; c < 2; ++c)
            {
                float ly = 0, lx = 0;
                for (int i = 0; i < N; ++i)
                {
                    const float xv = in.getSample (c, i), yv = y.getSample (c, i);
                    ly = yv + k * (ly - yv); lx = xv + k * (lx - xv);
                    if (i < a || i >= b) continue;
                    e += (yv - xv) * (yv - xv); sg += xv * xv; hy += (yv - ly) * (yv - ly); hx += (xv - lx) * (xv - lx);
                }
            }
            return juce::String (10.0 * std::log10 (e / sg), 1) + " dB err, HF " + juce::String (10.0 * std::log10 (hy / hx), 2) + " dB";
        };
        struct Cfg { const char* name; double blk, iv; bool tlOn; };
        const Cfg cfgs[] { { "now 100/25 ms", 0.1, 0.025, false }, { "100/25 + tonality 8k", 0.1, 0.025, true },
                           { "120/30 + tonality 8k", 0.12, 0.03, true }, { "80/20 + tonality 8k", 0.08, 0.02, true },
                           { "60/15 + tonality 8k", 0.06, 0.015, true }, { "100/20 + tonality 8k", 0.1, 0.02, true },
                           { "80/16 + tonality 6k", 0.08, 0.016, true } };
        for (auto& c : cfgs)
        {
            signalsmith::stretch::SignalsmithStretch<float> st;
            st.configure (2, (int) (c.blk * sr), (int) (c.iv * sr));
            const float tl = c.tlOn ? (float) ((juce::String (c.name).contains ("6k") ? 6000.0 : 8000.0) / sr) : 0.f;
            juce::AudioBuffer<float> y1, y2, y3;
            run (st, in, 1.f, tl, y1);
            run (st, in, 0.89f, tl, y2);
            run (st, y2, 1.f / 0.89f, tl, y3);
            std::cout << c.name << ":  same pitch " << score (y1) << "  |  round trip -2 st " << score (y3) << "\n";
        }
        return 0;
    }
    if (argc >= 3 && juce::String (argv[1]) == "quality")
    {
        // How close is what the app plays to the file itself? deck 1 alone, default settings, 12 s from 30% in.
        // modes: native (SYNC off: speed 1), sync5 (SYNC on, master 5% faster than the track). Prints:
        // HF = energy above 4 kHz vs the file (dB), crest = mean peak/rms of 20 ms frames (transients), err = residual after alignment
        const juce::String mode = argc >= 4 ? juce::String (argv[3]) : juce::String ("native");
        const double rate = 44100.0;
        MeltdeckProcessor proc;
        proc.prepareToPlay (rate, 512);
        const juce::File f (juce::String::fromUTF8 (argv[2]));
        if (! proc.loadFile (0, f)) { std::cout << "can't load\n"; return 1; }
        auto smp = proc.getDeck (0).getSampleForGui();
        for (int i = 0; i < 400 && (smp == nullptr || smp->detectedBpm <= 0.0); ++i) { rms (proc, 1); pump (50); smp = proc.getDeck (0).getSampleForGui(); }
        if (smp == nullptr) return 1;
        const bool sync = mode.startsWith ("sync");
        setParam (proc, Params::d (0, "sync"), sync ? 1.f : 0.f);
        if (mode.contains ("nokl")) setParam (proc, Params::d (0, "keylock"), 0.f);
        if (sync) setParam (proc, "bpm", (float) (smp->detectedBpm * 1.05));
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.3);
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        rms (proc, (int) (1.0 * rate / 512));
        const int N = (int) (12.0 * rate);
        juce::AudioBuffer<float> outB (2, N);
        juce::AudioBuffer<float> blk (2, 512);
        juce::MidiBuffer midi;
        const double pos0 = proc.getDeck (0).uiPos.load();
        float limMin = 0.f;
        for (int done = 0; done < N; done += 512)
        {
            blk.clear();
            proc.processBlock (blk, midi);
            const int n = juce::jmin (512, N - done);
            for (int c = 0; c < 2; ++c) outB.copyFrom (c, done, blk, c, 0, n);
            limMin = juce::jmin (limMin, proc.uiLimitDb.load());
        }
        // the file over the same stretch (resampled to 44.1k at the heard speed)
        const double speed = (sync ? 1.05 : 1.0) * smp->sampleRate / rate;
        juce::AudioBuffer<float> src (2, N);
        const int pad = 132300;
        juce::AudioBuffer<float> srcW (2, N + 2 * pad);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < N + 2 * pad; ++i)
            {
                const double sp = pos0 + (i - pad) * speed;
                const int k = juce::jlimit (0, smp->length() - 2, (int) sp);
                const float t = (float) (sp - k);
                const float* d = smp->buffer.getReadPointer (c);
                srcW.setSample (c, i, d[k] + (d[k + 1] - d[k]) * t);
            }
        // align: best lag over +-pad (on 4 s of mono)
        const int M = (int) (4.0 * rate);
        auto mono = [] (const juce::AudioBuffer<float>& b, int i) { return b.getSample (0, i) + b.getSample (1, i); };
        int bestLag = 0; double best = -1e30;
        for (int lag = 0; lag < 2 * pad; lag += 1)
        {
            double acc = 0;
            for (int i = 0; i < M; i += 16) acc += mono (outB, i + N / 4) * mono (srcW, i + N / 4 + lag);
            if (acc > best) { best = acc; bestLag = lag; }
        }
        for (int c = 0; c < 2; ++c) src.copyFrom (c, 0, srcW, c, bestLag, N);
        auto hfRatio = [&] (const juce::AudioBuffer<float>& b)
        {
            const float a = (float) std::exp (-juce::MathConstants<double>::twoPi * 4000.0 / rate);
            double hf = 0, all = 0;
            for (int c = 0; c < 2; ++c)
            {
                float lp = 0.f;
                for (int i = 0; i < N; ++i) { const float x = b.getSample (c, i); lp = x + a * (lp - x); const float h = x - lp; hf += h * h; all += x * x; }
            }
            return hf / juce::jmax (1e-12, all);
        };
        auto crest = [&] (const juce::AudioBuffer<float>& b)
        {
            const int fr = (int) (0.02 * rate);
            double sum = 0; int cnt = 0;
            for (int i = 0; i + fr <= N; i += fr)
            {
                double pk = 0, e = 0;
                for (int k = 0; k < fr; ++k) { const double x = mono (b, i + k); pk = juce::jmax (pk, std::abs (x)); e += x * x; }
                const double r = std::sqrt (e / fr);
                if (r > 1e-4) { sum += 20.0 * std::log10 (pk / r); ++cnt; }
            }
            return cnt > 0 ? sum / cnt : 0.0;
        };
        double num = 0, den = 0;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < N; ++i) { num += outB.getSample (c, i) * src.getSample (c, i); den += src.getSample (c, i) * src.getSample (c, i); }
        const double g = num / juce::jmax (1e-12, den);
        double err = 0, sig = 0;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < N; ++i) { const double e = outB.getSample (c, i) - g * src.getSample (c, i); err += e * e; sig += g * g * src.getSample (c, i) * src.getSample (c, i); }
        {
            // average spectrum, octave bands: output vs the file (alignment does not matter)
            juce::dsp::FFT fft (12);
            const int F = 4096;
            auto bands = [&] (const juce::AudioBuffer<float>& b)
            {
                std::vector<double> acc (F / 2, 0.0);
                std::vector<float> w ((size_t) 2 * F);
                for (int i = 0; i + F <= N; i += F / 2)
                {
                    std::fill (w.begin(), w.end(), 0.f);
                    for (int k = 0; k < F; ++k) w[(size_t) k] = (float) (mono (b, i + k) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * k / F)));
                    fft.performFrequencyOnlyForwardTransform (w.data());
                    for (int k = 0; k < F / 2; ++k) acc[(size_t) k] += (double) w[(size_t) k] * w[(size_t) k];
                }
                std::vector<double> o;
                for (double fc = 31.25; fc < 20000.0; fc *= 2.0)
                {
                    double e = 0;
                    for (int k = 1; k < F / 2; ++k) { const double hz = k * rate / F; if (hz >= fc / 1.414 && hz < fc * 1.414) e += acc[(size_t) k]; }
                    o.push_back (e);
                }
                return o;
            };
            auto bo = bands (outB), bs = bands (src);
            double tot = 0, tots = 0; for (size_t i = 0; i < bo.size(); ++i) { tot += bo[i]; tots += bs[i]; }
            std::cout << "  bands (out vs file, level-matched):";
            double fc = 31.25;
            for (size_t i = 0; i < bo.size(); ++i, fc *= 2.0)
                std::cout << " " << (fc < 1000 ? juce::String ((int) fc) : juce::String (fc / 1000.0, 0) + "k") << ":"
                          << juce::String (10.0 * std::log10 ((bo[i] / tot) / juce::jmax (1e-30, bs[i] / tots)), 1);
            std::cout << "\n";
        }
        auto sideRatio = [&] (const juce::AudioBuffer<float>& b)
        {
            double m = 0, sd = 0;
            for (int i = 0; i < N; ++i) { const double l = b.getSample (0, i), r = b.getSample (1, i); m += (l + r) * (l + r); sd += (l - r) * (l - r); }
            return 10.0 * std::log10 (sd / juce::jmax (1e-12, m));
        };
        std::cout << "  side/mid: out " << juce::String (sideRatio (outB), 1) << " dB, file " << juce::String (sideRatio (src), 1) << " dB\n";
        std::cout << mode << ": HF " << juce::String (10.0 * std::log10 (hfRatio (outB) / hfRatio (src)), 2) << " dB, crest "
                  << juce::String (crest (outB), 2) << " vs file " << juce::String (crest (src), 2) << " dB, err "
                  << juce::String (10.0 * std::log10 (err / juce::jmax (1e-12, sig)), 1) << " dB, gain " << juce::String (g, 3)
                  << ", lag " << (bestLag - pad) << ", limiter min " << juce::String (limMin, 1) << " dB, track bpm " << juce::String (smp->detectedBpm, 1) << "\n";
        return 0;
    }
    if (argc >= 3 && juce::String (argv[1]) == "beatfit")
    {
        // How well does the detected grid sit on a real track? Offset of the attacks nearest each grid beat, per 20 s.
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (juce::String::fromUTF8 (argv[2]))));
        if (r == nullptr) { std::cout << "can't read\n"; return 1; }
        SampleData sd;
        sd.sampleRate = r->sampleRate;
        const int len = (int) juce::jmin ((juce::int64) (r->sampleRate * 600), r->lengthInSamples);
        sd.buffer.setSize (2, len);
        r->read (&sd.buffer, 0, len, 0, true, true);
        sd.computePeaks();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        sd.detectBeats();
        if (argc >= 4 && juce::String (argv[3]) == "linear" && ! sd.beatMap.empty())
        {   // compare: one straight grid fitted through the map
            const auto& m = sd.beatMap; const double n = (double) m.size();
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (size_t i = 0; i < m.size(); ++i) { sx += (double) i; sy += m[i]; sxx += (double) i * i; sxy += i * m[i]; }
            const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
            sd.detectedAnchor = (sy - slope * sx) / n; sd.detectedBpm = 60.0 * sd.sampleRate / slope; sd.beatMap.clear();
        }
        std::cout << "bpm " << sd.detectedBpm << "  anchor " << sd.detectedAnchor / sd.sampleRate << " s  conf " << sd.beatConfidence
                  << "  (" << (juce::Time::getMillisecondCounterHiRes() - t0) << " ms)";
        if (! sd.beatMap.empty()) std::cout << "  beat map: " << sd.beatMap.size() << " beats";
        std::cout << "\n";
        const double seg = 20.0 * sd.sampleRate;
        for (double s0 = 0; s0 < len; s0 += seg)
        {
            std::vector<double> offs;
            for (double k = std::ceil (sd.posToBeat (s0)); sd.beatToPos (k) < juce::jmin ((double) len, s0 + seg); k += 1.0)
            {
                const double gb = sd.beatToPos (k);
                const double o = sd.nearestOnset (gb);
                if (std::abs (o - gb) < 0.06 * sd.sampleRate) offs.push_back ((o - gb) / sd.sampleRate * 1000.0);
            }
            if (offs.size() < 4) { std::cout << "  " << (int) (s0 / sd.sampleRate) << "s: (few attacks)\n"; continue; }
            std::sort (offs.begin(), offs.end());
            std::cout << "  " << (int) (s0 / sd.sampleRate) << "s: median " << offs[offs.size() / 2] << " ms  (" << offs.size() << " beats with attacks)\n";
        }
        return 0;
    }
    if (argc >= 4 && juce::String (argv[1]) == "stemparity")
    {
        // Native stem engine on its own: separate a file, time it, write the stems for comparison with Demucs
        juce::ScopedJuceInitialiser_GUI gui;
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (juce::String::fromUTF8 (argv[2]))));
        if (r == nullptr) { std::cout << "can't read\n"; return 1; }
        SampleData sd;
        sd.sampleRate = r->sampleRate;
        sd.buffer.setSize (2, (int) r->lengthInSamples);
        r->read (&sd.buffer, 0, (int) r->lengthInSamples, 0, true, true);
        sd.computePeaks();
        sd.prepareProgressiveStems();
        StemEngine eng; juce::String err;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        int firstReadyMs = -1;
        const double startPos = argc >= 5 ? juce::String (argv[4]).getDoubleValue() * sd.length() : 0.0;
        const bool ok = eng.separate (sd, [&] { return startPos; }, [] { return false; },
            [&] (float) { if (firstReadyMs < 0 && sd.stemReadyAt (startPos)) firstReadyMs = (int) (juce::Time::getMillisecondCounterHiRes() - t0); }, err);
        const double secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        std::cout << (ok ? "OK" : ("FAIL " + err).toStdString()) << "  track " << sd.length() / sd.sampleRate << " s  took " << secs
                  << " s  (" << (sd.length() / sd.sampleRate) / secs << "x real time)  stems at playhead after " << firstReadyMs << " ms\n";
        const juce::File out (juce::String::fromUTF8 (argv[3]));
        out.createDirectory();
        const char* names[] { "vocals.wav", "drums.wav", "bass.wav", "music.wav" };
        juce::WavAudioFormat wav;
        for (int i = 0; i < 4; ++i)
        {
            auto f = out.getChildFile (names[i]); f.deleteFile();
            std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sd.sampleRate, 2, 32, {}, 0));
            os.release();
            w->writeFromAudioSampleBuffer (sd.stems[(size_t) i], 0, sd.length());
        }
        return ok ? 0 : 1;
    }
    if (argc >= 5 && juce::String (argv[1]) == "kitlab")
    {
        // kitlab <audio> <stem cache dir> <out dir>: split (kept in the cache dir), cut the kit, write every slice as a
        // WAV (as the rank plays it, BANDS on) and slices.csv. For judging the slice picker on real tracks
        juce::ScopedJuceInitialiser_GUI gui;
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        auto readTo = [&] (const juce::File& f, juce::AudioBuffer<float>& b, double& rate)
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr) return false;
            rate = r->sampleRate;
            b.setSize (2, (int) r->lengthInSamples);
            return r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        };
        auto writeFrom = [] (const juce::File& f, const juce::AudioBuffer<float>& b, double rate)
        {
            f.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, 2, 32, {}, 0));
            os.release();
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        };
        auto sd = std::make_shared<SampleData>();
        sd->file = juce::File (juce::String::fromUTF8 (argv[2]));
        if (! readTo (sd->file, sd->buffer, sd->sampleRate)) { std::cout << "can't read\n"; return 1; }
        const juce::File cache (juce::String::fromUTF8 (argv[3])), out (juce::String::fromUTF8 (argv[4]));
        cache.createDirectory(); out.deleteRecursively(); out.createDirectory();
        sd->computePeaks();
        const char* names[] { "vocals.wav", "drums.wav", "bass.wav", "music.wav", "kitbass.wav", "kitother.wav" };
        juce::AudioBuffer<float>* bufs[] { &sd->stems[0], &sd->stems[1], &sd->stems[2], &sd->stems[3], &sd->kitBass, &sd->kitOther };
        bool have = true; double dummy = 0.0;
        for (int i = 0; i < 6 && have; ++i) have = readTo (cache.getChildFile (names[i]), *bufs[i], dummy);
        if (have) sd->hasStems = true;
        else
        {
            sd->prepareProgressiveStems();
            StemEngine eng; juce::String err;
            if (! eng.separate (*sd, [] { return 0.0; }, [] { return false; }, [] (float) {}, err)) { std::cout << "FAIL " << err << "\n"; return 1; }
            for (int i = 0; i < 6; ++i) writeFrom (cache.getChildFile (names[i]), *bufs[i], sd->sampleRate);
        }
        sd->detectBeats();
        Deck::Grid g; g.s = sd.get(); g.anchor = sd->detectedAnchor; g.spb = sd->sampleRate * 60.0 / juce::jmax (1.0, sd->detectedBpm);
        g.map = sd->beatMap.size() >= 2; if (g.map) g.off = std::round (sd->posToBeat (g.anchor));
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        auto kit = bd::analyse (sd, g, -1);
        std::cout << sd->file.getFileNameWithoutExtension() << "  " << sd->detectedBpm << " BPM  analysis "
                  << (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 << " s\n";
        juce::String csv ("row,idx,name,start,len,beat,hz,level,file\n");
        for (int r = 0; r < bd::numRows; ++r)
            for (int h = 0; h < (int) kit->rows[r].size(); ++h)
            {
                const auto& x = kit->rows[r][(size_t) h];
                juce::AudioBuffer<float> b;
                if (! bd::renderSlice (*kit, r, h, true, b)) continue;
                const auto fn = bd::rowTitle (r).replaceCharacter (' ', '_') + "_" + juce::String (h + 1).paddedLeft ('0', 2) + ".wav";
                writeFrom (out.getChildFile (fn), b, sd->sampleRate);
                csv << bd::rowTitle (r) << "," << h + 1 << "," << x.name << "," << x.start / sd->sampleRate << "," << x.len / sd->sampleRate << ","
                    << g.beat (x.start) << "," << x.hz << "," << x.level << "," << fn << "\n";
            }
        out.getChildFile ("slices.csv").replaceWithText (csv);
        return 0;
    }

    if (argc < 3) { std::cout << "usage: MeltdeckTest <audio file> <snapshot.png> [noStems]\n"; return 1; }
    const juce::File file (juce::String::fromUTF8 (argv[1]));
    const juce::File png (juce::String::fromUTF8 (argv[2]));
    const bool doStems = argc < 4;
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n"; if (! ok) ++failures; };

    {
        // UPDATES: version compare and the GitHub "releases/latest" answer (no network in the tests)
        const bool cmp = upd::compare ("v0.3.0", "0.2.0") > 0 && upd::compare ("v0.2.0", "0.2.0") == 0
                      && upd::compare ("0.2.9", "0.10.0") < 0 && upd::compare ("v1.0", "0.9.9") > 0 && upd::compare ("0.3.0-beta", "0.3.0") == 0;
        auto r = upd::parse (R"({"tag_name":"v0.3.0","html_url":"https://github.com/KIIIIYAANI/SIIIIQ/releases/tag/v0.3.0","body":"New: things",
                                "assets":[{"name":"notes.txt","browser_download_url":"x"},{"name":"SIIIIQ-0.3.0-mac.zip","browser_download_url":"https://github.com/z.zip"}]})");
        auto bad = upd::parse (R"({"message":"Not Found"})");
        check (cmp && r.ok && r.tag == "v0.3.0" && r.zipUrl == "https://github.com/z.zip" && r.notes == "New: things"
                   && ! bad.ok && bad.error == "Not Found" && upd::currentVersion() != "0.0.0",
               "updates: versions compare, the GitHub release is read (this app is " + upd::currentVersion() + ")");
    }

    MeltdeckProcessor proc;
    proc.setPlayConfigDetails (2, 2, 44100.0, 512);
    proc.prepareToPlay (44100.0, 512);
    // the older tests expect PLAY to start at once and pause to stay where it is
    setParam (proc, "launchQ", 0.f);
    setParam (proc, "pauseToStart", 0.f);

    check (proc.loadFile (0, file), "load " + file.getFileName());
    std::cout << "  detected " << proc.apvts.getRawParameterValue (Params::d (0, "sbpm"))->load() << " BPM, first downbeat at "
              << proc.getDeck (0).gridAnchor.load() / 44100.0 << " s, confidence " << proc.getDeck (0).getSampleForGui()->beatConfidence << "\n";
    proc.loadFile (1, file);
    auto s = proc.getDeck (0).getSampleForGui();
    std::cout << "  title='" << s->info.title << "' artist='" << s->info.artist << "' art=" << (s->info.artwork.isValid() ? "yes" : "no") << "\n";

    setParam (proc, Params::d (0, "wrap"), 1.f);   // keep the 40 s test clip looping for the long tests
    proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
    const double base = rms (proc, 200);
    check (base > 0.001, "deck plays (rms " + juce::String (base, 4) + ")");
    {
        // MASTER drag-out: the last whole bars of the master as it sounds now; silence gives no file
        rms (proc, 900);   // ~10 s more history
        juce::AudioBuffer<float> mb; double mr = 0.0; int got = 0;
        const bool ok = proc.grabMasterBars (2, mb, mr, &got);
        const double want = got * 4.0 * 60.0 / proc.uiBpm.load() * mr;
        setParam (proc, "mgain", 0.f);
        rms (proc, 1100);   // 12.8 s of silence
        juce::AudioBuffer<float> sb; double sr2 = 0.0;
        const bool silent = ! proc.grabMasterBars (4, sb, sr2);
        setParam (proc, "mgain", 1.f);
        rms (proc, 20);
        check (ok && got == 2 && std::abs (mb.getNumSamples() - want) < 2.0 && mb.getRMSLevel (0, 0, mb.getNumSamples()) > 0.01f && silent,
               "MASTER drag: the last " + juce::String (got) + " bars as they play (" + juce::String (mb.getNumSamples() / mr, 2) + " s" + (silent ? "" : ", SILENCE GAVE A FILE") + "); after the mix goes quiet there is no stale file");
    }
    {
        // TRACK GAIN: -12 dB before the deck volume = a quarter of the level ... 0 dB = as before
        setParam (proc, Params::d (0, "trim"), -12.f);
        rms (proc, 20);
        const double cut = rms (proc, 200);
        setParam (proc, Params::d (0, "trim"), 0.f);
        rms (proc, 20);
        check (cut < base * 0.4 && cut > base * 0.1, "TRACK GAIN -12 dB lowers the deck (" + juce::String (cut, 4) + " vs " + juce::String (base, 4) + ")");
    }

    proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.5);
    rms (proc, 1);
    const double pos = proc.getDeck (0).uiPos.load() / s->length();
    check (std::abs (pos - 0.5) < 0.05, "seek to 50% (at " + juce::String (pos, 3) + ")");

    if (doStems)
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        proc.requestStems (0);
        while (proc.getStemSeparator().getState (0) != StemSeparator::done && proc.getStemSeparator().getState (0) != StemSeparator::failed
               && juce::Time::getMillisecondCounter() - t0 < 900000)
            pump (200);
        pump (300);
        std::cout << "  separation: " << proc.getStemSeparator().getMessage (0) << " in " << (juce::Time::getMillisecondCounter() - t0) / 1000.0 << "s\n";
        auto st = proc.getDeck (0).getSampleForGui();
        check (st->hasStems, "deck 0 has stems after separation");
        if (st->hasStems)
        {
            double e[4];
            for (int k = 0; k < 4; ++k) e[k] = st->stems[(size_t) k].getRMSLevel (0, 0, st->length());
            std::cout << "  stem rms vox/drm/bass/mus: " << e[0] << " " << e[1] << " " << e[2] << " " << e[3] << "\n";
            proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.3);
            const double full = rms (proc, 150);
            for (int k = 0; k < 4; ++k) setParam (proc, Params::d (0, Params::stemMuteIDs[k]), k == 0 ? 0.f : 1.f);
            proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.3);
            const double voxOnly = rms (proc, 150);
            for (int k = 0; k < 4; ++k) setParam (proc, Params::d (0, Params::stemMuteIDs[k]), 1.f);
            rms (proc, 20);
            const double none = rms (proc, 100);
            for (int k = 0; k < 4; ++k) setParam (proc, Params::d (0, Params::stemMuteIDs[k]), 0.f);
            check (voxOnly < full * 0.95 && voxOnly > 0.0, "vocals-only differs from full mix (" + juce::String (voxOnly, 4) + " vs " + juce::String (full, 4) + ")");
            check (none < 0.002, "all stems muted = silence (rms " + juce::String (none, 5) + ")");
            check (StemSeparator::isCached (file), "stems cached on disk");
        }
    }

    // ---- Recording ----
    auto record = [&] (int source, double seconds, bool sine) -> juce::File
    {
        setParam (proc, "recSource", (float) source);
        setParam (proc, "recQuant", 0.f);
        setParam (proc, "recFormat", 0.f);
        setParam (proc, "recTarget", 3.f);
        proc.lastRecordedFile = {};
        feedSine = sine;
        setParam (proc, "rec", 1.f);
        const int blocks = (int) (seconds * 44100.0 / 512.0);
        for (int b = 0; b < blocks; b += 200) { rms (proc, juce::jmin (200, blocks - b)); pump (1); }
        setParam (proc, "rec", 0.f);
        for (int k = 0; k < 400 && (proc.uiRecState.load() != 0 || proc.lastRecordedFile.isEmpty()); ++k) { rms (proc, 2); pump (20); }
        feedSine = false;
        return juce::File (proc.lastRecordedFile);
    };
    auto fileStats = [&] (const juce::File& f, double& secs) -> double
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) { secs = 0; return 0; }
        secs = r->lengthInSamples / r->sampleRate;
        const int n = (int) juce::jmin<juce::int64> (r->lengthInSamples, 44100 * 20);
        juce::AudioBuffer<float> b (2, n);
        r->read (&b, 0, n, r->lengthInSamples - n, true, true);
        return b.getRMSLevel (0, 0, n);
    };
    {
        double secs = 0;
        auto f1 = record (2, 2.0, false);
        const double r1 = fileStats (f1, secs);
        check (f1.existsAsFile() && r1 > 0.001, "record master (resample): " + f1.getFileName() + " rms " + juce::String (r1, 4) + ", " + juce::String (secs, 2) + "s");
        auto f2 = record (0, 2.0, true);
        const double r2 = fileStats (f2, secs);
        check (f2.existsAsFile() && r2 > 0.1, "record input (440 Hz test tone): rms " + juce::String (r2, 4) + ", " + juce::String (secs, 2) + "s");
        {
            // REC GAIN: -12 dB on the input = a quarter of the recorded level
            setParam (proc, "inGain", -12.f);
            auto fg = record (0, 2.0, true);
            setParam (proc, "inGain", 0.f);
            double sg = 0;
            const double rg = fileStats (fg, sg);
            check (rg > r2 * 0.18 && rg < r2 * 0.32, "REC GAIN -12 dB records at a quarter level (" + juce::String (rg, 4) + " vs " + juce::String (r2, 4) + ")");
        }
        auto f3 = record (2, 150.0, false);
        const double r3 = fileStats (f3, secs);
        check (secs > 149.0 && r3 > 0.0005, "record past 2 minutes: " + juce::String (secs, 1) + "s, rms " + juce::String (r3, 4));
        check (proc.getDeck (3).getSampleForGui() != nullptr, "take loaded into target deck 4");
        for (auto& f : { f1, f2, f3 }) f.deleteFile();
    }

    // ---- LOOP EQ / LOOP VOL / FX > LOOP, launch sizes, Cmd+Space, sampler sources ----
    {
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.3);
        const double dry = rms (proc, 100);
        for (int b = 1; b < 7; ++b) setParam (proc, Params::d (0, ("eq" + juce::String (b + 1) + "Db").toRawUTF8()), -15.f);
        rms (proc, 20);
        const double cut = rms (proc, 100);
        for (int b = 1; b < 7; ++b) setParam (proc, Params::d (0, ("eq" + juce::String (b + 1) + "On").toRawUTF8()), 0.f);
        rms (proc, 20);
        const double bandsOff = rms (proc, 100);
        for (int b = 1; b < 7; ++b) setParam (proc, Params::d (0, ("eq" + juce::String (b + 1) + "On").toRawUTF8()), 1.f);
        check (std::abs (bandsOff - dry) < dry * 0.15, "TRACK EQ: bands switched off leave the sound (" + juce::String (bandsOff, 4) + ")");
        setParam (proc, Params::d (0, "eqOn"), 0.f);
        rms (proc, 20);
        const double byp = rms (proc, 100);
        setParam (proc, Params::d (0, "eqOn"), 1.f);
        for (int b = 1; b < 7; ++b) setParam (proc, Params::d (0, ("eq" + juce::String (b + 1) + "Db").toRawUTF8()), 0.f);
        check (cut < dry * 0.4 && std::abs (byp - dry) < dry * 0.15, "TRACK EQ (8 bands) cuts the track, BYP leaves it (" + juce::String (cut, 4) + " / " + juce::String (byp, 4) + " vs " + juce::String (dry, 4) + ")");
        setParam (proc, Params::d (0, "loopVol"), 0.f);
        rms (proc, 20);
        const double quiet = rms (proc, 100);
        setParam (proc, Params::d (0, "loopVol"), 1.f);
        check (quiet < dry * 0.05, "LOOP VOL 0 silences the loop (" + juce::String (quiet, 5) + ")");
        check (Params::launchBeatsFor (6, 0) == 8.0 && Params::launchBeatsFor (7, 1) == 12.0 && Params::launchBeatsFor (1, 0) == 4.0 && Params::launchBeatsFor (5, 0) == 0.25,
               "launch grid: 1/16 .. 4 bars (bars follow the time signature)");
        check ((int) proc.apvts.getParameter ("launchQ")->convertFrom0to1 (proc.apvts.getParameter ("launchQ")->getDefaultValue()) == 1, "launch grid defaults to 1 bar");
        // Cmd+Space: only the open deck plays
        proc.sendCommand (MeltdeckProcessor::CmdType::DeckOnly, 0);
        rms (proc, 5);
        const bool paused = ! proc.getDeck (0).uiPlaying.load() && ! proc.getDeck (0).uiPending.load();
        proc.sendCommand (MeltdeckProcessor::CmdType::DeckOnly, 0);
        rms (proc, 200);
        check (paused && (proc.getDeck (0).uiPlaying.load() || proc.getDeck (0).uiPending.load()), "Cmd+Space: pauses, then starts only the open deck");
        // sampler source = deck 1: the record scope sees the deck
        setParam (proc, "recSource", 4.f);
        rms (proc, 30);
        float pk = 0.f;
        for (auto v : proc.recScope.data) pk = juce::jmax (pk, std::abs (v));
        setParam (proc, "recSource", 0.f);
        check (pk > 0.001f, "sampler: a deck as the record source feeds the live scope (" + juce::String (pk, 3) + ")");
        check (proc.apvts.getParameter (Params::d (0, "kitFx")) != nullptr && proc.apvts.getParameter (Params::d (0, "loopFx")) != nullptr, "FX > LOOP / FX > KIT toggles exist per deck");
    }

    // ---- Filters ----
    {
        setParam (proc, "mgain", 0.4f);   // under the master limiter, so the levels compare the filter alone
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.3);
        const double dry = rms (proc, 100);
        setParam (proc, Params::d (0, "filter"), 0.95f);    // high pass, near the top
        rms (proc, 20);
        const double hp = rms (proc, 100);
        setParam (proc, Params::d (0, "filter"), -0.85f);   // low pass, low
        rms (proc, 20);
        const double lp = rms (proc, 100);
        setParam (proc, Params::d (0, "filter"), 0.f);
        setParam (proc, "mgain", 1.f);
        check (hp < dry * 0.6 && lp < dry * 0.95, "DJ filter: HP / LP cut level (" + juce::String (hp, 4) + " / " + juce::String (lp, 4) + " vs " + juce::String (dry, 4) + ")");
    }

    // ---- Quantised jump keeps phase with the master clock ----
    {
        setParam (proc, Params::d (0, "quant"), 1.f);
        setParam (proc, Params::d (0, "jumpQ"), 4.f);   // 1 bar
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.61);
        rms (proc, 1);
        auto st = proc.getDeck (0).getSampleForGui();
        const double spb = st->sampleRate * 60.0 / proc.apvts.getRawParameterValue (Params::d (0, "sbpm"))->load();
        const double deckBeat = std::fmod ((proc.getDeck (0).uiPos.load() - proc.getDeck (0).gridAnchor.load()) / spb, 4.0);
        const double masterBeat = std::fmod (proc.uiBeat.load() + 512.0 * proc.uiBpm.load() / 60.0 / 44100.0, 4.0);
        double diff = std::abs (deckBeat - masterBeat); diff = juce::jmin (diff, 4.0 - diff);
        check (diff < 0.05, "quantised seek lands in phase (deck " + juce::String (deckBeat, 3) + " vs master " + juce::String (masterBeat, 3) + " beats)");
    }

    // ---- Chop window ----
    {
        setParam (proc, Params::d (0, "chop"), 1.f);
        rms (proc, 50);
        const double cs = proc.getDeck (0).uiChopStart.load(), ce = proc.getDeck (0).uiChopEnd.load();
        check (ce > cs && cs > -1.0, "chop window reported around playhead");
        setParam (proc, Params::d (0, "chop"), 0.f);
    }

    // FX smoke test: every FX RACK device type on MAIN at once (two chains of 8) must stay finite and bounded
    for (auto id : { "repeat", "glitch", "tdist", "keylock" }) setParam (proc, Params::d (0, id), 1.f);
    {
        double worst = 0.0; bool sane = true;
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int q = 0; q < rk::numSlots; ++q) { const int t = pass * rk::numSlots + q; proc.rackSet (0, q, t < rk::numTypes ? t : -1); }
            const double fxr = rms (proc, 150);
            sane = sane && fxr > 0.0005 && fxr < 1.0 && std::isfinite (fxr);
            worst = juce::jmax (worst, fxr);
        }
        check (sane, "all " + juce::String (rk::numTypes) + " FX RACK device types on: output sane (rms up to " + juce::String (worst, 4) + ")");
        proc.rackClear (0);
    }
    for (auto id : { "repeat", "glitch", "tdist", "keylock" }) setParam (proc, Params::d (0, id), 0.f);
    {
        // DISTORT types: each one (TUBE ... CRUSH) changes the sound in its own way; SATURATE and OTT do something and stay sane
        rms (proc, 300);
        const double dry = rms (proc, 60);
        proc.rackSet (0, 0, rk::distort);
        proc.setRackParam (0, 0, "k1", 0.8f);
        juce::StringArray bad;
        double prev = -1.0;
        int distinct = 0;
        for (int t = 0; t < rk::numDistTypes; ++t)
        {
            proc.setRackParam (0, 0, "k3", (t + 0.5f) / rk::numDistTypes);
            rms (proc, 10);
            const double v = rms (proc, 40);
            if (! (std::isfinite (v) && v > 1.0e-4 && v < 1.0)) bad.add (rk::distTypes[t]);
            if (prev < 0.0 || std::abs (v - prev) > prev * 0.02) ++distinct;
            prev = v;
        }
        {
            // LIVE VIEW: the bus on screen keeps its sound before and after each device; DRIVE changes the after
            proc.setRackParam (0, 0, "k3", 0.5f / rk::numDistTypes);
            proc.setRackParam (0, 0, "k1", 1.f);
            proc.rack.scopeBus.store (0);
            proc.rackSet (0, 1, rk::gate);
            rms (proc, 40);
            {
                // a picture of the two rows with their live views
                ui::RackDrawer::Row r1 (proc, 0, 0, rk::distort), r2 (proc, 0, 1, rk::gate);
                juce::Image im (juce::Image::ARGB, 1300, 184, true);
                {
                    juce::Graphics g (im);
                    g.fillAll (juce::Colour (0xff0c1712));
                    for (auto* rw : { &r1, &r2 })
                    {
                        rw->setSize (1300, 92); rw->resized();
                        auto snap = rw->createComponentSnapshot (rw->getLocalBounds(), true, 1.f);
                        g.drawImageAt (snap, 0, rw == &r1 ? 0 : 92);
                    }
                }
                juce::File f (png.getSiblingFile ("rack_liveview.png"));
                f.deleteFile();
                if (auto os = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (im, *os);
            }
            proc.rackSet (0, 1, -1);
            auto& sc = proc.rack.scopes[0];
            double inE = 0.0, diff = 0.0; bool finite = true;
            for (int i = 0; i < rk::Rack::Scope::envN; ++i)
            {
                const float a = sc.inHi[i].load(), b = sc.outHi[i].load();
                finite = finite && std::isfinite (a) && std::isfinite (b);
                inE += std::abs (a); diff += std::abs (b - a);
            }
            double rawDiff = 0.0;
            for (int i = 0; i < rk::Rack::Scope::rawN; ++i) rawDiff += std::abs (sc.rawOut[i].load() - sc.rawIn[i].load());
            proc.rack.scopeBus.store (-1);
            const int w = sc.envW.load();
            rms (proc, 10);
            check (finite && inE > 0.5 && diff > inE * 0.05 && rawDiff > 1.0 && sc.envW.load() == w,
                   "FX live view: the in and out of DISTORT are kept, and they differ (in " + juce::String (inE, 1) + ", change " + juce::String (diff, 1)
                       + "); it stops when the rack is closed");
        }
        proc.rackSet (0, 0, rk::saturate); proc.setRackParam (0, 0, "k1", 0.9f);
        rms (proc, 20);
        const double sat = rms (proc, 60);
        proc.rackSet (0, 0, rk::ott); proc.setRackParam (0, 0, "k1", 1.f); proc.setRackParam (0, 0, "k3", 1.f); proc.setRackParam (0, 0, "k4", 1.f);
        rms (proc, 20);
        const double ott = rms (proc, 60);
        proc.rackClear (0);
        check (bad.isEmpty() && distinct >= 5, "DISTORT: " + juce::String (rk::numDistTypes) + " types, all sane" + (bad.isEmpty() ? juce::String() : " (not: " + bad.joinIntoString (" ") + ")")
               + ", " + juce::String (distinct) + " sound different");
        check (std::isfinite (sat) && sat > dry * 0.4 && sat < dry * 2.2, "SATURATE keeps about the same level (auto gain): " + juce::String (sat / dry, 2) + "x");
        check (std::isfinite (ott) && ott > dry * 0.3 && ott < 1.0, "OTT: up and down squashing stays sane (" + juce::String (ott / dry, 2) + "x)");
    }

    // FX RACK buses: the gate on MAIN, on deck 1's chain, on deck 2's only, and on several at once
    {
        // a GATE device (1/2 beat, pattern 1, full depth) on bus t, switched on / off by its ON key
        for (int t = 0; t < 3; ++t)
        {
            proc.rackSet (t, 7, rk::gate);
            proc.setRackParam (t, 7, "k1", 3.5f / 7.f); proc.setRackParam (t, 7, "k2", 0.f); proc.setRackParam (t, 7, "k3", 1.f);
            proc.setRackParam (t, 7, "on", 0.f);
        }
        auto tgt = [&] (int t, bool on) { proc.setRackParam (t, 7, "on", on ? 1.f : 0.f); };
        tgt (0, true); rms (proc, 700);   // let the previous test's reverb / delay tails die away first
        const double master = silentFraction (proc, 200);
        tgt (0, false); tgt (1, true); rms (proc, 20);
        const double onDeck = silentFraction (proc, 200);
        tgt (1, false); tgt (2, true); rms (proc, 20);
        const double otherDeck = silentFraction (proc, 200);
        tgt (1, true); rms (proc, 20);   // decks 1 and 2 at once
        const double both = silentFraction (proc, 200);
        std::cout << "  silent fraction: master " << master << ", deck 1 " << onDeck << ", deck 2 only " << otherDeck << ", decks 1+2 " << both << "\n";
        check (master > 0.15, "gate targeted at Master gates the mix");
        check (onDeck > 0.15, "gate targeted at deck 1 gates deck 1");
        check (otherDeck < 0.1, "gate targeted at deck 2 leaves deck 1 alone");
        check (both > 0.15, "a unit can target several decks at once");
        {
            // FX M / S: the gate on deck 1 only. A part switched off skips the gate: its level stays as it is ungated
            auto msLevels = [&] (double& mid, double& side)
            {
                juce::AudioBuffer<float> bb (2, 512); juce::MidiBuffer mm; mid = side = 0.0;
                for (int k = 0; k < 1700; ++k)   // ~20 s: the 40 s clip loops, so each pass hears about the same music
                {
                    bb.clear(); proc.processBlock (bb, mm);
                    for (int i = 0; i < 512; ++i) { const double l = bb.getSample (0, i), r = bb.getSample (1, i); mid += (l + r) * (l + r); side += (l - r) * (l - r); }
                }
            };
            double m0, s0, m1, s1, m2, s2;
            tgt (2, false); tgt (1, false); rms (proc, 20);
            msLevels (m0, s0);                                                       // no gate
            tgt (1, true);
            setParam (proc, Params::d (0, "loopFxS"), 0.f); rms (proc, 20);
            msLevels (m1, s1);                                                       // gate on the mid only
            setParam (proc, Params::d (0, "loopFxS"), 1.f); setParam (proc, Params::d (0, "loopFxM"), 0.f); rms (proc, 20);
            msLevels (m2, s2);                                                       // gate on the side only
            setParam (proc, Params::d (0, "loopFxM"), 1.f); rms (proc, 20);
            auto db = [] (double x, double ref) { return 10.0 * std::log10 (juce::jmax (1e-12, x) / juce::jmax (1e-12, ref)); };
            check (db (m1, m0) < -1.0 && std::abs (db (s1, s0)) < 0.6 && std::abs (db (m2, m0)) < 0.6 && db (s2, s0) < -1.0,
                   "FX M / S on the loop: only the switched-on part is gated (mid only: mid " + juce::String (db (m1, m0), 1) + " dB, side "
                   + juce::String (db (s1, s0), 1) + " dB; side only: mid " + juce::String (db (m2, m0), 1) + " dB, side " + juce::String (db (s2, s0), 1) + " dB)");
            check (proc.apvts.getRawParameterValue (Params::d (1, "kitFxM"))->load() > 0.5f && proc.apvts.getRawParameterValue (Params::d (1, "kitFxS"))->load() > 0.5f,
                   "FX M / S are on by default");
            tgt (2, true);
        }
        for (int t = 0; t < 3; ++t) proc.rackSet (t, 7, -1);
        rms (proc, 10);
        check (proc.getDeck (0).uiPeak.load() > 0.001f, "deck level meter reads the playing deck");
    }

    // Hot cues start exactly on their marker (quantize on: on the next beat)
    {
        auto& dk = proc.getDeck (0);
        setParam (proc, Params::d (0, "quant"), 1.f);
        setParam (proc, Params::d (0, "jumpQ"), 4.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueClear, 0, 5);
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.25);
        rms (proc, 4);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, 0, 5);   // empty pad: set marker here
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, 0, 5);
        rms (proc, 2);
        const double marker = dk.cues[5].load();
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.7);
        rms (proc, 40);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, 0, 5);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, 0, 5);
        const double before = dk.uiPos.load();
        double landed = -1.0;
        const double perBlock = 512.0 * 2.0;   // generous: one block at up to 2x speed
        for (int b = 0; b < 200 && landed < 0.0; ++b)
        {
            rms (proc, 1);
            const double pnow = dk.uiPos.load();
            if (std::abs (pnow - before) > perBlock * (b + 2)) landed = pnow;
        }
        std::cout << "  cue marker " << marker << " landed " << landed << " (diff " << (landed - marker) << " samples)\n";
        check (marker > 0.0 && landed >= marker - 1.0 && landed - marker < perBlock, "hot cue (quantized) starts right on its marker");
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);   // stop
        rms (proc, 2);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, 0, 5);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, 0, 5);
        for (int b = 0; b < 100 && ! dk.uiPlaying.load(); ++b) rms (proc, 1);   // grid lock: starts on the next beat
        const double started = dk.uiPos.load();
        check (dk.uiPlaying.load() && started > marker - 8192.0 && started < marker + perBlock,
               "hot cue from stopped starts on the beat from its marker (" + juce::String (started - marker, 0) + " samples)");
    }

    // Glitch modes + telemetry for the Meltdown skin
    {
        auto& dk = proc.getDeck (0);
        setParam (proc, Params::d (0, "glitch"), 1.f);
        setParam (proc, Params::d (0, "glitchAmt"), 1.f);
        setParam (proc, Params::d (0, "glitchMode"), 5.f);   // Dropout
        rms (proc, 30);
        const double drop = silentFraction (proc, 100);
        check (drop > 0.6, "glitch mode Dropout silences the deck (" + juce::String (drop, 2) + ")");
        const int ev0 = dk.uiEventCount.load();
        setParam (proc, Params::d (0, "glitchMode"), 1.f);   // Stutter
        setParam (proc, Params::d (0, "glitchGrid"), 0.125f);
        rms (proc, 60);
        check (dk.uiEventCount.load() > ev0 + 3 && dk.uiOverKind.load() == Deck::okStutter, "stutter glitches fire on the Glitch Rate grid and report to the UI");
        setParam (proc, Params::d (0, "glitchMode"), 3.f);   // Oct up
        rms (proc, 30);
        check (dk.uiSemis.load() > 10.f, "octave-up glitch reports +12 semitones (" + juce::String (dk.uiSemis.load(), 1) + ")");
        setParam (proc, Params::d (0, "glitchMode"), 7.f);   // Mash
        setParam (proc, Params::d (0, "mash"), 1.f);
        rms (proc, 10);
        float maxMash = 0.f;
        for (int b = 0; b < 40; ++b) { rms (proc, 1); maxMash = juce::jmax (maxMash, dk.uiMash.load()); }
        const double mashRms = rms (proc, 60);
        check (maxMash > 0.7f && dk.uiOverKind.load() == Deck::okMash && mashRms > 0.001 && mashRms < 1.0,
               "data mash corrupts the glitch (mash " + juce::String (maxMash, 2) + ", rms " + juce::String (mashRms, 3) + ")");
        check (dk.uiGlitchEnd.load() > dk.uiGlitchStart.load(), "glitch window reported (mirrors chop)");
        setParam (proc, Params::d (0, "mash"), 0.f);
        setParam (proc, Params::d (0, "glitch"), 0.f); setParam (proc, Params::d (0, "glitchMode"), 0.f);
        setParam (proc, Params::d (0, "glitchGrid"), 0.25f); setParam (proc, Params::d (0, "glitchAmt"), 0.6f);
        // the visuals follow the FX RACK: a DISTORT on MAIN, then one on deck 1's chain
        proc.rackSet (0, 0, rk::distort); proc.setRackParam (0, 0, "k1", 1.f);
        rms (proc, 40);
        check (proc.fxImpact[1].load() > 0.2f, "distort impact measured from the FX RACK (" + juce::String (proc.fxImpact[1].load(), 2) + ")");
        proc.rackSet (0, 0, -1);
        proc.rackSet (1, 0, rk::distort); proc.setRackParam (1, 0, "k1", 1.f);
        rms (proc, 40);
        const float deckImp = proc.deckFxImpact[0][1].load();
        proc.rackSet (1, 0, -1);
        rms (proc, 200);
        check (deckImp > 0.2f, "a DISTORT on deck 1's chain drives deck 1's plate visuals (" + juce::String (deckImp, 2) + ")");
        check (proc.fxImpact[1].load() < 0.05f, "impact falls back when the effect is out");
    }

    // Stutter: holds a grid slice, rolls faster, reports to the UI
    {
        auto& dk = proc.getDeck (0);
        setParam (proc, Params::d (0, "stutRate"), 0.25f);
        setParam (proc, Params::d (0, "stutRoll"), 0.f);
        setParam (proc, Params::d (0, "stutter"), 1.f);
        rms (proc, 4);
        double lo = 1e18, hi = -1e18;
        for (int b = 0; b < 60; ++b) { rms (proc, 1); lo = juce::jmin (lo, dk.uiPos.load()); hi = juce::jmax (hi, dk.uiPos.load()); }
        auto st = dk.getSampleForGui();
        const double slice = 0.25 * st->sampleRate * 60.0 / proc.apvts.getRawParameterValue (Params::d (0, "sbpm"))->load();
        check (dk.uiStutter.load() && hi - lo < slice * 1.6, "stutter repeats one slice (" + juce::String ((hi - lo) / slice, 2) + " slices of travel)");
        setParam (proc, Params::d (0, "stutter"), 0.f);
        rms (proc, 4);
        check (! dk.uiStutter.load(), "stutter lets go");
    }

    // Step sequencer: Glitch lane with one step of 16 (Dropout) silences ~1/16 of the time; Rev lane reverses
    {
        auto& dk = proc.getDeck (0);
        dk.clearSeq (true, true);
        setParam (proc, Params::d (0, "seq"), 1.f);
        setParam (proc, Params::d (0, "seqRate"), 1.f);           // 1/16 notes
        setParam (proc, Params::d (0, "glitchMode"), 5.f);        // Dropout
        setParam (proc, Params::d (0, "glitchGrid"), 0.25f);
        setMask (dk, Params::laneGlitch, 0x0101);              // steps 1 and 9
        rms (proc, 40);
        const double frac = silentFraction (proc, 600);
        check (frac > 0.06 && frac < 0.2, "sequencer glitch lane fires only on lit steps (silent " + juce::String (frac, 3) + ", expect ~0.125)");
        setMask (dk, Params::laneGlitch, 0);
        setMask (dk, Params::laneRev, 0xffff);
        rms (proc, 10);
        check (dk.uiSpeed.load() < 0.f || dk.uiPlaying.load() == false, "sequencer rev lane plays backwards");
        setMask (dk, Params::laneRev, 0);
        check (dk.uiSeqStep.load() >= 0 && dk.uiSeqStep.load() < 16, "sequencer reports its playing step");
        setParam (proc, Params::d (0, "seq"), 0.f);
        setParam (proc, Params::d (0, "glitchMode"), 0.f);
        rms (proc, 4);
    }

    // Grid lock: knock deck 1 off the beat with quantize off, switch quantize on, it snaps back on the master beat
    {
        auto& dk = proc.getDeck (0);
        if (! dk.uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        setParam (proc, Params::d (0, "sync"), 1.f);
        setParam (proc, Params::d (0, "quant"), 0.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.4137);
        rms (proc, 6);
        setParam (proc, Params::d (0, "quant"), 1.f);
        rms (proc, 60);
        const float e = dk.getPhaseError();
        check (std::abs (e) < 0.02f, "grid lock holds a synced deck on the master beat (error " + juce::String (e, 4) + " beats)");
    }

    // Keylock: a 440 Hz tone with sample BPM 100 played at master 125 stays at 440 Hz; without keylock it rises to 550
    {
        for (int dd = 0; dd < 4; ++dd) if (proc.getDeck (dd).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, dd);
        rms (proc, 4);
        auto tone = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("meltdeck_tone440.wav");
        {
            juce::AudioBuffer<float> b (2, 44100 * 8);
            for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 44100.0); b.setSample (0, i, v); b.setSample (1, i, v); }
            tone.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (tone), 44100.0, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        check (proc.loadFile (1, tone), "load test tone");
        setParam (proc, Params::d (1, "sbpm"), 100.f);
        setParam (proc, Params::d (1, "sync"), 1.f);
        setParam (proc, Params::d (1, "wrap"), 1.f);
        setParam (proc, "hostSync", 0.f);
        setParam (proc, "bpm", 125.f);
        auto freqOf = [&]
        {
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            int crossings = 0; float prev = 0.f; long n = 0;
            for (int b = 0; b < 120; ++b)
            {
                buf.clear(); proc.processBlock (buf, midi);
                for (int i = 0; i < 512; ++i, ++n) { const float v = buf.getSample (0, i); if (prev <= 0.f && v > 0.f) ++crossings; prev = v; }
            }
            return crossings / (n / 44100.0);
        };
        setParam (proc, Params::d (1, "keylock"), 1.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
        rms (proc, 30);
        const double fk = freqOf();
        setParam (proc, Params::d (1, "keylock"), 0.f);
        rms (proc, 20);
        const double fv = freqOf();
        std::cout << "  keylock on " << fk << " Hz, off " << fv << " Hz\n";
        check (std::abs (fk - 440.0) < 6.0, "keylock keeps pitch at tempo x1.25 (" + juce::String (fk, 1) + " Hz)");
        check (std::abs (fv - 550.0) < 8.0, "without keylock the pitch follows the tempo (" + juce::String (fv, 1) + " Hz)");
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
        setParam (proc, Params::d (1, "keylock"), 1.f);
        setParam (proc, "bpm", 120.f);
        proc.unloadDeck (1);
        tone.deleteFile();
        if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        rms (proc, 4);
    }

    // Beat tracking: synthetic drum patterns at off-grid tempos, starting mid-bar; plus loops staying in time
    {
        for (int dd = 0; dd < 4; ++dd) if (proc.getDeck (dd).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, dd);
        auto makeBeat = [] (double bpm, double offsetSec, const juce::File& f)
        {
            const double sr = 44100.0, period = 60.0 / bpm * sr;
            juce::AudioBuffer<float> b (2, (int) (sr * 40));
            b.clear();
            juce::Random rr (3);
            // first hit is beat 4 of a bar (snare), so the first downbeat is one beat later
            for (int k = 0; ; ++k)
            {
                const int at = (int) std::round (offsetSec * sr + k * period * 0.5);
                if (at >= b.getNumSamples()) break;
                const int beatInBar = ((k / 2) + 3) % 4;   // 0 = downbeat
                const bool onBeat = (k % 2) == 0;
                for (int i = 0; i < 9000 && at + i < b.getNumSamples(); ++i)
                {
                    float v = 0.f;
                    if (onBeat && beatInBar == 0) v += 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / sr) * std::exp (-i / 3500.f);
                    if (onBeat && beatInBar == 2) v += 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * i / sr) * std::exp (-i / 2500.f);
                    if (onBeat && (beatInBar == 1 || beatInBar == 3)) v += (rr.nextFloat() * 2.f - 1.f) * 0.5f * std::exp (-i / 2000.f);
                    v += (rr.nextFloat() * 2.f - 1.f) * 0.12f * std::exp (-i / 400.f);   // hats on every 1/8
                    b.addSample (0, at + i, v); b.addSample (1, at + i, v);
                }
            }
            f.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), sr, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            return offsetSec * sr + period;   // first downbeat
        };
        auto bf = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("meltdeck_beat.wav");
        for (double bpm : { 123.4, 96.0, 141.2 })
        {
            const double down = makeBeat (bpm, 0.37, bf);
            proc.loadFile (2, bf);
            const double got = proc.apvts.getRawParameterValue (Params::d (2, "sbpm"))->load();
            const double bar = 4.0 * 60.0 / bpm * 44100.0;
            double da = std::fmod (proc.getDeck (2).gridAnchor.load() - down, bar);
            if (da > bar * 0.5) da -= bar;
            if (da < -bar * 0.5) da += bar;
            check (std::abs (got - bpm) < 0.03, "beat tracking finds " + juce::String (bpm, 1) + " BPM (" + juce::String (got, 3) + ")");
            check (std::abs (da) < 0.012 * 44100.0, "grid lands on the downbeat at " + juce::String (bpm, 1) + " BPM (" + juce::String (da / 44.1, 1) + " ms off)");
        }

        // a DRIFTING track (118 -> 124 BPM over 40 s, like a live drummer): the beat map follows every beat,
        // and synced playback puts each real beat on the master beat
        {
            const double sr = 44100.0;
            std::vector<double> truth;
            for (double p = 0.41 * sr; p < sr * 40; p += 60.0 / (118.0 + 6.0 * p / (sr * 40)) * sr) truth.push_back (p);
            juce::AudioBuffer<float> b (2, (int) (sr * 40)); b.clear();
            juce::Random rr (5);
            for (size_t k = 0; k < truth.size(); ++k)
            {
                const int at = (int) std::round (truth[k]);
                for (int i = 0; i < 6000 && at + i < b.getNumSamples(); ++i)
                {
                    float v = (rr.nextFloat() * 2.f - 1.f) * 0.6f * std::exp (-i / 300.f);
                    if (k % 4 == 1) v += 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / sr) * std::exp (-i / 3000.f);
                    b.addSample (0, at + i, v); b.addSample (1, at + i, v);
                }
            }
            bf.deleteFile();
            { juce::WavAudioFormat wav;
              std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (bf), sr, 2, 24, {}, 0));
              w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
            proc.loadFile (2, bf);
            auto& dd = proc.getDeck (2);
            auto sd = dd.getSampleForGui();
            check (! sd->beatMap.empty() && dd.beatMapActive(), "drifting track gets a beat map (" + juce::String ((int) sd->beatMap.size()) + " beats)");
            double worst = 0.0, sum = 0.0; int n = 0;
            for (size_t k = 4; k + 4 < truth.size(); ++k)
            {
                const double gb = dd.gridPosAt (std::round (dd.gridBeatAt (truth[k])));
                worst = juce::jmax (worst, std::abs (gb - truth[k])); sum += std::abs (gb - truth[k]); ++n;
            }
            check (worst < 0.004 * sr, "beat map sits on every beat of a drifting track (mean " + juce::String (sum / n / sr * 1000.0, 2) + " ms, worst " + juce::String (worst / sr * 1000.0, 2) + " ms)");
            // play it synced at master 120: where do the hits come out, relative to the master beat?
            setParam (proc, "bpm", 120.f);
            setParam (proc, Params::d (2, "keylock"), 0.f);
            setParam (proc, Params::d (2, "quant"), 1.f);
            setParam (proc, Params::d (2, "sync"), 1.f);
            proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 2);
            rms (proc, 60);
            juce::AudioBuffer<float> ob (2, 512); juce::MidiBuffer mb;
            std::vector<double> offs;
            float prevAbs = 0.f; int quiet = 0; long sampleN = 0, lastHitN = -100000;
            for (int blk = 0; blk < 1500; ++blk)
            {
                ob.clear(); proc.processBlock (ob, mb);
                const double beatAt0 = proc.uiBeat.load();
                for (int i = 0; i < 512; ++i)
                {
                    const float a = std::abs (ob.getSample (0, i));
                    ++sampleN;
                    if (a > 0.1f && sampleN - lastHitN > 8000)   // a new hit (beats are ~22000 samples apart)
                    {
                        // walk back to where the burst starts rising (it opens below the threshold)
                        lastHitN = sampleN;
                        double ph = beatAt0 + i / 22050.0;
                        ph -= std::round (ph);
                        offs.push_back (ph * 500.0);   // beats -> ms at 120 BPM
                    }
                    juce::ignoreUnused (quiet);
                    prevAbs = a;
                }
            }
            juce::ignoreUnused (prevAbs);
            double mx = 0.0, mean = 0.0;
            for (auto o : offs) { mx = juce::jmax (mx, std::abs (o)); mean += std::abs (o); }
            mean /= (double) std::max<size_t> (1, offs.size());
            check (offs.size() > 20 && mean < 4.0 && mx < 10.0, "drifting track plays every beat on the master beat (" + juce::String ((int) offs.size()) + " hits, mean "
                   + juce::String (mean, 2) + " ms, worst " + juce::String (mx, 2) + " ms)");
            // a 1-bar loop is exactly 4 of the TRACK's beats (cuts on the music)
            setParam (proc, Params::d (2, "loopLen"), 4.f);
            setParam (proc, Params::d (2, "loop"), 1.f);
            rms (proc, 4);
            const double ls = dd.uiLoopStart.load(), ll = dd.uiLoopLen.load();
            const double b0 = std::round (dd.gridBeatAt (ls));
            const double trueLen = dd.gridPosAt (b0 + 4) - dd.gridPosAt (b0);
            size_t ki = 0; for (size_t k = 0; k < truth.size(); ++k) if (std::abs (truth[k] - ls) < std::abs (truth[ki] - ls)) ki = k;
            check (std::abs (ls - truth[ki]) < 0.004 * sr && ki + 4 < truth.size() && std::abs (ls + ll - truth[ki + 4]) < 0.004 * sr,
                   "1-bar loop starts and ends on the track's real beats (" + juce::String ((ls - truth[ki]) / 44.1, 2) + " / "
                   + juce::String ((ls + ll - truth[ki + 4]) / 44.1, 2) + " ms)");
            juce::ignoreUnused (trueLen);
            setParam (proc, Params::d (2, "loop"), 0.f);
            proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 2);
            rms (proc, 2);                       // let the stop land before the next test
            makeBeat (141.2, 0.37, bf);          // back to the steady 141.2 BPM track
            proc.loadFile (2, bf);
        }

        // loops of any length stay locked to the master clock (dotted 1/8 = 0.75 beat, at a different tempo)
        setParam (proc, "bpm", 120.f);
        setParam (proc, Params::d (2, "keylock"), 0.f);
        setParam (proc, Params::d (2, "quant"), 1.f);
        setParam (proc, Params::d (2, "wrap"), 1.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 2);
        rms (proc, 40);
        setParam (proc, Params::d (2, "loopLen"), 0.75f);
        setParam (proc, Params::d (2, "loop"), 1.f);
        rms (proc, 4);
        auto& dk = proc.getDeck (2);
        const double spb = 44100.0 * 60.0 / proc.apvts.getRawParameterValue (Params::d (2, "sbpm"))->load();
        double minD = 1e9, maxD = -1e9;
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        for (int b = 0; b < 200; ++b)
        {
            buf.clear(); proc.processBlock (buf, midi);
            const double into = (dk.uiPos.load() - dk.uiLoopStart.load()) / spb;   // beats into the loop
            const double mb = proc.uiBeat.load() + 512.0 / 22050.0;                // master beat at block end
            double dph = std::fmod (into - mb, 0.75); if (dph < 0) dph += 0.75;
            if (b > 0 && dph - minD > 0.375) dph -= 0.75;
            if (b > 0 && maxD - dph > 0.375) dph += 0.75;
            minD = juce::jmin (minD, dph); maxD = juce::jmax (maxD, dph);
            if (b % 10 == 0 && std::getenv ("MD_DEBUG")) std::cout << "    blk " << b << " into " << into << " mb " << mb << " dph " << dph << " pos " << dk.uiPos.load() << " ls " << dk.uiLoopStart.load() << " ll " << dk.uiLoopLen.load() << " err " << dk.getPhaseError() << " playing " << dk.uiPlaying.load() << "\n";
        }
        check (maxD - minD < 0.02, "a 3/16 loop stays locked to the master beat over 200 blocks (drift " + juce::String (maxD - minD, 4) + " beats)");
        setParam (proc, Params::d (2, "loop"), 0.f);
        setParam (proc, Params::d (2, "keylock"), 1.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 2);
        proc.unloadDeck (2);
        bf.deleteFile();
        if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        rms (proc, 4);
    }

    // Finger drumming: slices, hits with length / gate / velocity, zero added latency, MIDI and laptop keys
    {
        for (int dd = 0; dd < 4; ++dd) if (proc.getDeck (dd).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, dd);
        rms (proc, 700);   // let FX tails die away
        // a "drum loop": a hit every 1/8 note at 120 BPM (noise burst) over a steady 220 Hz tone
        auto loopFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("meltdeck_hits.wav");
        {
            juce::AudioBuffer<float> b (2, 44100 * 4);
            juce::Random rr (7);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const int ph = i % 11025;
                float v = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / 44100.0);
                if (i >= 2205) v += (rr.nextFloat() * 2.f - 1.f) * 0.7f * std::exp (-ph / 1500.f);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            loopFile.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (loopFile), 44100.0, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        const int dk = 2;
        check (proc.loadFile (dk, loopFile), "load drum loop");
        auto& d = proc.getDeck (dk);
        auto sd = d.getSampleForGui();
        int good = 0;
        for (auto o : sd->onsets)
            for (int k = 1; k < 16; ++k) if (std::abs (o - k * 11025.0) < 0.006 * 44100.0) { ++good; break; }
        check (good >= 14 && (int) sd->onsets.size() <= 17, "transients found on the hits (" + juce::String (good) + " of 15, " + juce::String ((int) sd->onsets.size()) + " onsets)");

        setParam (proc, Params::d (dk, "sbpm"), 120.f);
        d.gridAnchor.store (0.0);
        setParam (proc, "bpm", 120.f);
        setParam (proc, Params::d (dk, "keylock"), 1.f);
        setParam (proc, Params::d (dk, "pads"), 1.f);
        setParam (proc, Params::d (dk, "sliceMode"), 0.f);     // Grid
        setParam (proc, Params::d (dk, "sliceGrid"), 0.5f);    // 1/8
        setParam (proc, Params::d (dk, "sliceRange"), 8.f);    // 2 bars -> 16 slices
        setParam (proc, Params::d (dk, "hitQ"), 0.f);
        rms (proc, 2);
        std::vector<double> sl; d.getSlicesForGui (sl);
        check (sl.size() == 16 && std::abs (sl[3] - 3 * 11025.0) < 2.0, "grid slices are 1/8 notes from the start (slice 4 at " + juce::String (sl.size() > 3 ? sl[3] : -1.0, 0) + ")");

        // play a hit and measure when the sound starts and how long it lasts
        auto capture = [&] (int blocks, std::function<void (int, juce::MidiBuffer&)> perBlock)
        {
            std::vector<float> outv;
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                if (perBlock) perBlock (b, midi);
                buf.clear(); proc.processBlock (buf, midi);
                for (int i = 0; i < 512; ++i) outv.push_back (std::abs (buf.getSample (0, i)));
            }
            return outv;
        };
        auto firstLoud = [] (const std::vector<float>& v, float th) { for (size_t i = 0; i < v.size(); ++i) if (v[i] > th) return (int) i; return -1; };
        auto lastLoud  = [] (const std::vector<float>& v, float th) { for (size_t i = v.size(); i-- > 0;) if (v[i] > th) return (int) i; return -1; };

        setParam (proc, Params::d (dk, "hitLen"), 2.f);   // 1/16 = 0.125 s
        auto v1 = capture (40, [&] (int b, juce::MidiBuffer&) { if (b == 0) proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 2); });
        const int start = firstLoud (v1, 0.02f), end = lastLoud (v1, 0.01f);
        check (start >= 0 && start < 128, "pad hit sounds at once, keylock on (" + juce::String (start) + " samples)");
        check (end - start > 5000 && end - start < 5900, "Length 1/16 plays 0.125 s (" + juce::String ((end - start) / 44.1, 1) + " ms)");
        check (! d.uiPlaying.load(), "a one-shot hit leaves a stopped deck stopped");
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 2);

        // Gate: sound stops when the pad is released
        setParam (proc, Params::d (dk, "hitMode"), 1.f);
        setParam (proc, Params::d (dk, "hitLen"), 7.f);   // 2 bars max
        auto v2 = capture (60, [&] (int b, juce::MidiBuffer&)
        {
            if (b == 0) proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 1);
            if (b == 10) proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 1);
        });
        const int gEnd = lastLoud (v2, 0.01f);
        check (gEnd > 4800 && gEnd < 5120 + 600, "Gate hit stops on release (" + juce::String (gEnd / 44.1, 1) + " ms)");
        setParam (proc, Params::d (dk, "hitMode"), 0.f);
        setParam (proc, Params::d (dk, "hitLen"), 0.f);   // To Next

        // To Next: plays exactly one slice (1/8 = 0.25 s)
        auto v3 = capture (60, [&] (int b, juce::MidiBuffer&) { if (b == 0) proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 5); });
        const int tn = lastLoud (v3, 0.01f) - firstLoud (v3, 0.02f);
        check (tn > 10500 && tn < 11300, "Length To Next plays one slice (" + juce::String (tn / 44.1, 1) + " ms)");
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 5);

        // MIDI velocity (channel 4 = deck 3)
        auto peakOf = [] (const std::vector<float>& v) { float m = 0.f; for (auto x : v) m = juce::jmax (m, x); return m; };
        const float soft = peakOf (capture (30, [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::noteOn (4, 36 + 3, (juce::uint8) 25), 0); }));
        const float hard = peakOf (capture (30, [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::noteOn (4, 36 + 3, (juce::uint8) 127), 0); }));
        check (soft > 0.01f && soft < hard * 0.5f, "MIDI hits follow velocity (" + juce::String (soft, 3) + " vs " + juce::String (hard, 3) + ")");

        // Mono chokes, Poly layers
        auto hitsTwice = [&] { return capture (30, [&] (int b, juce::MidiBuffer& m)
        { if (b == 0) m.addEvent (juce::MidiMessage::noteOn (4, 36, 1.f), 0); if (b == 2) m.addEvent (juce::MidiMessage::noteOn (4, 36 + 4, 1.f), 0); }); };
        setParam (proc, Params::d (dk, "hitVoices"), 1.f);
        const auto poly = hitsTwice();
        setParam (proc, Params::d (dk, "hitVoices"), 0.f);
        const auto mono = hitsTwice();
        check (lastLoud (mono, 0.01f) < lastLoud (poly, 0.01f) + 1 && peakOf (poly) > peakOf (mono) * 0.9f, "Mono chokes the previous hit, Poly lets it ring");

        // Laptop keys: key 0 (Z) plays slice 1 of the left-key deck; MIDI-learnable as channel 16
        setParam (proc, "keysLeft", (float) dk);
        auto vk = capture (20, [&] (int b, juce::MidiBuffer&) { if (b == 0) proc.sendKey (0, true); if (b == 5) proc.sendKey (0, false); });
        check (firstLoud (vk, 0.02f) >= 0 && firstLoud (vk, 0.02f) < 128 && d.uiHitSlice.load() == 0, "laptop key Z plays slice 1 on the chosen deck");

        // Hit quantize: waits for the next 1/16
        setParam (proc, Params::d (dk, "hitQ"), 3.f);   // 1/16
        rms (proc, 3);
        auto vq = capture (30, [&] (int b, juce::MidiBuffer&) { if (b == 0) proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 0); });
        const double beatAtStart = proc.uiBeat.load() - 29 * 512 / 22050.0;   // uiBeat = start of the last block   // 120 BPM: 2 beats per second
        const int qStart = firstLoud (vq, 0.02f);
        const double hitBeat = beatAtStart + qStart / 22050.0;
        const double off = std::abs (hitBeat * 4.0 - std::round (hitBeat * 4.0));
        check (qStart >= 0 && off < 0.03, "Hit Quant 1/16 lands the hit on the grid (" + juce::String (off, 3) + " of a step off)");
        setParam (proc, Params::d (dk, "hitQ"), 0.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 0);

        // Slip: a hit on a playing, grid-locked deck mutes it briefly; the deck stays on the beat
        setParam (proc, Params::d (dk, "sync"), 1.f);
        setParam (proc, Params::d (dk, "quant"), 1.f);
        setParam (proc, Params::d (dk, "wrap"), 1.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, dk);
        rms (proc, 40);
        setParam (proc, Params::d (dk, "hitLen"), 4.f);   // 1/4
        proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 7);
        rms (proc, 60);
        check (d.uiPlaying.load() && std::abs (d.getPhaseError()) < 0.02f, "after a hit the playing deck is still on the beat (slip, error " + juce::String (d.getPhaseError(), 4) + ")");
        proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 7);
        rms (proc, 10);

        // ---- Slice sequencer: each step plays a slice, on the master beat; the track itself goes quiet ----
        {
            // hit onsets in the output, as beat-phase offsets (ms at 120 BPM) and absolute beats
            auto hitsIn = [&] (int blocks, std::vector<double>& offs, std::vector<double>& beats, std::function<void (int)> perBlock = {})
            {
                juce::AudioBuffer<float> ob (2, 512); juce::MidiBuffer mb;
                long n = 0, last = -100000;
                for (int blk = 0; blk < blocks; ++blk)
                {
                    if (perBlock) perBlock (blk);
                    ob.clear(); proc.processBlock (ob, mb);
                    const double b0 = proc.uiBeat.load();
                    for (int i = 0; i < 512; ++i, ++n)
                        if (std::abs (ob.getSample (0, i)) > 0.3f && n - last > 4000)
                        {
                            last = n;
                            const double bt = b0 + i / 22050.0;
                            beats.push_back (bt);
                            offs.push_back ((bt - std::round (bt)) * 500.0);
                        }
                }
            };
            d.clearSeq (true, true);
            setParam (proc, Params::d (dk, "hitLen"), 2.f);       // 1/16
            setParam (proc, Params::d (dk, "seqRate"), 1.f);      // 1/16 steps
            setParam (proc, Params::d (dk, "seqLen"), 0.f);       // 1 bar
            setParam (proc, Params::d (dk, "seqTrack"), 0.f);
            for (int st : { 0, 4, 8, 12 }) d.seqSlice[st].store (3);   // slice 3 on every beat
            setParam (proc, Params::d (dk, "seq"), 1.f);
            rms (proc, 20);
            std::vector<double> offs, beats;
            hitsIn (345, offs, beats);   // 4 s = 8 beats
            double worst = 0.0; for (auto o : offs) worst = juce::jmax (worst, std::abs (o));
            check (offs.size() >= 7 && offs.size() <= 9 && worst < 3.0, "slice steps play on every master beat (" + juce::String ((int) offs.size()) + " hits, worst "
                   + juce::String (worst, 2) + " ms)");
            // between hits the track is silent (the 220 Hz tone under the hits is gone)
            juce::AudioBuffer<float> ob (2, 512); juce::MidiBuffer mb;
            float between = 0.f;
            for (int blk = 0; blk < 120; ++blk)
            {
                ob.clear(); proc.processBlock (ob, mb);
                const double b0 = proc.uiBeat.load();
                for (int i = 0; i < 512; ++i)
                {
                    const double ph = b0 + i / 22050.0 - std::floor (b0 + i / 22050.0);
                    if (ph > 0.4 && ph < 0.9) between = juce::jmax (between, std::abs (ob.getSample (0, i)));
                }
            }
            check (between < 0.02f, "a slice pattern replaces the track (level between hits " + juce::String (between, 4) + ")");
            setParam (proc, Params::d (dk, "seqTrack"), 1.f);
            rms (proc, 20);
            between = 0.f;
            for (int blk = 0; blk < 60; ++blk)
            {
                ob.clear(); proc.processBlock (ob, mb);
                const double b0 = proc.uiBeat.load();
                for (int i = 0; i < 512; ++i)
                {
                    const double ph = b0 + i / 22050.0 - std::floor (b0 + i / 22050.0);
                    if (ph > 0.6 && ph < 0.9) between = juce::jmax (between, std::abs (ob.getSample (0, i)));
                }
            }
            check (between > 0.1f, "Track Under Slices keeps the track playing (" + juce::String (between, 3) + ")");
            setParam (proc, Params::d (dk, "seqTrack"), 0.f);

            // 2-bar pattern with only the first step of bar 2 lit: one hit every 8 beats
            d.clearSeq (true, true);
            setParam (proc, Params::d (dk, "seqLen"), 1.f);       // 2 bars = 32 steps
            check (d.seqSteps() == 32, "2 bars of 1/16 = 32 steps (" + juce::String (d.seqSteps()) + ")");
            d.seqSlice[16].store (3);
            rms (proc, 10);
            offs.clear(); beats.clear();
            hitsIn (1380, offs, beats);   // 16 s = 32 beats = 4 patterns
            bool spaced = beats.size() >= 3;
            for (size_t k = 1; k < beats.size(); ++k) spaced = spaced && std::abs (beats[k] - beats[k - 1] - 8.0) < 0.01;
            check (beats.size() >= 3 && beats.size() <= 5 && spaced, "a 2-bar pattern repeats every 2 bars (" + juce::String ((int) beats.size()) + " hits)");

            // 32 bars of 1/32 steps fit
            setParam (proc, Params::d (dk, "seqLen"), 5.f);
            setParam (proc, Params::d (dk, "seqRate"), 0.f);
            check (d.seqSteps() == Params::maxSeqSteps, "32 bars of 1/32 = " + juce::String (Params::maxSeqSteps) + " steps");
            setParam (proc, Params::d (dk, "seqRate"), 1.f);
            setParam (proc, Params::d (dk, "seqLen"), 0.f);

            // Rec pads: a pad hit while the deck plays is written into the nearest step and plays from there
            d.clearSeq (true, true);
            setParam (proc, Params::d (dk, "seqRec"), 1.f);
            rms (proc, 10);
            double hitAt = 0.0;
            offs.clear(); beats.clear();
            hitsIn (30, offs, beats, [&] (int blk) { if (blk == 3) { hitAt = proc.uiBeat.load() + 512 / 22050.0; proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 5); } });
            proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 5);
            int recStep = -1;
            for (int st = 0; st < 16; ++st) if (d.seqSlice[st].load() == 6) recStep = st;
            check (recStep >= 0, "Rec pads writes the hit into a step (step " + juce::String (recStep + 1) + ")");
            setParam (proc, Params::d (dk, "seqRec"), 0.f);
            offs.clear(); beats.clear();
            hitsIn (190, offs, beats);   // > 1 bar
            // it comes back a whole number of bars later, at the 1/16 nearest where it was played
            const double back = beats.empty() ? -1.0 : std::fmod (beats[0] - std::round (hitAt * 4.0) / 4.0, 4.0);
            check (! beats.empty() && (std::abs (back) < 0.01 || std::abs (back - 4.0) < 0.01),
                   "the recorded step plays on the next pass, on the 1/16 where it was hit (" + juce::String (back, 3) + " beats)");
            setParam (proc, Params::d (dk, "seq"), 0.f);
            d.clearSeq (true, true);
            rms (proc, 10);
        }

        // ---- Mute / solo ----
        {
            auto level = [&] { juce::AudioBuffer<float> ob (2, 512); juce::MidiBuffer mb; float m = 0.f;
                               for (int k = 0; k < 20; ++k) { ob.clear(); proc.processBlock (ob, mb); m = juce::jmax (m, ob.getMagnitude (0, 0, 512)); } return m; };
            const float on = level();
            setParam (proc, Params::d (dk, "mute"), 1.f);
            rms (proc, 2);
            const float muted = level();
            setParam (proc, Params::d (dk, "mute"), 0.f);
            setParam (proc, Params::d (0, "solo"), 1.f);
            rms (proc, 2);
            const float soloOther = level();
            setParam (proc, Params::d (dk, "solo"), 1.f);
            rms (proc, 2);
            const float soloBoth = level();
            setParam (proc, Params::d (0, "solo"), 0.f); setParam (proc, Params::d (dk, "solo"), 0.f);
            check (on > 0.1f && muted < 0.001f && soloOther < 0.001f && soloBoth > 0.1f, "mute silences a deck, solo silences the others ("
                   + juce::String (on, 3) + " / " + juce::String (muted, 4) + " / " + juce::String (soloOther, 4) + " / " + juce::String (soloBoth, 3) + ")");
        }

        // ---- Loop scrub: slide a running loop by one beat; it stays the same length and on the master beat ----
        {
            setParam (proc, Params::d (dk, "loopLen"), 4.f);
            setParam (proc, Params::d (dk, "loop"), 1.f);
            rms (proc, 20);
            const double ls0 = d.uiLoopStart.load(), ll0 = d.uiLoopLen.load();
            proc.sendCommand (MeltdeckProcessor::CmdType::MoveLoop, dk, 0, ls0 > 30000.0 ? -1.0 : 1.0);
            rms (proc, 40);
            const double moved = (d.uiLoopStart.load() - ls0) / 22050.0;
            check (std::abs (std::abs (moved) - 1.0) < 0.01 && std::abs (d.uiLoopLen.load() - ll0) < 2.0 && std::abs (d.getPhaseError()) < 0.02f,
                   "dragging the loop moves it by one beat, same length, still on the beat (" + juce::String (moved, 3) + " beats, err " + juce::String (d.getPhaseError(), 4) + ")");
            setParam (proc, Params::d (dk, "loop"), 0.f);
        }

        // ---- Take: master + an armed deck, each its own file, same length ----
        {
            setParam (proc, "recQuant", 0.f);
            setParam (proc, "recFormat", 0.f);
            setParam (proc, "takeMaster", 1.f);
            setParam (proc, Params::d (dk, "arm"), 1.f);
            proc.lastTakeFolder = juce::File();
            setParam (proc, "take", 1.f);
            rms (proc, 172);   // 2 s
            setParam (proc, "take", 0.f);
            for (int k = 0; k < 400 && (proc.uiTakeState.load() != 0 || proc.lastTakeFolder == juce::File()); ++k) { rms (proc, 2); pump (20); }
            auto folder = proc.lastTakeFolder;
            auto mf = folder.getChildFile ("Master.wav"), df = folder.getChildFile ("Deck " + juce::String (dk + 1) + ".wav");
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> mr (fm.createReaderFor (mf)), dr (fm.createReaderFor (df));
            const bool both = mr != nullptr && dr != nullptr;
            float dl = 0.f;
            if (both) { juce::AudioBuffer<float> b (2, (int) dr->lengthInSamples); dr->read (&b, 0, b.getNumSamples(), 0, true, true); dl = b.getMagnitude (0, 0, b.getNumSamples()); }
            check (both && mr->lengthInSamples == dr->lengthInSamples && std::abs (mr->lengthInSamples - 88064) < 2048 && dl > 0.1f && proc.lastTakeFiles.size() == 2,
                   "a take writes Master.wav + the armed deck, sample-aligned (" + juce::String (both ? (int) mr->lengthInSamples : -1) + " / "
                   + juce::String (both ? (int) dr->lengthInSamples : -1) + " samples, " + juce::String (proc.lastTakeFiles.size()) + " files)");
            mr.reset(); dr.reset();
            folder.deleteRecursively();
            setParam (proc, Params::d (dk, "arm"), 0.f);
        }

        // ---- Time stretch: 1/2x plays the deck at half speed, still on the beat ----
        {
            setParam (proc, Params::d (dk, "stretch"), 1.f);   // 1/2x
            rms (proc, 80);
            const double p0 = d.uiPos.load();
            rms (proc, 86);   // 1 s
            double moved = d.uiPos.load() - p0; if (moved < 0) moved += d.getSampleForGui()->length();
            check (std::abs (moved / 22050.0 - 1.0) < 0.05 && std::abs (d.getPhaseError()) < 0.03f,
                   "stretch 1/2x plays at half speed, still grid-locked (" + juce::String (moved / 44100.0, 3) + " s of audio per s, err " + juce::String (d.getPhaseError(), 4) + ")");
            setParam (proc, Params::d (dk, "stretch"), 3.f);
            rms (proc, 20);
        }

        // ---- Slices: Range / Space ----
        {
            setParam (proc, Params::d (dk, "sliceMode"), 0.f);
            setParam (proc, Params::d (dk, "sliceRange"), 4.f);
            setParam (proc, Params::d (dk, "sliceGrid"), 0.5f);
            std::vector<double> gs; d.getSlicesForGui (gs);
            check (gs.size() == 8 && d.sliceCount() == 8, "Grid slices = Range / Space (1 bar / 1/8 = " + juce::String ((int) gs.size()) + ")");
            setParam (proc, Params::d (dk, "sliceMode"), 1.f);
            setParam (proc, Params::d (dk, "sliceGrid"), 1.f);   // transients at least a beat apart
            std::vector<double> ts; d.getSlicesForGui (ts);
            bool apart = ts.size() >= 2;
            for (size_t k = 1; k < ts.size(); ++k) apart = apart && ts[k] - ts[k - 1] >= 22050.0 - 2.0;
            check (apart && ts.size() <= 4, "transient slices stay Space apart within Range (" + juce::String ((int) ts.size()) + " in 1 bar, 1 beat apart)");
            setParam (proc, Params::d (dk, "sliceMode"), 0.f);
            setParam (proc, Params::d (dk, "sliceRange"), 8.f);
            setParam (proc, Params::d (dk, "sliceGrid"), 0.5f);
        }

        // ---- Transient slices snap to the 1/16 grid ----
        {
            setParam (proc, Params::d (dk, "sliceMode"), 1.f);
            setParam (proc, Params::d (dk, "sliceSnap"), 1.f);
            std::vector<double> ts; d.getSlicesForGui (ts);
            double worst = 0.0; int n = 0;
            for (auto p : ts) if (p >= 0.0) { worst = juce::jmax (worst, std::abs (p / 5512.5 - std::round (p / 5512.5))); ++n; }
            check (n >= 8 && worst < 0.002, "transient slices start on the 1/16 grid (" + juce::String (n) + " slices, worst " + juce::String (worst * 125.0, 2) + " ms)");
            setParam (proc, Params::d (dk, "sliceMode"), 0.f);
        }

        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, dk);
        rms (proc, 60);
        {
            // a stretched hit: 1/16 at 1/2x lasts twice as long, pitch kept (keylock on)
            setParam (proc, Params::d (dk, "stretch"), 1.f);
            setParam (proc, Params::d (dk, "hitLen"), 2.f);
            auto vs = capture (60, [&] (int b, juce::MidiBuffer&) { if (b == 0) proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, dk, 2); });
            proc.sendCommand (MeltdeckProcessor::CmdType::CueUp, dk, 2);
            const int s0 = firstLoud (vs, 0.02f), s1 = lastLoud (vs, 0.01f);
            check (s0 >= 0 && s0 < 128 && s1 - s0 > 10500 && s1 - s0 < 11700, "a hit on a 1/2x deck is stretched to twice the length, starting at once ("
                   + juce::String ((s1 - s0) / 44.1, 1) + " ms)");
            setParam (proc, Params::d (dk, "stretch"), 3.f);
        }
        setParam (proc, Params::d (dk, "pads"), 0.f); setParam (proc, Params::d (dk, "hitLen"), 0.f);
        setParam (proc, "keysLeft", 0.f);
        proc.unloadDeck (dk);
        loopFile.deleteFile();
        if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        rms (proc, 4);
    }

    // Stem auto-delete: an old stamped folder goes, a fresh one stays (uses the user's current setting)
    {
        const int hours = StemSeparator::getRetentionHours();
        auto root = StemSeparator::stemsRoot();
        auto oldDir = root.getChildFile ("zz_meltdeck_selftest_old"), newDir = root.getChildFile ("zz_meltdeck_selftest_new");
        oldDir.createDirectory(); newDir.createDirectory();
        oldDir.getChildFile (".meltdeck_created").replaceWithText (juce::String (juce::Time::currentTimeMillis() - (juce::int64) 49 * 3600 * 1000));
        newDir.getChildFile (".meltdeck_created").replaceWithText (juce::String (juce::Time::currentTimeMillis()));
        StemSeparator::cleanupExpired();
        if (hours > 0) check (! oldDir.exists(), "stems older than " + juce::String (hours) + " h are deleted");
        else           check (oldDir.exists(), "retention 'never' keeps old stems");
        check (newDir.exists(), "fresh stems are kept");
        oldDir.deleteRecursively(); newDir.deleteRecursively();
        check (StemSeparator::getRetentionHours() == hours, "retention setting unchanged by test");
    }

    // ---- Breakdown kit, routing, Squash ----
    {
        std::cout << "Breakdown / routing / squash\n";
        proc.loadFile (0, file);
        setParam (proc, Params::d (0, "wrap"), 1.f);   // the clip loops, so long waits don't run off its end
        for (int d = 1; d < Params::numDecks; ++d) setParam (proc, Params::d (d, "mute"), 1.f);
        auto& kit = proc.getKit (0);
        for (int i = 0; i < 600 && ! (kit.uiState.load() == 2 && kit.analysedFrom == proc.getDeck (0).getSampleForGui()); ++i) pump (25);
        check (kit.uiState.load() == 2 && kit.getKitForGui() != nullptr, "breakdown runs by itself when a track loads");
        int rowsWithHits = 0, hits = 0, lit = 0;
        if (auto k = kit.getKitForGui())
            for (int r = 0; r < bd::numRows; ++r)
            {
                rowsWithHits += k->rows[r].empty() ? 0 : 1; hits += (int) k->rows[r].size();
                std::cout << "    " << bd::rowNames[r] << ": " << k->rows[r].size() << " hits";
                if (! k->rows[r].empty()) std::cout << " (" << k->rows[r][0].name << ")";
                std::cout << "\n";
            }
        for (auto& r : kit.pat[0]) for (auto& st : r) lit += st.load() != 0 ? 1 : 0;
        check (rowsWithHits >= 2 && hits >= 4, "breakdown finds labelled hits on several rows (" + juce::String (rowsWithHits) + " rows, " + juce::String (hits) + " hits)");
        check (lit > 0, "the default pattern is the track's own groove (" + juce::String (lit) + " steps)");
        {
            // a sound goes in one row only: no two rows (besides the bassline fallback and the phrase rows) share a slice
            auto k = kit.getKitForGui();
            int shared = 0;
            if (k != nullptr)
                for (int a = 0; a < bd::numRows; ++a)
                    for (int b = a + 1; b < bd::numRows; ++b)
                    {
                        if (a == bd::fill || a == bd::brk || b == bd::fill || b == bd::brk || a == bd::bass || b == bd::bass || a == bd::notes || b == bd::notes) continue;   // MELODY chops a whole phrase
                        for (auto& x : k->rows[a]) for (auto& y : k->rows[b])
                            if (std::abs (x.start - y.start) < 0.02 * k->src->sampleRate) { ++shared; std::cout << "    shared: " << bd::rowNames[a] << " / " << bd::rowNames[b] << "\n"; }
                    }
            check (k != nullptr && shared == 0, "no two rows share a slice (" + juce::String (shared) + " shared)");
            check (k != nullptr && ! k->rows[bd::clap].empty(), "there is a CLAP row with hits");
            if (k != nullptr && ! k->rows[bd::snare].empty())
            {
                // an older pattern can ask for a slice the rank no longer has: it plays one that is there, not silence
                const int n = (int) k->rows[bd::snare].size(), p3 = bd::numPats - 1;
                std::vector<int> was;
                for (int st = 0; st < bd::maxSteps; ++st) { was.push_back (kit.pat[p3][bd::snare][st].load()); kit.pat[p3][bd::snare][st].store (0); }
                kit.pat[p3][bd::snare][0].store ((int8_t) (n + 1));
                juce::AudioBuffer<float> x;
                kit.renderOffline (1 << bd::snare, p3, 120.0, 48000.0, x);
                for (int st = 0; st < bd::maxSteps; ++st) kit.pat[p3][bd::snare][st].store ((int8_t) was[(size_t) st]);
                check (x.getNumSamples() > 0 && x.getMagnitude (0, x.getNumSamples()) > 1.0e-3f, "a note with a slice number past the rank's end still plays");
            }
            // slices are ordered best first: slice 1 stands out at least as much as the last one
            bool ordered = true;
            if (k != nullptr)
                for (int r = 0; r < bd::numRows; ++r)
                    if (bd::isDrumRow (r) && k->rows[r].size() > 2) ordered &= k->rows[r].front().level >= k->rows[r].back().level;
            check (ordered, "each drum row's slice 1 is its most present");
        }
        {
            // AUDIO: one window with the device, the recording and the virtual out (here with a manager that opens nothing)
            ui::LookAndFeel lf; juce::AudioDeviceManager dm; juce::Value mute (juce::var (true));
            AudioPanel ap (proc, &dm, &mute, [] {});
            ap.setLookAndFeel (&lf);
            check (ap.mainPick != nullptr && ap.mainPick->box[0].getNumItems() >= 1 && ap.rec[0].getNumItems() == Params::recSources.size(), "AUDIO window: devices and recording in one place");
            ap.rec[2].setSelectedId (1, juce::sendNotificationSync);
            check ((int) proc.apvts.getRawParameterValue ("recFormat")->load() == 0, "AUDIO window sets the record format");
            setParam (proc, "recFormat", 0.5f);
            AudioPanel host (proc, nullptr, nullptr, {});
            check (host.mainPick == nullptr && host.getHeight() < ap.getHeight(), "AUDIO window in a DAW: the host has the device");
            auto im = ap.createComponentSnapshot (ap.getLocalBounds(), true, 2.f);
            juce::FileOutputStream os (png.getSiblingFile ("audio.png")); os.setPosition (0); os.truncate();
            juce::PNGImageFormat().writeImageToStream (im, os);
            ap.setLookAndFeel (nullptr);
        }
        {
            // a saved split: "music without the bass" is worked out from the Bass and Music stems and the full-range bass
            SampleData q; q.sampleRate = 48000.0; const int n = 48000;
            q.buffer.setSize (2, n); q.kitBass.setSize (2, n); q.stems[2].setSize (2, n); q.stems[3].setSize (2, n);
            juce::dsp::LinkwitzRileyFilter<float> xo; xo.prepare ({ 48000.0, 512, 2 }); xo.setCutoffFrequency (Params::stemCrossoverHz);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const float t2 = juce::MathConstants<float>::twoPi * (float) i / 48000.f;
                    const float b = 0.4f * std::sin (t2 * 70.f) + 0.2f * std::sin (t2 * 700.f), o = 0.1f * std::sin (t2 * 1500.f);
                    float lo, hi; xo.processSample (c, b + o, lo, hi);
                    q.kitBass.setSample (c, i, b); q.stems[2].setSample (c, i, lo); q.stems[3].setSample (c, i, hi);
                }
            StemSeparator::restoreKitOther (q);
            const float r = q.kitOther.getRMSLevel (0, n / 2, n / 2);   // only the 0.1 sine at 1.5 kHz is left
            check (std::abs (r - 0.0707f) < 0.002f, "a saved split gives the music without the bass (rms " + juce::String (r, 4) + ", want 0.0707)");
        }
        {
            // SLICE EDIT stems: a MID BASS slice from the bass stem only, then with the MUSIC stem mixed in (and saved / loaded)
            auto q = std::make_shared<SampleData>(); q->sampleRate = 48000.0; const int n = 96000;
            q->buffer.setSize (2, n); q->buffer.clear();
            const float fr[4] { 3000.f, 5000.f, 200.f, 900.f };
            for (int k = 0; k < 4; ++k)
            {
                q->stems[(size_t) k].setSize (2, n);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < n; ++i) q->stems[(size_t) k].setSample (c, i, 0.1f * std::sin (juce::MathConstants<float>::twoPi * fr[k] * (float) i / 48000.f));
            }
            q->hasStems = true;
            bd::KitData kd; kd.src = q; kd.fromStems = true;
            for (auto& so : kd.stemOf) so = 2;
            bd::Hit h; h.start = 24000.0; h.len = 9600.0; kd.rows[bd::midb].push_back (h);
            auto lvl = [&] { juce::AudioBuffer<float> x; return bd::renderSlice (kd, bd::midb, 0, false, x) ? x.getRMSLevel (0, 500, x.getNumSamples() - 1000) : -1.f; };
            float d[4]; kd.defaultMix (bd::midb, d);
            const float bassOnly = lvl();
            auto& hh = kd.rows[bd::midb][0];
            hh.stemMix[0] = 0.f; hh.stemMix[1] = 0.f; hh.stemMix[2] = 1.f; hh.stemMix[3] = 1.f;
            kd.buildMix (hh);
            const float withMusic = lvl();
            hh.stemMix[2] = 0.f; kd.buildMix (hh);
            const float musicOnly = lvl();
            check (d[2] == 1.f && d[3] == 0.f && kd.canMix() && std::abs (bassOnly - 0.0707f) < 0.004f && std::abs (withMusic - 0.1f) < 0.005f
                       && std::abs (musicOnly - 0.0707f) < 0.004f && hh.edited(),
                   "slice stems: bass only " + juce::String (bassOnly, 4) + ", + MUSIC " + juce::String (withMusic, 4) + " (want 0.1), MUSIC only " + juce::String (musicOnly, 4));
        }
        {
            // TAKE LANES: two takes of a bass stem (quiet 0.1 in the 1st second, loud 0.3 in the 2nd); the BASS lane plays
            // take 1 in its first cell and take 2 in its second; the comp follows, saves and loads
            auto q = std::make_shared<SampleData>(); q->sampleRate = 48000.0; const int n = 96000;
            q->buffer.setSize (2, n); q->buffer.clear();
            for (int k = 0; k < 4; ++k)
            {
                q->stems[(size_t) k].setSize (2, n);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < n; ++i)
                        q->stems[(size_t) k].setSample (c, i, (k == 2 ? (i < 48000 ? 0.1f : 0.3f) : 0.05f) * std::sin (juce::MathConstants<float>::twoPi * 220.f * (float) i / 48000.f));
            }
            q->hasStems = true;
            auto kd = std::make_shared<bd::KitData>(); kd->src = q; kd->fromStems = true;
            for (auto& so : kd->stemOf) so = 2;
            bd::Hit h; h.start = 0.0; h.len = 24000.0; h.name = "test"; kd->rows[bd::midb].push_back (h);
            bd::Takes tk; tk.len = 24000.0; tk.starts = { 0.0, 48000.0 }; tk.setCells (2);
            for (auto& pl : tk.pick) pl = { -1, -1 };
            tk.pick[2] = { 0, 1 };
            auto& hh = kd->rows[bd::midb][0];
            hh.takes = tk; hh.stemMix[0] = hh.stemMix[1] = hh.stemMix[3] = 0.f; hh.stemMix[2] = 1.f;
            kd->buildMix (hh);
            juce::AudioBuffer<float> x;
            const bool ok = bd::renderSlice (*kd, bd::midb, 0, false, x);
            const float a1 = ok ? x.getRMSLevel (0, 1000, 10000) : -1.f, a2 = ok ? x.getRMSLevel (0, 13000, 10000) : -1.f;
            bd::Takes back;
            const bool rt = bd::takesFromString (bd::takesToString (tk), back) && back.starts.size() == 2 && back.cells == 2 && back.pick[2][1] == 1 && back.pick[0][0] == -1;
            check (ok && std::abs (a1 - 0.0707f) < 0.004f && std::abs (a2 - 0.212f) < 0.01f && rt && hh.edited(),
                   "take lanes: the BASS lane plays take 1 then take 2 (rms " + juce::String (a1, 4) + " -> " + juce::String (a2, 4) + ", want 0.0707 -> 0.212); the takes save as text and come back");
            // the window, on a kit with stems (the deck's own kit comes back after)
            auto& kp0 = proc.getKit (0);
            auto old = kp0.getKitForGui();
            const auto oldEdits = proc.apvts.state.getProperty ("sliceEdits0");
            auto k2 = std::make_shared<bd::KitData>(); k2->src = q; k2->fromStems = true;
            for (auto& so : k2->stemOf) so = 2;
            k2->rows[bd::midb].push_back (h);
            kp0.setKit (k2, true);
            {
                ui::TakeLanesPanel tl (proc, 0, bd::midb, 0, juce::Colours::orange);
                tl.resized();
                const int n0 = tl.numTakes();
                const bool added = tl.addTakeAt (48000.0);
                tl.setCells (2);
                tl.pick (1, 2, 1, false, false);    // BASS, cell 2: take 2
                tl.pick (0, 0, 0, true, true);      // all stems, cell 1: muted ... (the bass lane too)
                tl.pick (0, 2, 0, false, false);    // ... then BASS, cell 1: take 1 again
                auto kn = kp0.getKitForGui();
                const auto& th = kn->rows[bd::midb][0];
                juce::AudioBuffer<float> y;
                const bool ok2 = bd::renderSlice (*kn, bd::midb, 0, false, y);
                const float b1 = ok2 ? y.getRMSLevel (0, 1000, 10000) : -1.f, b2 = ok2 ? y.getRMSLevel (0, 13000, 10000) : -1.f;
                auto img = tl.createComponentSnapshot (tl.getLocalBounds(), true, 2.f);
                juce::File tp (png.getSiblingFile ("take_lanes.png")); tp.deleteFile();
                if (auto os = tp.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img, *os); }
                bd::KitData fresh = *k2;
                proc.applySliceEdits (0, fresh);
                const auto& fh = fresh.rows[bd::midb][0];
                check (n0 == 1 && added && tl.numTakes() == 2 && th.takes.on() && th.takes.pick[2][0] == 0 && th.takes.pick[2][1] == 1 && th.takes.pick[1][0] == -1
                           && std::abs (b1 - 0.0707f) < 0.004f && std::abs (b2 - 0.212f) < 0.01f && fh.takes.on() && fh.takes.starts.size() == 2 && fh.mixBuf != nullptr,
                       "take lanes window: + take, paint the BASS lane (rms " + juce::String (b1, 4) + " -> " + juce::String (b2, 4) + "), the session keeps the takes");
                tl.takesOffButton().triggerClick();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
                check (! kp0.getKitForGui()->rows[bd::midb][0].takes.on(), "take lanes: TAKES OFF puts the slice back to one take");
            }
            kp0.setKit (old, true);
            proc.apvts.state.setProperty ("sliceEdits0", oldEdits, nullptr);
        }
        if (doStems)
        {
            // with stems: the kit is cut again from them (drums, bass, music, vocals each from its own stem)
            proc.requestStems (0);
            for (int i = 0; i < 2400 && ! (kit.getKitForGui() != nullptr && kit.getKitForGui()->fromStems && kit.uiState.load() == 2); ++i) pump (25);
            auto k = kit.getKitForGui();
            check (k != nullptr && k->fromStems, "the kit is cut again from the stems");
            if (k != nullptr)
                for (int r = 0; r < bd::numRows; ++r)
                    std::cout << "    (stems) " << bd::rowNames[r] << ": " << k->rows[r].size() << " hits"
                              << (k->rows[r].empty() ? juce::String() : " (" + k->rows[r][0].name + ")") << "\n";
        }

        if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        rms (proc, 4);
        setParam (proc, Params::d (0, "kit"), 1.f);
        setParam (proc, Params::d (0, "loopVol"), 0.f);   // the track keeps playing under the kit: mute it for the kit-only checks
        rms (proc, 20);
        const double kitLevel = rms (proc, 60);
        check (kitLevel > 1.0e-3, "kit plays its pattern (rms " + juce::String (kitLevel, 4) + ")");
        {
            // pause: the slices stop at once, the row FX (reverb on every row here) ring for a 1/8 note, then silence
            for (auto& r : kit.rs) r.rev.store (0.6f);
            rms (proc, 40);
            proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
            juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer mm;
            int lastLoud = -1;
            for (int i = 0; i < 200; ++i)
            {
                b.clear(); proc.processBlock (b, mm);
                if (b.getMagnitude (0, 0, 512) > 1.0e-4f) lastLoud = i;
            }
            const double ringSecs = (lastLoud + 1) * 512.0 / 44100.0;
            check (! proc.getDeck (0).uiPlaying.load() && ringSecs < 0.6, "pause stops the kit; its FX ring only a 1/8 note (" + juce::String (ringSecs, 3) + " s)");
            for (auto& r : kit.rs) r.rev.store (0.f);
            proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
            rms (proc, 20);
        }
        {
            // KIT A - D: ranks sent to KIT A play through its chain (UTILITY -24 dB there = the kit drops); one slice can go to KIT B
            const double before = rms (proc, 60);
            const int ka = rk::kitBus (0, 0), kb = rk::kitBus (0, 1);
            for (auto& r : kit.rs) r.bus.store (1);
            proc.rackSet (ka, 0, rk::utility); proc.setRackParam (ka, 0, "k1", 0.f);
            rms (proc, 30);
            const double viaA = rms (proc, 60);
            for (auto& r : kit.rs) r.bus.store (0);
            proc.rackClear (ka);
            for (auto& rr : kit.hitBus) for (auto& h : rr) h.store (2);
            proc.rackSet (kb, 0, rk::utility); proc.setRackParam (kb, 0, "k1", 0.f);
            rms (proc, 30);
            const double viaB = rms (proc, 60);
            for (auto& rr : kit.hitBus) for (auto& h : rr) h.store (-1);
            proc.rackClear (kb);
            rms (proc, 30);
            const double back = rms (proc, 60);
            check (viaA < before * 0.2 && viaB < before * 0.2 && back > before * 0.5,
                   "KIT A - D: ranks on KIT A (" + juce::String (viaA / before, 3) + "x) and slices on KIT B (" + juce::String (viaB / before, 3)
                   + "x) play through their bus chains; back on the kit out " + juce::String (back / before, 2) + "x");
        }
        {
            // the next slice on a row cuts the one before it, also one already in its release
            auto k = kit.getKitForGui();
            int kr = -1;
            for (int r = 0; r < bd::numRows; ++r) if (k != nullptr && k->rows[r].size() >= 2) { kr = r; break; }
            if (kr >= 0)
            {
                bd::RowEngine eng; bd::RowSettings rsx;
                rsx.sustain.store (0.45f);   // a short tail: the hit fades over a slow release
                eng.prepareFx (44100.0, 512);
                std::vector<float> L (512), R (512), sl (512), sr2 (512);
                std::vector<int> at { 0 }, hit { 0 | (100 << 8) }, none;
                int guard = 0;
                eng.render (*k, kr, rsx, L.data(), R.data(), 512, 44100.0, 5512.5, 1.f, 1.f, at, hit, sl.data(), sr2.data());
                while (eng.v[0].active && eng.v[0].fadeStep == 0.f && ++guard < 4000)
                    eng.render (*k, kr, rsx, L.data(), R.data(), 64, 44100.0, 5512.5, 1.f, 1.f, none, none, sl.data(), sr2.data());
                const bool inRelease = eng.v[0].active && eng.v[0].fadeStep > 0.f;
                std::vector<int> hit2 { 1 | (100 << 8) };
                eng.render (*k, kr, rsx, L.data(), R.data(), 256, 44100.0, 5512.5, 1.f, 1.f, at, hit2, sl.data(), sr2.data());
                check (inRelease && ! eng.v[0].active && eng.v[1].active, "the next slice on a row cuts the one before it (also mid-release)");
                // row CHOP: a 1/32 gate, the closed halves are near silent. Row GLITCH: the row changes, stays sane
                const double bpm = 120.0, sr = 44100.0, sp16 = 0.25 * 60.0 / bpm * sr;
                const int D = kit.editPat.load();
                std::vector<int> keepHit, keepVel;
                for (int st = 0; st < bd::maxSteps; ++st) { keepHit.push_back (kit.hitAt (D, kr, st)); keepVel.push_back (kit.rawAt (D, kr, st)); }
                kit.clearRow (kr, D);
                for (int st = 0; st < kit.patSteps (D); st += 4) kit.setStep (D, kr, st, 1, 110);
                kit.rs[kr].sustain.store (1.f);   // held: a long sound for the gate to cut
                juce::AudioBuffer<float> dry, chopped, glitched;
                kit.renderOffline (1 << kr, D, bpm, sr, dry);
                kit.rs[kr].chop.store (1.f);
                kit.renderOffline (1 << kr, D, bpm, sr, chopped);
                kit.rs[kr].chop.store (0.f);
                kit.rs[kr].glitch.store (1.f);
                kit.renderOffline (1 << kr, D, bpm, sr, glitched);
                kit.rs[kr].glitch.store (0.f);
                {
                    // DUCK (pickwhip): the rank dips on each hit of the rank it is whipped to
                    bd::DuckEnv de0; bd::RowSettings r0; r0.duckAmt = 0.8f; r0.duckRel = 0.f;
                    std::vector<float> gc (4410);
                    std::vector<int> src { 100 };
                    bd::duckCurve (de0, src, r0, 44100.0, gc.data(), 4410);
                    check (gc[50] > 0.99f && gc[240] < 0.4f && gc[4000] > 0.95f, "duck curve: flat, dips 80% on the hit, comes back (" + juce::String (gc[240], 2) + ")");
                    const int sR = (kr + 1) % bd::numRows;
                    std::vector<int> sh, sv;
                    for (int st = 0; st < bd::maxSteps; ++st) { sh.push_back (kit.hitAt (D, sR, st)); sv.push_back (kit.rawAt (D, sR, st)); }
                    kit.clearRow (sR, D);
                    for (int st = 1; st < kit.patSteps (D); st += 2) kit.setStep (D, sR, st, 1, 100);
                    juce::AudioBuffer<float> undk, dk;
                    kit.renderOffline (1 << kr, D, bpm, sr, undk);
                    kit.rs[kr].duckSrc.store (sR); kit.rs[kr].duckAmt.store (1.f); kit.rs[kr].duckRel.store (0.35f);
                    kit.renderOffline (1 << kr, D, bpm, sr, dk);
                    const double a = undk.getRMSLevel (0, 0, undk.getNumSamples()), b = dk.getRMSLevel (0, 0, dk.getNumSamples());
                    check (a > 0.001 && b < a * 0.8, "DUCK: whipped to another rank, the rank dips on its hits (" + juce::String (b, 4) + " vs " + juce::String (a, 4) + ")");
                    kit.rs[sR].mute.store (true);
                    juce::AudioBuffer<float> dm;
                    kit.renderOffline (1 << kr, D, bpm, sr, dm);
                    kit.rs[sR].mute.store (false);
                    check (std::abs (dm.getRMSLevel (0, 0, dm.getNumSamples()) - a) < a * 0.02, "DUCK: a muted source rank does not duck");
                    bd::KitPlayer cp;
                    cp.copySettingsFrom (kit);
                    check (cp.rs[kr].duckSrc.load() == sR && cp.rs[kr].duckAmt.load() == 1.f, "DUCK whip copies with the kit");
                    kit.rs[kr].duckSrc.store (-1);
                    for (int st = 0; st < bd::maxSteps; ++st) kit.setStep (D, sR, st, sh[(size_t) st], sv[(size_t) st]);
                }
                kit.rs[kr].sustain.store (bd::susNatural);
                for (int st = 0; st < bd::maxSteps; ++st) kit.setStep (D, kr, st, keepHit[(size_t) st], keepVel[(size_t) st]);
                double eOpen = 0, eClosed = 0, eDry = 0, diff = 0, eG = 0;
                const double per = sp16 / 2.0;   // one 1/32 gate cycle
                for (int i = 0; i < chopped.getNumSamples(); ++i)
                {
                    const double ph = std::fmod (i / per, 1.0);
                    const double x = chopped.getSample (0, i), y = dry.getSample (0, i), z = glitched.getSample (0, i);
                    if (ph > 0.1 && ph < 0.4) eOpen += x * x;
                    if (ph > 0.6 && ph < 0.9) eClosed += x * x;
                    eDry += y * y; eG += z * z; diff += (z - y) * (z - y);
                }
                check (eOpen > 1e-6 && eClosed < eOpen * 0.03, "row CHOP gates the row on 1/32 notes (closed / open " + juce::String (eClosed / juce::jmax (1e-12, eOpen), 4) + ")");
                check (std::isfinite (eG) && eG > eDry * 0.05 && diff > eDry * 0.05, "row GLITCH repeats bits of the row (change " + juce::String (diff / juce::jmax (1e-12, eDry), 3) + ")");
            }
        }
        {
            // Repeat with Kit Too: the kit loops with the deck's repeat (its output repeats every loop length)
            auto& dk = proc.getDeck (0);
            setParam (proc, Params::d (0, "repLen"), 1.f);   // a whole beat (a half beat can fall between the kit's hits)
            setParam (proc, Params::d (0, "repeat"), 1.f);
            juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer mm;
            std::vector<float> cap;
            for (int i = 0; i < 160; ++i)
            {
                b.clear(); proc.processBlock (b, mm);
                if (i >= 60) for (int k = 0; k < 512; ++k) cap.push_back (b.getSample (0, k));
            }
            const int L = (int) std::lround (dk.kitLoop[511]);
            double xy = 0, xx = 0, yy = 0;
            if (L > 0 && L < (int) cap.size() / 2)
                for (size_t t = 0; t + (size_t) L < cap.size(); ++t) { xy += cap[t] * cap[t + (size_t) L]; xx += cap[t] * cap[t]; yy += cap[t + (size_t) L] * cap[t + (size_t) L]; }
            const double corr = xy / std::sqrt (juce::jmax (1e-12, xx * yy));
            check (dk.kitTapUsed && L > 0 && corr > 0.9 && xx > 1e-6, "Repeat (Kit Too) loops the kit too (loop " + juce::String (L) + " samples, match " + juce::String (corr, 3) + ", energy " + juce::String (xx, 6) + ")");
            setParam (proc, Params::d (0, "repKit"), 0.f);
            rms (proc, 2);
            check (! dk.kitTapUsed, "Repeat with Kit Too off leaves the kit live");
            setParam (proc, Params::d (0, "repKit"), 1.f);
            setParam (proc, Params::d (0, "repeat"), 0.f);
            rms (proc, 4);
            check (! dk.kitTapUsed, "the kit goes live again when Repeat is off");
            {
                // AUDIO LOOP / KIT: Repeat with its LOOP switch off leaves the loop (track) playing on; on, the loop repeats
                const bool kitWas = proc.apvts.getRawParameterValue (Params::d (0, "kit"))->load() > 0.5f;
                setParam (proc, Params::d (0, "kit"), 0.f);
                setParam (proc, Params::d (0, "loopAud"), 1.f);
                setParam (proc, Params::d (0, "repLen"), 1.f);
                const float lvWas = proc.apvts.getParameter (Params::d (0, "loopVol"))->getValue();
                proc.apvts.getParameter (Params::d (0, "loopVol"))->setValueNotifyingHost (0.5f);
                double lastE = 0;
                auto period = [&] (bool loopToo)
                {
                    setParam (proc, Params::d (0, "repLoop"), loopToo ? 1.f : 0.f);
                    if (! dk.uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
                    proc.sendCommand (MeltdeckProcessor::CmdType::Seek, 0, 0, 0.2);
                    rms (proc, 2);
                    setParam (proc, Params::d (0, "repeat"), 1.f);
                    std::vector<float> c2;
                    for (int i = 0; i < 200; ++i) { b.clear(); proc.processBlock (b, mm); if (i >= 100) for (int k = 0; k < 512; ++k) c2.push_back (b.getSample (0, k)); }
                    const int L2 = (int) std::lround (dk.kitLoop[511]);
                    setParam (proc, Params::d (0, "repeat"), 0.f);
                    rms (proc, 4);
                    double a = 0, x2 = 0, y2 = 0;
                    if (L2 > 0 && L2 < (int) c2.size() / 2)
                        for (size_t t = 0; t + (size_t) L2 < c2.size(); ++t) { a += c2[t] * c2[t + (size_t) L2]; x2 += c2[t] * c2[t]; y2 += c2[t + (size_t) L2] * c2[t + (size_t) L2]; }
                    lastE = x2 / (double) juce::jmax (1, (int) c2.size());
                    return std::pair<double, int> (a / std::sqrt (juce::jmax (1e-12, x2 * y2)), L2);
                };
                const auto on = period (true); const double eOn = lastE;
                const auto off = period (false); const double eOff = lastE;
                check (on.second > 0 && on.first > 0.5 && off.first < on.first - 0.3 && eOff > eOn * 0.2, "AUDIO: Repeat on LOOP repeats the loop (match " + juce::String (on.first, 3)
                       + "), on KIT only the loop plays on (match " + juce::String (off.first, 3) + ", loop " + juce::String (on.second) + ", energy " + juce::String (eOn, 6) + " / " + juce::String (eOff, 6) + ")");
                setParam (proc, Params::d (0, "repLoop"), 1.f);
                proc.apvts.getParameter (Params::d (0, "loopVol"))->setValueNotifyingHost (lvWas);
                setParam (proc, Params::d (0, "repLen"), 1.f);
                setParam (proc, Params::d (0, "kit"), kitWas ? 1.f : 0.f);
                rms (proc, 2);
            }
        }
        // the kit replaces the track: an empty pattern is (near) silent
        std::vector<int8_t> saved;
        for (auto& r : kit.pat[0]) for (auto& st : r) saved.push_back (st.load());
        kit.clearPattern();
        rms (proc, 400);   // let the last hits ring out (a BREAK slice is a whole bar)
        const double empty = rms (proc, 40);
        check (empty < kitLevel * 0.1, "kit alone (LOOP VOL 0): an empty pattern is quiet (rms " + juce::String (empty, 5) + ")");
        setParam (proc, Params::d (0, "loopVol"), 1.f);
        rms (proc, 20);
        const double under = rms (proc, 40);
        setParam (proc, Params::d (0, "loopVol"), 0.f);
        check (under > empty * 4.0 + 1.0e-4, "the track keeps playing under the kit");
        {
            // the kit runs on its track's clock: SYNC off + RATE 1.2 -> the kit's tempo is the track's, not the master's
            const float sync0 = proc.apvts.getRawParameterValue (Params::d (0, "sync"))->load();
            const float rate0 = proc.apvts.getRawParameterValue (Params::d (0, "rate"))->load();
            setParam (proc, Params::d (0, "sync"), 0.f);
            setParam (proc, Params::d (0, "rate"), 1.2f);
            rms (proc, 10);
            const double trackBpm = proc.apvts.getRawParameterValue (Params::d (0, "sbpm"))->load() * 1.2;
            const double kb = proc.uiKitBpm[0].load(), mb = proc.uiBpm.load();
            check (std::abs (kb - trackBpm) < trackBpm * 0.03 && std::abs (kb - mb) > 1.0,
                   "SYNC off: the kit follows its track (" + juce::String (kb, 1) + " BPM, track " + juce::String (trackBpm, 1) + ", master " + juce::String (mb, 1) + ")");
            setParam (proc, Params::d (0, "sync"), 1.f);
            rms (proc, 10);
            check (std::abs (proc.uiKitBpm[0].load() - proc.uiBpm.load()) < 0.5f, "SYNC on: kit, track and master share one tempo");
            setParam (proc, Params::d (0, "rate"), rate0);
            setParam (proc, Params::d (0, "sync"), sync0);
            rms (proc, 4);
        }
        { size_t q = 0; for (auto& r : kit.pat[0]) for (auto& st : r) st.store (saved[q++]); }
        // dice changes the part but keeps hits valid
        juce::Random rnd (7);
        for (int r = 0; r < bd::numRows; ++r) kit.randomizeRow (r, proc.kitSteps (0), rnd);
        bool valid = true; int diced = 0;
        if (auto k = kit.getKitForGui())
            for (int r = 0; r < bd::numRows; ++r)
                for (auto& st : kit.pat[0][r]) { const int v = st.load(); diced += v != 0; valid &= v >= 0 && v <= (int) k->rows[r].size(); }
        check (valid && diced > 0, "dice rolls a part from each row's own hits");

        // velocity, sustain (gate) and patterns: offline renders of pattern D (1 bar, one kick on step 0)
        {
            const double sr = proc.getSampleRate(), bpm = 120.0;
            auto energy = [] (const juce::AudioBuffer<float>& b, int from, int to)
            {
                double e = 0; to = juce::jmin (to, b.getNumSamples());
                for (int i = from; i < to; ++i) e += (double) b.getSample (0, i) * b.getSample (0, i);
                return e;
            };
            const int D = 3;
            kit.clearPattern (D);
            kit.lenIdx[D].store (0);
            int kr = bd::kick;
            if (auto k = kit.getKitForGui(); k != nullptr && k->rows[bd::kick].empty())
                for (int r = 0; r < bd::numRows; ++r) if (bd::isDrumRow (r) && ! k->rows[r].empty()) { kr = r; break; }
            juce::AudioBuffer<float> loud, soft, held;
            kit.setStep (D, kr, 0, 1, 127);
            kit.renderOffline (1 << kr, D, bpm, sr, loud);
            kit.setStep (D, kr, 0, 1, 30);
            kit.renderOffline (1 << kr, D, bpm, sr, soft);
            const double eL = energy (loud, 0, loud.getNumSamples()), eS = energy (soft, 0, soft.getNumSamples());
            check (eL > eS * 4.0 && eS > 0.0, "velocity sets how loud a step plays (" + juce::String (eL / juce::jmax (1e-12, eS), 1) + "x)");
            kit.setStep (D, kr, 0, 1, bd::defVel);
            kit.rs[kr].sustain.store (bd::susNatural);
            kit.renderOffline (1 << kr, D, bpm, sr, soft);
            kit.rs[kr].sustain.store (1.f);   // 4 bars
            kit.renderOffline (1 << kr, D, bpm, sr, held);
            juce::AudioBuffer<float> stab, punchy, slow;
            kit.rs[kr].sustain.store (0.f);   // stab
            kit.renderOffline (1 << kr, D, bpm, sr, stab);
            kit.rs[kr].sustain.store (bd::susNatural);
            {
                // the stab is much shorter than the slice as cut: compare the energy after its first 30 ms
                const int t30 = (int) (0.03 * sr);
                check (energy (stab, t30, stab.getNumSamples()) < energy (soft, t30, soft.getNumSamples()) * 0.5,
                       "SUS 0 = a short stab (tail cut)");
            }
            kit.rs[kr].attack.store (1.f);
            kit.renderOffline (1 << kr, D, bpm, sr, punchy);
            kit.rs[kr].attack.store (-1.f);
            kit.renderOffline (1 << kr, D, bpm, sr, slow);
            kit.rs[kr].attack.store (0.f);
            {
                const int t20 = (int) (0.02 * sr);
                const double e0 = energy (soft, 0, t20), eP = energy (punchy, 0, t20), eS = energy (slow, 0, t20);
                check (eP > e0 * 3.0 && eS < e0 * 0.3, "ATK: right punches the start, left fades it in ("
                       + juce::String (eP / juce::jmax (1e-12, e0), 1) + "x / " + juce::String (eS / juce::jmax (1e-12, e0), 2) + "x)");
            }
            {
                // reverse: the row switch or a step's own flag plays the slice backwards (both = forward again)
                juce::AudioBuffer<float> fwd, bwd, stepRev, both;
                kit.renderOffline (1 << kr, D, bpm, sr, fwd);
                kit.rs[kr].backward.store (true);
                kit.renderOffline (1 << kr, D, bpm, sr, bwd);
                kit.setReversed (D, kr, 0, true);
                kit.renderOffline (1 << kr, D, bpm, sr, both);
                kit.rs[kr].backward.store (false);
                kit.renderOffline (1 << kr, D, bpm, sr, stepRev);
                check (kit.revAt (D, kr, 0) && kit.velAt (D, kr, 0) == bd::defVel, "a step's reverse flag keeps its velocity");
                kit.setReversed (D, kr, 0, false);
                double diff = 0, diffBoth = 0, same = 0;
                for (int i = 0; i < fwd.getNumSamples(); ++i)
                {
                    diff += std::abs (fwd.getSample (0, i) - bwd.getSample (0, i));
                    diffBoth += std::abs (fwd.getSample (0, i) - both.getSample (0, i));
                    same += std::abs (bwd.getSample (0, i) - stepRev.getSample (0, i));
                }
                const double eF = energy (fwd, 0, fwd.getNumSamples()), eB = energy (bwd, 0, bwd.getNumSamples());
                check (diff > 1.0 && eB > eF * 0.3 && eB < eF * 3.0, "row reverse plays the slice backwards (same energy, other shape)");
                check (same < 1e-3 && diffBoth < 1e-3, "step reverse = row reverse; both = forward again");
            }
            {
                // STEP PITCH: a step at +5 sounds exactly as the rank's PIT at +5; the two add up; clearing the step resets it
                juce::AudioBuffer<float> plain, step5, rank5, undone;
                auto diffOf = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
                { double d = 0; for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i) d += std::abs (a.getSample (0, i) - b.getSample (0, i)); return d; };
                kit.renderOffline (1 << kr, D, bpm, sr, plain);
                kit.setSemis (D, kr, 0, 5);
                kit.renderOffline (1 << kr, D, bpm, sr, step5);
                const float pit = kit.rs[kr].pitch.load();
                kit.rs[kr].pitch.store (pit - 5.f);
                kit.renderOffline (1 << kr, D, bpm, sr, undone);
                kit.setSemis (D, kr, 0, 0);
                kit.rs[kr].pitch.store (pit + 5.f);
                kit.renderOffline (1 << kr, D, bpm, sr, rank5);
                kit.rs[kr].pitch.store (pit);
                check (diffOf (plain, step5) > 1.0 && diffOf (step5, rank5) < 1e-2 && diffOf (plain, undone) < 1e-2,
                       "step pitch: +5 on a step = +5 on its rank, and it adds to the rank's PIT");
                bool codes = true;
                for (int v = -24; v <= 24; ++v) codes &= bd::KitPlayer::semisOf (bd::KitPlayer::semisCode (v) | 0x7ffff) == v;
                const int h0 = kit.hitAt (D, kr, 0), v0 = kit.rawAt (D, kr, 0);
                kit.setSemis (D, kr, 0, -9); kit.setStep (D, kr, 0, 0); kit.setStep (D, kr, 0, h0, v0);
                check (codes && kit.semisAt (D, kr, 0) == 0, "step pitch: -24 .. +24 reach the sound; a cleared step starts at 0 again");
            }
            const int late = (int) (1.2 * sr);
            check (energy (held, late, held.getNumSamples()) > energy (soft, late, soft.getNumSamples()) * 2.0 + 1e-9,
                   "SUS 4 BARS holds the note past the slice (ONE SHOT stops)");
            {
                // row FX: reverb and delay add a tail after the hit; drive / crush / filter change it and stay finite
                juce::AudioBuffer<float> dry, wet;
                kit.renderOffline (1 << kr, D, bpm, sr, dry);
                kit.rs[kr].rev.store (0.8f); kit.rs[kr].revSize.store (0.9f); kit.rs[kr].dly.store (0.6f);
                kit.renderOffline (1 << kr, D, bpm, sr, wet);
                const int late = (int) (0.8 * sr);
                check (energy (wet, late, wet.getNumSamples()) > energy (dry, late, dry.getNumSamples()) * 2.0 + 1e-9, "row reverb + delay add a tail");
                kit.rs[kr].drive.store (1.f); kit.rs[kr].crush.store (1.f); kit.rs[kr].filt.store (-0.8f);
                kit.renderOffline (1 << kr, D, bpm, sr, wet);
                const double e = energy (wet, 0, wet.getNumSamples());
                check (std::isfinite (e) && e > 0.0, "row drive / crush / filter stay finite");
                kit.rs[kr].rev.store (0.f); kit.rs[kr].dly.store (0.f); kit.rs[kr].drive.store (0.f); kit.rs[kr].crush.store (0.f); kit.rs[kr].filt.store (0.f);
            }
            {
                // BANDS: the SUB row plays only its band (little energy above ~200 Hz); off = full range
                if (auto k = kit.getKitForGui(); k != nullptr && ! k->rows[bd::sub].empty())
                {
                    auto hiShare = [&] (const juce::AudioBuffer<float>& b)
                    {
                        double e = 0, eh = 0; float z = 0.f, prev = 0.f;
                        for (int i = 0; i < b.getNumSamples(); ++i)
                        {
                            const float x = b.getSample (0, i);
                            z = 0.97f * (z + x - prev); prev = x;   // simple one-pole high-pass (~200 Hz at 44.1 kHz)
                            e += (double) x * x; eh += (double) z * z;
                        }
                        return eh / juce::jmax (1e-12, e);
                    };
                    kit.clearRow (bd::sub, D);
                    kit.setStep (D, bd::sub, 0, 1, bd::defVel);
                    juce::AudioBuffer<float> on, off;
                    kit.bands.store (true);  kit.renderOffline (1 << bd::sub, D, bpm, sr, on);
                    kit.bands.store (false); kit.renderOffline (1 << bd::sub, D, bpm, sr, off);
                    kit.bands.store (true);
                    kit.clearRow (bd::sub, D);
                    check (hiShare (on) < hiShare (off) * 0.5 + 1e-6 || (hiShare (off) < 0.05 && hiShare (on) <= hiShare (off) + 1e-6), "BANDS: the SUB row plays only under 80 Hz ("
                           + juce::String (hiShare (on), 3) + " vs " + juce::String (hiShare (off), 3) + " high share)");
                }
            }
            kit.copyPattern (D, 2);
            check (kit.hitAt (2, kr, 0) == 1 && kit.patSteps (2) == 16, "copy pattern D -> C (steps and length)");
            kit.clearPattern (2);
            kit.clearRow (kr, D);
            check (! kit.patternHasNotes (D), "clear row empties it");
        }
        // pattern cue: B (empty, 1 bar) cued while A plays -> after A ends, B plays and the kit goes quiet
        {
            kit.lenIdx[0].store (2); kit.lenIdx[1].store (2);   // 4 bars each: B keeps playing (quiet) while we listen
            kit.clearPattern (1);
            kit.selectPattern (0, false);
            rms (proc, 40);
            check (kit.uiPat.load() == 0 && kit.uiStep.load() >= 0, "pattern A plays");
            kit.selectPattern (1, true);
            check (kit.cuedPat.load() == 1 && kit.uiPat.load() == 0, "B is cued, A keeps playing until its end");
            for (int i = 0; i < 200 && kit.uiPat.load() != 1; ++i) rms (proc, 10);
            check (kit.uiPat.load() == 1 && kit.cuedPat.load() < 0, "B plays after A ends");
            {
                // CUE 1/4: a cued pattern takes over on the next beat, not at the end of the 4-bar pattern
                rms (proc, 20);
                kit.cueQ.store (3);
                kit.selectPattern (0, true);
                int blocks = 0;
                while (blocks < 400 && kit.uiPat.load() != 0) { rms (proc, 1); ++blocks; }
                const double secs = blocks * 512.0 / proc.getSampleRate(), beat = 60.0 / proc.uiBpm.load();
                check (kit.uiPat.load() == 0 && secs <= beat + 0.05 && kit.uiStep.load() <= 1,
                       "CUE 1/4: the cued pattern starts on the next beat, from its top (" + juce::String (secs, 2) + " s, beat " + juce::String (beat, 2) + " s)");
                kit.cueQ.store (0);
                kit.selectPattern (1, true);
                for (int i = 0; i < 200 && kit.uiPat.load() != 1; ++i) rms (proc, 10);
            }
            rms (proc, 300);   // A's last hits ring out
            const double q = rms (proc, 60);
            check (q < kitLevel * 0.2, "empty pattern B is quiet (rms " + juce::String (q, 5) + ")");
            // chain: A x1 then B x1 (B gets a copy of A), round and round
            kit.copyPattern (0, 1);
            kit.reps[0].store (1); kit.reps[1].store (1); kit.reps[2].store (1); kit.reps[3].store (1);
            kit.chain.store (true);
            kit.lenIdx[0].store (0); kit.lenIdx[1].store (0);
            int seenA = 0, seenB = 0;
            for (int i = 0; i < 60; ++i) { rms (proc, 20); seenA += kit.uiPat.load() == 0; seenB += kit.uiPat.load() == 1; }
            check (seenA > 3 && seenB > 3, "CHAIN plays A then B in turn (" + juce::String (seenA) + " / " + juce::String (seenB) + ")");
            kit.chain.store (false);
            kit.selectPattern (0, true);
            rms (proc, 200);
            kit.lenIdx[0].store (2); kit.lenIdx[1].store (2);
        }
        // pads + REC: a pad hit while the kit plays is written into the playing pattern
        {
            const int pr = kit.padRow[0].load();
            if (auto k = kit.getKitForGui(); k != nullptr && ! k->rows[pr].empty())
            {
                kit.clearRow (pr, kit.uiPat.load());
                kit.padRec.store (true);
                proc.sendCommand (MeltdeckProcessor::CmdType::KitPad, 0, 0 * 256 + 110);
                rms (proc, 4);
                proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, 0, 0);
                rms (proc, 4);
                kit.padRec.store (false);
                int written = 0, v = 0;
                for (int st = 0; st < kit.patSteps (kit.uiPat.load()); ++st)
                    if (kit.hitAt (kit.uiPat.load(), pr, st) != 0) { ++written; v = kit.velAt (kit.uiPat.load(), pr, st); }
                check (written == 1 && v == 110, "pad + REC records one hit with its velocity (" + juce::String (written) + ", vel " + juce::String (v) + ")");
                // MIDI: pad 1 = note 36 on channel 10
                juce::MidiBuffer mb; mb.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0);
                juce::AudioBuffer<float> b (2, 512); b.clear();
                proc.kitFocusDeck.store (0);
                const float before = kit.uiPadFlash[0].load();
                proc.processBlock (b, mb);
                check (kit.uiPadFlash[0].load() > 0.5f || before > 0.5f, "MIDI note 36 ch 10 plays pad 1");
                mb.clear(); mb.addEvent (juce::MidiMessage::noteOff (10, 36), 0); proc.processBlock (b, mb);
            }
            kit.loadGroove (kit.uiPat.load());
        }
        {
            // sample reading: exact on a sample, and no dulling half way between samples (the old linear read lost ~6 dB at 11 kHz)
            juce::Random rn (3);
            std::vector<float> noise (48000);
            for (auto& x : noise) x = rn.nextFloat() * 2.f - 1.f;
            const float* d = noise.data();
            auto at = [d] (int k) { return d[k]; };
            bool exact = true;
            for (int i = 100; i < 200; ++i) exact &= interp::read (at, (double) i) == d[i];
            // energy above 11 kHz of the half-sample-shifted signal vs the original (white noise: flat)
            auto hf = [] (const std::vector<float>& x)
            {
                double e = 0; for (size_t i = 2; i < x.size(); ++i) { const double h = x[i] - 2.0 * x[i - 1] + x[i - 2]; e += h * h; } return e;
            };
            std::vector<float> sh, lin;
            for (int i = 100; i < 47800; ++i) { sh.push_back (interp::read (at, i + 0.5)); lin.push_back (0.5f * (d[i] + d[i + 1])); }
            std::vector<float> ref (noise.begin() + 100, noise.begin() + 47800);
            const double rS = 10.0 * std::log10 (hf (sh) / hf (ref)), rL = 10.0 * std::log10 (hf (lin) / hf (ref));
            check (exact && rS > -3.0 && rL < -6.0, "sinc read: exact on samples, highs kept between them (" + juce::String (rS, 1) + " dB vs linear " + juce::String (rL, 1) + " dB)");
        }
        // drag-out: exactly the pattern length at the master tempo
        auto wav = proc.renderKitToFile (0, (1 << bd::numRows) - 1, "Test");
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav));
        const double expect = proc.kitSteps (0) * 0.25 * 60.0 / proc.uiBpm.load() * proc.getSampleRate();
        check (rd != nullptr && std::abs ((double) rd->lengthInSamples - expect) <= 1.0, "kit drag-out WAV is exactly the loop length");
        rd.reset(); wav.deleteFile();
        auto rowWav = proc.renderKitToFile (0, 1 << bd::kick, "kick");
        check (rowWav.existsAsFile(), "single-row drag-out renders");
        rowWav.deleteFile();
        {
            // DUCK SHAPE: HOLD keeps the dip down before the release; a slow ATTACK reaches it later; KNEE softens the start
            bd::RowSettings rq; rq.duckAmt = 1.f; rq.duckRel = 0.f; rq.duckAtk = 0.f; rq.duckHold = 0.4f;   // 100 ms hold
            bd::DuckEnv de; std::vector<float> gg (9600); std::vector<int> at { 0 };
            bd::duckCurve (de, at, rq, 48000.0, gg.data(), (int) gg.size());
            check (gg[480] < 0.01f && gg[4000] < 0.01f && gg[9000] > 0.5f, "duck HOLD keeps the dip down for its time, then releases");
            rq.duckHold = 0.f; rq.duckAtk = 1.f; de.reset();   // 80 ms attack
            bd::duckCurve (de, at, rq, 48000.0, gg.data(), (int) gg.size());
            check (gg[480] > 0.5f && gg[3800] < 0.1f, "duck ATTACK sets how fast the dip comes");
            rq.duckKnee = 1.f; de.reset(); std::vector<float> g2 (9600);
            bd::duckCurve (de, at, rq, 48000.0, g2.data(), (int) g2.size());
            check (g2[480] > gg[480], "duck KNEE (soft) eases the start of the dip");
        }
        if (auto kb = kit.getKitForGui())
        {
            // SLICE BANK: a slice renders at its cut length with a fade out; the file goes under <Category>/<Song>/
            int r0 = -1;
            for (int q = 0; q < bd::numRows && r0 < 0; ++q) if (! kb->rows[q].empty()) r0 = q;
            juce::AudioBuffer<float> sb;
            const bool ok = r0 >= 0 && bd::renderSlice (*kb, r0, 0, true, sb);
            check (ok && sb.getNumChannels() == 2 && std::abs (sb.getNumSamples() - (int) std::ceil (kb->rows[r0][0].len)) <= 1
                       && std::abs (sb.getSample (0, sb.getNumSamples() - 1)) < 1.0e-4f, "slice bank renders a slice (cut length, faded end)");
            check (! bd::renderSlice (*kb, r0, 999, true, sb), "slice bank refuses a slice that isn't there");
            {
                // BAND RANGE: a wider band lets more of the sound over the normal low-pass through 
                int rb = -1;
                for (int q : { (int) bd::midb, (int) bd::bass, (int) bd::sub, (int) bd::kick, (int) bd::perc })
                    if (rb < 0 && ! kb->rows[q].empty()) rb = q;
                if (rb >= 0)
                {
                    const float lp = bd::rowBand[rb].lp;
                    auto above = [&] (int range)
                    {
                        juce::AudioBuffer<float> x;
                        if (! bd::renderSlice (*kb, rb, 0, true, x, range)) return 0.f;
                        juce::IIRFilter hp; hp.setCoefficients (juce::IIRCoefficients::makeHighPass (kb->src->sampleRate, lp * 1.5));
                        hp.processSamples (x.getWritePointer (0), x.getNumSamples());
                        return x.getRMSLevel (0, 0, x.getNumSamples());
                    };
                    const float n0 = above (0), w3 = above (3), op = above (bd::bandRangeMax);
                    const auto b2 = bd::bandFor (bd::midb, 2);
                    check (w3 > n0 * 1.2f && op >= w3 * 0.95f && std::abs (b2.hp - bd::rowBand[bd::midb].hp * 0.5f) < 0.5f && std::abs (b2.lp - bd::rowBand[bd::midb].lp * 2.f) < 0.5f,
                           juce::String ("BAND RANGE: ") + bd::rowNames[rb] + " wider = more over " + juce::String (juce::roundToInt (lp)) + " Hz ("
                           + juce::String (n0, 4) + " -> " + juce::String (w3, 4) + ", open " + juce::String (op, 4) + "); +1 oct MID BASS = half the low edge, twice the high one");
                }
            }
            {
                // SLICE START: move a slice's start 10 ms later; the end stays; the session re-applies it; back to the cut
                const auto h0 = kb->rows[r0][0];
                const double d10 = 0.01 * kb->src->sampleRate;
                check (proc.setSliceStart (0, r0, 0, h0.start + d10), "slice start moves");
                auto k2 = kit.getKitForGui();
                const auto& h1 = k2->rows[r0][0];
                check (std::abs (h1.start - (h0.start + d10)) < 1.0 && std::abs ((h1.start + h1.len) - (h0.start + h0.len)) < 1.0
                           && std::abs (h1.cutStart - h0.start) < 1.0, "slice start: later start, same end, the cut is remembered");
                bd::KitData fresh = *kb;   // as a new breakdown of the same file
                proc.applySliceEdits (0, fresh);
                check (std::abs (fresh.rows[r0][0].start - h1.start) < 1.0, "slice start comes back with the session");
                proc.setSliceStart (0, r0, 0, -1.0);
                auto k3 = kit.getKitForGui();
                check (std::abs (k3->rows[r0][0].start - h0.start) < 1.0 && k3->rows[r0][0].cutStart < 0.0
                           && proc.apvts.state.getProperty (proc.sliceEditsKey (0)).toString().isEmpty(), "slice start: back to the cut");
                kb = k3;
                proc.setSliceStart (0, r0, 0, h0.start + d10 * 0.6);
                ui::SliceStartPanel sp (proc, 0, r0, 0, juce::Colours::orange, nullptr);
                sp.resized();
                auto img = sp.createComponentSnapshot (sp.getLocalBounds(), true, 2.f);
                juce::File spng (png.getSiblingFile ("slice_start.png"));
                spng.deleteFile();
                if (auto os = spng.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img, *os); }
                proc.setSliceStart (0, r0, 0, -1.0);
                // SLICE EDIT: length and a band of its own; the session keeps them; the window's wheels drive them
                {
                    const double sr = kb->src->sampleRate;
                    auto rms = [&] (float hpAt)
                    {
                        juce::AudioBuffer<float> x;
                        if (! bd::renderSlice (*kit.getKitForGui(), r0, 0, false, x)) return -1.f;
                        juce::IIRFilter hp; hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, hpAt));
                        hp.processSamples (x.getWritePointer (0), x.getNumSamples());
                        return x.getRMSLevel (0, 0, x.getNumSamples());
                    };
                    const float hiOpen = rms (3000.f);
                    check (proc.setSliceEdit (0, r0, 0, h0.start, 0.05 * sr, 200.f, 0.5f), "slice edit: length and band set");
                    auto k4 = kit.getKitForGui();
                    const auto& h4 = k4->rows[r0][0];
                    const float hiBand = rms (3000.f);
                    check (std::abs (h4.len - 0.05 * sr) < 2.0 && std::abs (h4.bandC - 200.f) < 0.1f && h4.edited() && h4.ownBand().lp < 300.f
                               && hiBand < hiOpen * 0.5f,
                           "slice edit: 50 ms long, its own band 141-283 Hz cuts the highs (" + juce::String (hiOpen, 4) + " -> " + juce::String (hiBand, 4) + ")");
                    bd::KitData fresh2 = *kb;
                    proc.applySliceEdits (0, fresh2);
                    check (std::abs (fresh2.rows[r0][0].len - h4.len) < 1.0 && std::abs (fresh2.rows[r0][0].bandC - 200.f) < 0.1f, "slice edit comes back with the session");
                    ui::SliceStartPanel se (proc, 0, r0, 0, juce::Colours::orange, nullptr);
                    se.resized();
                    {
                        // the title's arrows: the next slice in the rank, the next rank with slices, and back
                        ui::SliceStartPanel nav (proc, 0, r0, 0, juce::Colours::orange, nullptr);
                        nav.resized();
                        auto kn = kit.getKitForGui();
                        const int nIn = (int) kn->rows[r0].size();
                        nav.stepSlice (1);
                        const bool sliceOk = nav.currentRow() == r0 && nav.currentHit() == (nIn > 1 ? 1 : 0);
                        nav.stepSlice (-1);
                        const bool backOk = nav.currentHit() == 0;
                        nav.stepRank (1);
                        const int r2 = nav.currentRow();
                        const bool rankOk = r2 == r0 || ! kn->rows[r2].empty();
                        nav.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
                        const bool keyOk = nav.currentRow() == r0;
                        nav.goTo (r0, 0);
                        check (sliceOk && backOk && rankOk && keyOk && nav.currentHit() == 0,
                               "slice edit: the arrows step to the next slice (" + juce::String (nIn) + " in the rank) and the next rank (" + juce::String (r0) + " -> " + juce::String (r2) + ") and back");
                    }
                    proc.apvts.state.setProperty ("sliceQOn", false, nullptr);   // these place the edges freely (QUANTIZE has its own test)
                    se.lengthKnob().setValue (120.0, juce::sendNotificationSync);
                    se.centreKnob().setValue (1000.0, juce::sendNotificationSync);
                    auto k5 = kit.getKitForGui();
                    check (std::abs (k5->rows[r0][0].len / sr * 1000.0 - 120.0) < 1.0 && std::abs (k5->rows[r0][0].bandC - 1000.f) < 1.f
                               && se.centreKnob().getValueFromText ("1.2k") > 1199.0,
                           "slice edit window: LENGTH and CENTRE wheels change the slice; \"1.2k\" types as 1200 Hz");
                    check (std::abs (se.lengthKnob().getValueFromText ("2.5 s") - 2500.0) < 1.0 && std::abs (se.radiusKnob().getValueFromText ("1.5") - 1.5) < 0.01,
                           "slice edit window: values type in (\"2.5 s\" = 2500 ms LENGTH, \"1.5\" = 1.5 oct RADIUS)");
                    {
                        // a right-click in the slice editor never acts: the arrows do not step, the view does not move the start
                        se.setVisible (true);   // (as in its pop-up window)
                        auto& nb = se.nextSliceButton();
                        const bool guarded = se.rightClickTaken (nb.getBounds().getCentre());
                        const double st0 = kit.getKitForGui()->rows[r0][0].start;
                        juce::ModifierKeys rm (juce::ModifierKeys::rightButtonModifier);
                        auto vp = se.viewArea().getCentre();
                        juce::MouseEvent re (juce::Desktop::getInstance().getMainMouseSource(), vp, rm, 0.f, 0.f, 0.f, 0.f, 0.f, &se, &se, juce::Time::getCurrentTime(), vp, juce::Time::getCurrentTime(), 1, false);
                        se.mouseDown (re); se.mouseUp (re);
                        const bool stayed = std::abs (kit.getKitForGui()->rows[r0][0].start - st0) < 0.5 && se.currentHit() == 0;
                        check (guarded && stayed, "slice edit: a right-click never acts (the arrows are guarded, the view keeps the start)");
                    }
                    {
                        // STEMS knobs: on with stems; without them they look off and SEPARATE STEMS shows instead
                        const bool can = kit.getKitForGui()->canMix();
                        const bool ok = se.stemsKnobsOn() == can && se.separateStemsButton().isVisible() == ! can;
                        check (ok, juce::String ("SLICE EDIT STEMS: knobs ") + (se.stemsKnobsOn() ? "on" : "off") + " with" + (can ? "" : "out") + " stems, SEPARATE STEMS " + (se.separateStemsButton().isVisible() ? "shown" : "hidden"));
                    }
                    {
                        // a reopened session gets its slices back exactly as saved (not cut again a little elsewhere)
                        auto k0 = kit.getKitForGui();
                        const auto str = MeltdeckProcessor::hitsToString (*k0);
                        auto cp = std::make_shared<bd::KitData> (*k0);
                        for (auto& rw : cp->rows) rw.clear();
                        const bool round = MeltdeckProcessor::hitsFromString (str, *cp) && cp->rows[r0].size() == k0->rows[r0].size()
                                           && std::abs (cp->rows[r0][0].start - (k0->rows[r0][0].cutStart >= 0 ? k0->rows[r0][0].cutStart : k0->rows[r0][0].start)) < 0.5
                                           && cp->rows[r0][0].name == k0->rows[r0][0].name;
                        juce::MemoryBlock mb; proc.getStateInformation (mb);
                        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
                        juce::String hv = xml != nullptr ? xml->getStringAttribute ("kitHits0") : juce::String();
                        const bool saved = hv.contains ("#");
                        // move slice 1 of the rank by 100 samples in the saved session: reopened, the slice is there
                        const double want = (k0->rows[r0][0].cutStart >= 0 ? k0->rows[r0][0].cutStart : k0->rows[r0][0].start) + 100.0;
                        auto rows = juce::StringArray::fromTokens (hv.fromFirstOccurrenceOf ("#", false, false), "|", {});
                        auto hs = juce::StringArray::fromTokens (rows[r0], ";", {});
                        auto f0 = juce::StringArray::fromTokens (hs[0], ",", {});
                        f0.set (0, juce::String (want, 1)); hs.set (0, f0.joinIntoString (",")); rows.set (r0, hs.joinIntoString (";"));
                        xml->setAttribute ("kitHits0", hv.upToFirstOccurrenceOf ("#", true, false) + rows.joinIntoString ("|"));
                        xml->removeAttribute ("sliceEdits0");
                        juce::MemoryBlock mb2; juce::AudioProcessor::copyXmlToBinary (*xml, mb2);
                        proc.setStateInformation (mb2.getData(), (int) mb2.getSize());
                        for (int i = 0; i < 400; ++i) { pump (25); if (auto kk = kit.getKitForGui(); kk != nullptr && kit.uiState.load() == 2 && ! kk->rows[r0].empty() && std::abs (kk->rows[r0][0].start - want) < 0.5) break; }
                        auto k2 = kit.getKitForGui();
                        const bool back = k2 != nullptr && ! k2->rows[r0].empty() && std::abs (k2->rows[r0][0].start - want) < 0.5;
                        proc.setStateInformation (mb.getData(), (int) mb.getSize());   // (back as it was, for the tests after this)
                        for (int i = 0; i < 400; ++i) { pump (25); if (auto kk = kit.getKitForGui(); kk != nullptr && kit.uiState.load() == 2 && ! kk->rows[r0].empty() && std::abs (kk->rows[r0][0].start - (want - 100.0)) < 0.5) break; }
                        check (round && saved && back, juce::String ("SESSION SLICES: kept with the session ") + (saved ? "ok" : "NO") + ", read back " + (round ? "ok" : "NO")
                               + ", reopened exactly as saved " + (back ? "ok" : "NO"));
                    }
                    if (kit.getKitForGui()->canMix())
                    {
                        se.stemKnob (3).setValue (0.5, juce::sendNotificationSync);
                        auto k6 = kit.getKitForGui();
                        const auto& h6 = k6->rows[r0][0];
                        check (h6.mixed() && std::abs (h6.stemMix[3] - 0.5f) < 0.01f && h6.mixBuf != nullptr && se.stemKnob (3).getValueFromText ("150%") > 1.49,
                               "slice edit window: the MUSIC stem knob mixes the music into this slice (50%); \"150%\" types in");
                        bd::KitData fresh3 = *kb;
                        proc.applySliceEdits (0, fresh3);
                        check (std::abs (fresh3.rows[r0][0].stemMix[3] - 0.5f) < 0.01f && fresh3.rows[r0][0].mixBuf != nullptr, "slice stems come back with the session");
                    }
                    else check (! se.stemKnob (0).isEnabled(), "slice edit window: no stems = the STEMS knobs are off");
                    auto img2 = se.createComponentSnapshot (se.getLocalBounds(), true, 2.f);
                    juce::File epng (png.getSiblingFile ("slice_edit.png"));
                    epng.deleteFile();
                    if (auto os = epng.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img2, *os); }
                    {
                        // the PLAYHEAD: HEAR plays the slice; the window shows where it plays now, moving on, then gone
                        const double before = se.playheadPos();
                        proc.sendCommand (MeltdeckProcessor::CmdType::KitHit, 0, r0 * 256 + 0);
                        ::rms (proc, 3); se.tickNow();
                        const double p1 = se.playheadPos();
                        ::rms (proc, 3); se.tickNow();
                        const double p2 = se.playheadPos();
                        auto kh = kit.getKitForGui();
                        const double s0 = kh->rows[r0][0].start, e0 = s0 + kh->rows[r0][0].len;
                        auto img3 = se.createComponentSnapshot (se.getLocalBounds(), true, 2.f);
                        juce::File ppng (png.getSiblingFile ("slice_playhead.png"));
                        ppng.deleteFile();
                        if (auto os = ppng.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img3, *os); }
                        ::rms (proc, 80); se.tickNow();
                        const double p3 = se.playheadPos();
                        check (before < 0.0 && p1 > s0 && p1 < e0 && p2 > p1 && p3 < 0.0,
                               "slice edit: the playhead shows where the slice plays (" + juce::String (p1 - s0, 0) + " > " + juce::String (p2 - s0, 0) + " samples in, then gone: " + juce::String (p3, 0) + ")");
                    }
                    {
                        // SET START / SET END: lit, a click in the view puts that marker there
                        auto v = se.viewArea();
                        se.setStartButton().setToggleState (true, juce::sendNotificationSync);
                        const juce::Point<float> at (v.getX() + v.getWidth() * 0.1f, v.getCentreY());
                        auto click = [&] (juce::Point<float> pt)
                        {
                            juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), pt, {}, 1.f, 0.f, 0.f, 0.f, 0.f, &se, &se,
                                                 juce::Time::getCurrentTime(), pt, juce::Time::getCurrentTime(), 1, false);
                            se.mouseDown (me); se.mouseUp (me);
                        };
                        const double s0 = kit.getKitForGui()->rows[r0][0].start, e0 = s0 + kit.getKitForGui()->rows[r0][0].len;
                        click (at);
                        auto ka = kit.getKitForGui();
                        const double s1 = ka->rows[r0][0].start, e1 = s1 + ka->rows[r0][0].len;
                        se.setEndButton().setToggleState (true, juce::sendNotificationSync);
                        // just right of the start (nearer the start than the end): only SET END moves the end there
                        const juce::Point<float> at2 (se.xOf (s1 + (e1 - s1) * 0.2), v.getCentreY());
                        click (at2);
                        auto kb2 = kit.getKitForGui();
                        const double s2 = kb2->rows[r0][0].start, e2 = s2 + kb2->rows[r0][0].len;
                        check (s1 < s0 && std::abs (e1 - e0) < 1.0 && std::abs (s2 - s1) < 1.0 && e2 < e1 && e2 > s1 && ! se.setStartButton().getToggleState()
                                   && se.setEndButton().getToggleState(),
                               "SET START: a click puts the start there (end stays); SET END: a click puts the end there (start stays); one lit at a time");
                        auto img3 = se.createComponentSnapshot (se.getLocalBounds(), true, 2.f);
                        juce::File e3 (png.getSiblingFile ("slice_edit_set.png"));
                        e3.deleteFile();
                        if (auto os = e3.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img3, *os); }
                    }
                    {
                        // TEMPO FIT: a slice at fit 2 (master twice the track's tempo) lasts half as long; PIT +12 at fit 1
                        // lasts as long as at PIT 0 (the pitch moves, the time does not)
                        proc.setSliceEdit (0, r0, 0, -1.0, -1.0, 0.f, 1.f);
                        auto kk = kit.getKitForGui();
                        const int n = (int) (2.0 * sr);
                        auto lenOf = [&] (double fit, float pit)
                        {
                            bd::RowEngine re;
                            re.prepareFx (sr, n);
                            re.fit = fit;
                            re.bandOn = false;
                            bd::RowSettings rs1;
                            rs1.pitch.store (pit);
                            std::vector<float> L ((size_t) n, 0.f), R ((size_t) n, 0.f), a ((size_t) n), b ((size_t) n);
                            re.render (*kk, r0, rs1, L.data(), R.data(), n, sr, 0.125 * sr, 1.f, 1.f, { 0 }, { 0 | (bd::defVel << 8) }, a.data(), b.data());
                            int last = 0;
                            for (int i = 0; i < n; ++i) if (std::abs (L[(size_t) i]) > 1.0e-4f) last = i;
                            return (double) last;
                        };
                        const double l1 = lenOf (1.0, 0.f), l2 = lenOf (2.0, 0.f), lp = lenOf (1.0, 12.f);
                        check (l1 > 0.0 && std::abs (l2 / l1 - 0.5) < 0.08 && std::abs (lp / l1 - 1.0) < 0.08,
                               "TEMPO FIT: x2 tempo = half as long (" + juce::String (l2 / juce::jmax (1.0, l1), 2) + "); PIT +12 keeps the length ("
                               + juce::String (lp / juce::jmax (1.0, l1), 2) + ")");
                        kit.fitOn.store (true); kit.trackBpm.store (100.f);
                        check (std::abs (kit.fitFor (125.0) - 1.25) < 1.0e-6, "TEMPO FIT under SYNC: track 100, master 125 = x1.25");
                        kit.fitOn.store (false);
                        check (kit.fitFor (125.0) == 1.0, "TEMPO FIT off without SYNC");
                    }
                    proc.setSliceEdit (0, r0, 0, -1.0, -1.0, 0.f, 1.f);
                    auto k6 = kit.getKitForGui();
                    check (std::abs (k6->rows[r0][0].len - h0.len) < 1.0 && ! k6->rows[r0][0].edited()
                               && proc.apvts.state.getProperty (proc.sliceEditsKey (0)).toString().isEmpty(), "slice edit: all back to the cut");
                    kb = k6;
                }
            }
            {
                // BANK BROWSER (in a scratch bank folder): saved slices and favourites are listed, a click plays the preview
                auto tmpBank = png.getSiblingFile ("bank_test");
                tmpBank.deleteRecursively();
                setenv ("SIIQ_BANK_DIR", tmpBank.getFullPathName().toRawUTF8(), 1);
                auto f0 = proc.saveSliceToBank (0, r0, 0, false);
                const bool two = kb->rows[r0].size() > 1;
                if (two) proc.saveSliceToBank (0, r0, 1, true);
                {
                    ui::BankBrowser bb (proc);
                    check (bb.numAll() == (two ? 2 : 1) && bb.numFav() == (two ? 1 : 0), "bank browser lists the saved slices and the favourite once each");
                    bb.showFavourites (true);
                    check (bb.numShown() == (two ? 1 : 0), "bank browser FAVOURITES shows only favourites");
                    bb.showFavourites (false);
                    auto img = bb.createComponentSnapshot (bb.getLocalBounds(), true, 1.f);
                    juce::File bpng (png.getSiblingFile ("bank_browser.png"));
                    bpng.deleteFile();
                    if (auto os = bpng.createOutputStream()) { juce::PNGImageFormat pf; pf.writeImageToStream (img, *os); }
                    proc.previewBankFile (f0);
                    rms (proc, 1);
                    check (proc.uiBankPreview.load() > 0.f, "bank preview plays (" + juce::String (proc.uiBankPreview.load(), 3) + ")");
                }
                proc.previewBankFile ({});
                unsetenv ("SIIQ_BANK_DIR");
                tmpBank.deleteRecursively();
            }
            auto bf = proc.sliceBankFile (0, r0, 0, false), ff = proc.sliceBankFile (0, r0, 0, true);
            check (bf.getParentDirectory().getFileName() == proc.bankSongName (0) && bf.getParentDirectory().getParentDirectory().getFileName() == bd::rowTitle (r0)
                       && bf.getFileName().startsWith (proc.bankSongName (0) + " - " + bd::rowTitle (r0) + " 01")
                       && ff.getParentDirectory().getParentDirectory().getParentDirectory().getFileName() == "Favourites",
                   "slice bank files go to <Category>/<Song>/ (favourites under Favourites/)");
        }
        {
            // export menu: loops are the pattern's length; MIDI has the pattern's notes; track loops cut on the grid
            using EK = MeltdeckProcessor::ExportKind;
            auto lenOf = [&] (const juce::String& path) -> double
            {
                std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (path)));
                return r != nullptr ? (double) r->lengthInSamples / r->sampleRate : -1.0;
            };
            const double loopSecs = proc.kitSteps (0) * 0.25 * 60.0 / proc.uiBpm.load();
            auto kw = proc.exportDeck (0, EK::kitWav);
            check (kw.size() == 1 && std::abs (lenOf (kw[0]) - loopSecs) < 0.001, "export: kit loop WAV is the pattern's length");
            auto km = proc.exportDeck (0, EK::kitMp3);
            check (km.size() == 1 && juce::File (km[0]).existsAsFile() && juce::File (km[0]).getSize() > 1000, "export: kit loop MP3 (" + juce::File (km[0]).getFileExtension() + ")");
            auto mid = proc.exportDeck (0, EK::kitMidi);
            int noteOns = 0, steps = 0;
            for (int r = 0; r < bd::numRows; ++r) for (int st = 0; st < proc.kitSteps (0); ++st) steps += kit.hitAt (kit.editPat.load(), r, st) > 0 ? 1 : 0;
            if (mid.size() == 1)
            {
                juce::MidiFile mf; juce::FileInputStream in ((juce::File (mid[0])));
                if (mf.readFrom (in))
                    for (int t = 0; t < mf.getNumTracks(); ++t)
                        for (auto* ev : *mf.getTrack (t)) noteOns += ev->message.isNoteOn() ? 1 : 0;
            }
            check (mid.size() == 1 && noteOns == steps && steps > 0, "export: MIDI has one note per lit step (" + juce::String (noteOns) + " / " + juce::String (steps) + ")");
            auto rows = proc.exportDeck (0, EK::kitRows);
            check (rows.size() >= 2, "export: one WAV per row with notes (" + juce::String (rows.size()) + ")");
            {
                // KIT DRAG OUT options: A -> D in one file, A - D separate (time-stamped), wet / dry, FX tail, trim
                const int pA = kit.editPat.load(), pB = (pA + 1) % bd::numPats;
                bool hadB = kit.patternHasNotes (pB);
                if (! hadB) kit.setStep (pB, bd::kick, 0, 1);
                const double rate = proc.getSampleRate(), spStep = 0.25 * 60.0 / proc.uiBpm.load() * rate;
                int sumSteps = 0, nPats = 0, stepsBeforeSecond = -1;
                for (int q = 0; q < bd::numPats; ++q)
                    if (kit.patternHasNotes (q)) { if (nPats == 1) stepsBeforeSecond = sumSteps; sumSteps += kit.patSteps (q); ++nPats; }
                const auto saved = proc.kitOutOptions (0);
                auto readOne = [&] (const juce::String& path, juce::int64& tref, int& cues) -> double
                {
                    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (path)));
                    if (r == nullptr) return -1.0;
                    tref = r->metadataValues.getValue (juce::WavAudioFormat::bwavTimeReference, "-1").getLargeIntValue();
                    cues = r->metadataValues.getValue ("NumCuePoints", "0").getIntValue();
                    return (double) r->lengthInSamples;
                };
                MeltdeckProcessor::KitOut o;
                o.pats = 1; proc.setKitOutOptions (0, o);
                auto chainF = proc.exportDeck (0, EK::kitWav);
                juce::int64 tr = -1; int cues = 0;
                const double chainLen = chainF.size() == 1 ? readOne (chainF[0], tr, cues) : -1.0;
                check (chainF.size() == 1 && std::abs (chainLen - sumSteps * spStep) <= 2.0 && cues == nPats && tr == 0,
                       "kit drag out A->D in one file: the patterns back to back (" + juce::String (nPats) + " patterns, "
                       + juce::String (chainLen / rate, 2) + " s, " + juce::String (cues) + " cue markers)");
                o.pats = 2; proc.setKitOutOptions (0, o);
                auto sep = proc.exportDeck (0, EK::kitWav);
                juce::int64 tr2 = -1; int c2 = 0;
                if (sep.size() >= 2) readOne (sep[1], tr2, c2);
                check (sep.size() == nPats && std::abs ((double) tr2 - stepsBeforeSecond * spStep) <= 1.0,
                       "kit drag out A-D separate: one file per pattern, each stamped with its place (" + juce::String (sep.size()) + " files, 2nd at "
                       + juce::String ((double) tr2 / rate, 3) + " s)");
                // wet / dry / tail: a big reverb on the kick
                const float rv = kit.rs[bd::kick].rev.load();
                kit.rs[bd::kick].rev.store (0.9f);
                o.pats = 0; o.wet = true; o.tail = true; proc.setKitOutOptions (0, o);
                auto wetT = proc.renderKitFiles (0, 1 << bd::kick, "kick");
                o.tail = false; proc.setKitOutOptions (0, o);
                auto wetC = proc.renderKitFiles (0, 1 << bd::kick, "kick");
                o.wet = false; proc.setKitOutOptions (0, o);
                auto dryC = proc.renderKitFiles (0, 1 << bd::kick, "kick");
                o.wet = true; o.tail = true; o.trim = true; proc.setKitOutOptions (0, o);
                auto trimT = proc.renderKitFiles (0, 1 << bd::kick, "kick");
                kit.rs[bd::kick].rev.store (rv);
                juce::int64 t0 = 0; int cc = 0;
                const double lT = wetT.size() == 1 ? readOne (wetT[0], t0, cc) : -1, lC = wetC.size() == 1 ? readOne (wetC[0], t0, cc) : -1;
                juce::int64 tTrim = -1;
                const double lTrim = trimT.size() == 1 ? readOne (trimT[0], tTrim, cc) : -1;
                const double loopLen = kit.patSteps (pA) * spStep;
                check (std::abs (lC - loopLen) <= 2.0 && lT > loopLen + 0.2 * rate, "WET + tail rings past the loop end (" + juce::String (lT / rate, 2)
                       + " s vs loop " + juce::String (loopLen / rate, 2) + " s); without the tail it is the loop length");
                auto rmsOf = [&] (const juce::String& path)
                {
                    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (path)));
                    if (r == nullptr) return -1.0;
                    juce::AudioBuffer<float> b (2, (int) r->lengthInSamples);
                    r->read (&b, 0, b.getNumSamples(), 0, true, true);
                    return (double) b.getRMSLevel (0, 0, b.getNumSamples());
                };
                const double rw = wetC.size() == 1 ? rmsOf (wetC[0]) : -1, rd2 = dryC.size() == 1 ? rmsOf (dryC[0]) : -1;
                check (rd2 > 0.0 && std::abs (rw - rd2) > rd2 * 0.05, "DRY drags the kick without its reverb (rms " + juce::String (rd2, 4) + " vs wet " + juce::String (rw, 4) + ")");
                check (lTrim > 0 && lTrim <= lT && tTrim >= 0, "TRIM cuts the silence and moves the time stamp (" + juce::String (lTrim / rate, 2) + " s, starts at "
                       + juce::String ((double) tTrim / rate, 3) + " s)");
                proc.setKitOutOptions (0, saved);
                if (! hadB) kit.setStep (pB, bd::kick, 0, 0);
                for (auto& f : { chainF, sep, wetT, wetC, dryC, trimT }) for (auto& x : f) juce::File (x).deleteFile();
            }
            auto tl = proc.exportDeck (0, EK::trackWav);
            const double bars = proc.kitSteps (0) / 16.0;
            check (tl.size() == 1 && lenOf (tl[0]) > bars * 4.0 * 60.0 / 200.0 && lenOf (tl[0]) < bars * 4.0 * 60.0 / 60.0, "export: track loop WAV ("
                   + juce::String (lenOf (tl.isEmpty() ? juce::String() : tl[0]), 2) + " s for " + juce::String (bars) + " bars)");
            for (auto& f : { kw, km, mid, rows, tl }) for (auto& x : f) juce::File (x).deleteFile();
        }
        {
            // sessions: save, change, load back; a fresh deck is empty
            auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siiq_test.siiq");
            const auto bdir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siiq_backups_test");
            bdir.deleteRecursively();
            MeltdeckProcessor::backupsRootOverride = bdir;
            kit.rs[bd::kick].vol.store (0.33f);
            check (proc.saveSession (f) && f.existsAsFile(), "session saves to a file");
            const auto keepAuto = proc.autosaveFile;
            proc.autosaveFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siiq_auto.siiq");
            kit.rs[bd::kick].vol.store (0.9f);
            check (proc.loadSession (f) && std::abs (kit.rs[bd::kick].vol.load() - 0.33f) < 1e-4 && proc.getDeck (0).getSampleForGui() != nullptr,
                   "session loads back (track and kit settings)");
            {
                // right after opening, the kit is still being broken down again: a save in that time must keep its patterns
                juce::MemoryBlock mb; proc.getStateInformation (mb);
                auto sx = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
                const auto st = sx != nullptr ? sx->toString() : juce::String();
                check (st.contains ("kitPat0") && st.contains ("kitFile"), "a save while the kit rebuilds keeps the kit patterns (source " + juce::String ((int) kit.sourceFile.isNotEmpty()) + ", kit state "
                       + juce::String (kit.uiState.load()) + ")");
            }
            pump (50);
            proc.freshDeck (1);
            check (proc.getDeck (1).getSampleForGui() == nullptr && proc.getKit (1).getKitForGui() == nullptr, "fresh deck is empty");
            setParam (proc, Params::d (0, "wrap"), 1.f);
            if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
            rms (proc, 10);
            {
                // autosave is a safety net: it writes on change only, through a temp file; backups keep older versions
                check (proc.autosave (true) && proc.autosaveFile.existsAsFile(), "autosave writes the session");
                const auto t0 = proc.lastSaveTime;
                juce::Thread::sleep (20);
                proc.autosave();
                const bool skipped = proc.lastSaveTime == t0;
                kit.rs[bd::kick].pitch.store (3.f);
                proc.autosave();
                const bool wrote = proc.lastSaveTime != t0;
                auto back = juce::XmlDocument::parse (proc.autosaveFile);
                check (skipped && wrote && back != nullptr, "autosave writes only when the session changed, and the file reads back whole (" + juce::String ((int) skipped) + juce::String ((int) wrote) + juce::String ((int) (back != nullptr)) + ")");
                auto tmps = proc.autosaveFile.getParentDirectory().findChildFiles (juce::File::findFiles, false, "siiq_auto*temp*");
                check (tmps.isEmpty(), "a safe save leaves no temporary file");
                const int n0 = bdir.findChildFiles (juce::File::findFiles, true, "*.siiq").size();   // loadSession made one
                kit.rs[bd::kick].pitch.store (-2.f);
                const bool b1 = proc.backup ("test");
                const bool b2 = proc.backup ("test");                       // the same state again: no new file
                kit.rs[bd::kick].pitch.store (1.f);
                const bool b3 = proc.backup ("dice", true);                 // under 20 s since the last: skipped
                const int n1 = bdir.findChildFiles (juce::File::findFiles, true, "*.siiq").size();
                check (n0 >= 1 && b1 && b2 && ! b3 && n1 == n0 + 1, "backups: one per change, before open too, quick repeats rate-limited ("
                       + juce::String (n0) + " -> " + juce::String (n1) + ")");
                kit.rs[bd::kick].pitch.store (0.f);
            }
            MeltdeckProcessor::backupsRootOverride = juce::File();
            bdir.deleteRecursively();
            f.deleteFile(); proc.autosaveFile.deleteFile(); proc.autosaveFile = keepAuto;
            kit.rs[bd::kick].vol.store (1.f);
        }
        setParam (proc, Params::d (0, "loopVol"), 1.f);
        setParam (proc, Params::d (0, "kit"), 0.f);

        // routing: deck 1 -> deck 2 means deck 2's mute silences deck 1; loops fall back to master
        setParam (proc, Params::d (1, "mute"), 0.f);
        setParam (proc, Params::d (0, "route"), 2.f);
        check (proc.routeOf (0) == 1, "deck 1 routed into deck 2");
        setParam (proc, Params::d (1, "route"), 1.f);
        check (proc.routeOf (0) == -1 && proc.routeOf (1) == -1, "a routing loop falls back to master");
        setParam (proc, Params::d (1, "route"), 0.f);
        setParam (proc, Params::d (0, "route"), 0.f);
        setParam (proc, Params::d (0, "route"), 0.f);
        setParam (proc, Params::d (0, "route"), 2.f);
        setParam (proc, Params::d (0, "route"), 2.f);
        check (proc.routeOf (0) == 1, "route stays after clearing the loop");
        rms (proc, 4);
        const double routed = rms (proc, 30);
        setParam (proc, Params::d (1, "mute"), 1.f);
        rms (proc, 4);
        const double destMuted = rms (proc, 30);
        check (routed > 1.0e-3 && destMuted < routed * 0.05, "a routed deck goes through its destination (dest muted -> silent)");
        setParam (proc, Params::d (0, "route"), 0.f);
        rms (proc, 4);
        check (rms (proc, 30) > 1.0e-3, "back to master: heard again");

        for (int d = 1; d < Params::numDecks; ++d) setParam (proc, Params::d (d, "mute"), 0.f);
        // for the snapshot: deck 1's kit on, deck 3 routed into deck 2 (a cable)
        setParam (proc, Params::d (0, "kit"), 1.f);
        setParam (proc, Params::d (2, "route"), 2.f);
    }

    // UI snapshots, one per skin. Deck 1 gets a pile of effects so Meltdown has something to melt.
    for (auto id : { "loop", "glitch", "chop", "tdist", "rev" }) setParam (proc, Params::d (0, id), 1.f);
    setParam (proc, Params::d (0, "glitchAmt"), 1.f); setParam (proc, Params::d (0, "glitchMode"), 1.f);
    setParam (proc, "ml_on", 1.f); setParam (proc, Params::targetID (3, 0), 0.f); setParam (proc, Params::targetID (3, 1), 1.f);
    setParam (proc, "rv_on", 1.f); setParam (proc, Params::targetID (6, 0), 0.f); setParam (proc, Params::targetID (6, 1), 1.f);
    setParam (proc, "fz_on", 1.f); setParam (proc, Params::targetID (4, 0), 0.f); setParam (proc, Params::targetID (4, 2), 1.f);
    setParam (proc, Params::d (0, "seq"), 1.f);
    setMask (proc.getDeck (0), Params::laneStutter, 0x1010);
    setMask (proc.getDeck (0), Params::laneGlitch, 0x4444);
    setMask (proc.getDeck (0), Params::laneChop, 0x0303);
    proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
    // the Cockpit UI (archived skins are no longer snapshotted)
    const char* skinNames[] { "cockpit" };
    for (int sk = 0; sk < 1; ++sk)
    {
        // show a few different pages: deck 1 sequencer, deck 2 glitch, deck 3 stutter
        proc.apvts.state.setProperty ("focus0", 8, nullptr);   // deck 1: the KIT page
        proc.apvts.state.setProperty ("focus1", 4, nullptr);
        proc.apvts.state.setProperty ("focus2", 2, nullptr);
        proc.apvts.state.setProperty ("focus3", 7, nullptr);   // deck 4: finger-drum pads page
        proc.apvts.state.setProperty ("seqLane0", (int) Params::laneChop, nullptr);   // deck 1 strip: an effect lane
        { auto& d4 = proc.getDeck (3); const int pat[] { 1, 0, 0, 3, 0, 0, 5, 0, 2, 0, 7, 0, 1, 0, 6, 4 };
          for (int st = 0; st < 32; ++st) d4.seqSlice[st].store ((int8_t) pat[st % 16]);
          setParam (proc, Params::d (3, "seq"), 1.f); setParam (proc, Params::d (3, "seqLen"), 2.f); }
        proc.apvts.state.setProperty ("keys", true, nullptr);
        setParam (proc, Params::d (3, "pads"), 1.f);
        setParam (proc, Params::d (3, "sliceMode"), 2.f);
        setParam (proc, "keysLeft", 3.f);
        setParam (proc, Params::d (3, "hitLen"), 6.f);
        proc.sendCommand (MeltdeckProcessor::CmdType::CueDown, 3, 2);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (MeltdeckEditor::designW, MeltdeckEditor::designH);
        for (int i = 0; i < 20; ++i)
        {
            // twiddle a few knobs like a user would, so the skins' reactive animations show
            setParam (proc, Params::d (1, "gain"), 0.5f + 0.4f * (float) std::sin (i * 0.7));
            setParam (proc, Params::d (2, "pitch"), (float) (i % 7) - 3.f);
            setParam (proc, "pd_semi", (float) (i % 9) - 4.f);
            rms (proc, 4); pump (33);
        }
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto out = sk == 0 ? png : png.getSiblingFile (png.getFileNameWithoutExtension() + "_" + skinNames[sk] + ".png");
        out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (img, os);
        check (out.existsAsFile(), juce::String ("UI snapshot (") + skinNames[sk] + ") " + out.getFileName());
        if (sk == 0)
        {
            // RIGHT-CLICK = MENUS ONLY: the guard takes a right-click on a switch or a knob (it opens their menu, the
            // value stays); parts with their own menu (a hot cue) get it themselves
            ed->setVisible (true);   // (as in the app: parts are found under the mouse only in a visible window)
            ui::RightClickGuard* guard = nullptr;
            for (auto* c : ed->getChildren()) if (auto* g = dynamic_cast<ui::RightClickGuard*> (c)) guard = g;
            std::function<juce::Component* (juce::Component*, std::function<bool (juce::Component*)>)> find;
            find = [&] (juce::Component* c, std::function<bool (juce::Component*)> f) -> juce::Component*
            {
                if ((c != ed.get() && ! c->isVisible()) || c->getWidth() <= 0) return nullptr;
                if (f (c)) return c;
                for (auto* ch : c->getChildren()) if (auto* r = find (ch, f)) return r;
                return nullptr;
            };
            auto* pcQ = dynamic_cast<ui::ParamControl*> (find (ed.get(), [] (juce::Component* c) { auto* p = dynamic_cast<ui::ParamControl*> (c); return p != nullptr && p->isToggle() && p->pid == Params::d (0, "quant"); }));
            auto* knob = find (ed.get(), [] (juce::Component* c) { return dynamic_cast<ui::Knob*> (c) != nullptr; });
            auto* cue = find (ed.get(), [] (juce::Component* c) { return dynamic_cast<ui::CuePad*> (c) != nullptr; });
            bool ok = guard != nullptr && pcQ != nullptr && knob != nullptr && cue != nullptr;
            if (ok)
            {
                auto at = [&] (juce::Component* c) { return ed->getLocalPoint (c, c->getLocalBounds().getCentre()); };
                const float q0 = proc.apvts.getRawParameterValue (Params::d (0, "quant"))->load();
                const auto pq = at (pcQ->getButton());
                juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), pq.toFloat(), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier),
                                     1.f, 0.f, 0.f, 0.f, 0.f, guard, guard, juce::Time::getCurrentTime(), pq.toFloat(), juce::Time::getCurrentTime(), 1, false);
                guard->mouseDown (me);
                pump (20);
                const float q1 = proc.apvts.getRawParameterValue (Params::d (0, "quant"))->load();
                ok = guard->takes (pq) && guard->takes (at (knob)) && ! guard->takes (at (cue)) && q0 == q1;
                if (! ok) std::cout << "  rc: " << guard->takes (pq) << guard->takes (at (knob)) << guard->takes (at (cue)) << " q " << q0 << " " << q1
                                    << " target " << (guard->targetAt (pq) ? typeid (*guard->targetAt (pq)).name() : "none") << "\n";
                juce::PopupMenu::dismissAllActiveMenus();
            }
            if (! ok) std::cout << "  rc: guard " << (guard != nullptr) << " q " << (pcQ != nullptr) << " k " << (knob != nullptr) << " c " << (cue != nullptr) << "\n";
            check (ok, "RIGHT-CLICK: a switch and a knob only get a menu (QUANT stays); a hot cue opens its own menu");
        }
        {
            // Skinny Cream (daylight) snapshot from a second editor
            proc.apvts.state.setProperty ("daylight", true, nullptr);
            std::unique_ptr<juce::AudioProcessorEditor> ed2 (proc.createEditor());
            ed2->setSize (MeltdeckEditor::designW, MeltdeckEditor::designH);
            for (int i = 0; i < 6; ++i) { rms (proc, 4); pump (33); }
            auto img2 = ed2->createComponentSnapshot (ed2->getLocalBounds(), true, 1.0f);
            auto out2 = png.getSiblingFile (png.getFileNameWithoutExtension() + "_cream.png");
            out2.deleteFile();
            { juce::FileOutputStream os2 (out2); juce::PNGImageFormat().writeImageToStream (img2, os2); }
            check (out2.existsAsFile() && img2.getPixelAt (img2.getWidth() - 4, 4).getBrightness() > 0.7f, "Skinny Cream snapshot is light");
            ed2.reset();
            proc.apvts.state.setProperty ("daylight", false, nullptr);
            ui::ck::setDaylight (false);
        }
        if (sk == 0)
        {
            // compact card: CUES <-> SEQ switches the pad row to the sequence tabs; a tab picks that pattern
            std::function<juce::TextButton* (juce::Component*, const juce::String&)> findBtn = [&] (juce::Component* c, const juce::String& t) -> juce::TextButton*
            {
                if (! c->isVisible() && c != ed.get()) return nullptr;
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getWidth() > 0 && b->getButtonText() == t) return b;
                for (auto* ch : c->getChildren()) if (auto* r = findBtn (ch, t)) return r;
                return nullptr;
            };
            auto* modeBtn = findBtn (ed.get(), "CUES");
            juce::TextButton* tabB = nullptr;
            int deckOf = -1;
            if (modeBtn != nullptr)
            {
                modeBtn->triggerClick();
                pump (60);
                tabB = findBtn (modeBtn->getParentComponent(), "B");
            }
            float kitWas[Params::numDecks];   // a tab click turns KIT ON: put it back after
            for (int d = 0; d < Params::numDecks; ++d) kitWas[d] = proc.apvts.getRawParameterValue (Params::d (d, "kit"))->load();
            int befores[Params::numDecks];
            for (int d = 0; d < Params::numDecks; ++d) { proc.getKit (d).selectPattern (0, false); befores[d] = 0; }
            const int before = 0;
            if (tabB != nullptr) { tabB->triggerClick(); pump (60); }
            for (int d = 0; d < Params::numDecks; ++d) if (proc.getKit (d).editPat.load() != befores[d]) deckOf = d;
            check (modeBtn != nullptr && tabB != nullptr && deckOf >= 0 && proc.getKit (deckOf).editPat.load() == 1,
                   "card: CUES -> SEQ shows the sequence tabs; clicking B picks pattern B (mode " + juce::String ((int) (modeBtn != nullptr)) + " tab " + juce::String ((int) (tabB != nullptr)) + " deck " + juce::String (deckOf) + ", was " + juce::String (before) + ")");
            if (deckOf >= 0) proc.getKit (deckOf).selectPattern (juce::jmax (0, before), false);
            for (int d = 0; d < Params::numDecks; ++d) setParam (proc, Params::d (d, "kit"), kitWas[d]);
            if (modeBtn != nullptr) { modeBtn->triggerClick(); pump (60); }
            // cables bend away from the mouse: nothing of the cable is left inside the ring
            if (auto* me = dynamic_cast<MeltdeckEditor*> (ed.get()))
            {
                const juce::Point<float> a (100.f, 100.f), b (100.f, 400.f), m (180.f, 250.f);
                auto p = me->testBentCable (a, b, m);
                float closest = 1.0e9f;
                juce::PathFlatteningIterator it (p);
                while (it.next()) closest = juce::jmin (closest, juce::Point<float> (it.x2, it.y2).getDistanceFrom (m));
                juce::Point<float> st; p.getNearestPoint (a, st);
                check (closest > 60.f && st.getDistanceFrom (a) < 0.5f, "cables bend around the mouse (closest " + juce::String (closest, 1) + " px), the sockets stay put");
            }
            // FX RACK: a chain on MAIN and on a deck changes the sound; devices move with their settings; a session keeps them
            if (auto* me = dynamic_cast<MeltdeckEditor*> (ed.get()))
            {
                const double dry = rms (proc, 150);
                proc.rackSet (0, 0, rk::utility);
                proc.setRackParam (0, 0, "k1", 0.f);   // GAIN -24 dB
                rms (proc, 20);
                const double low = rms (proc, 150);
                proc.rackSet (0, 0, -1);
                // a chain on every deck (whichever decks play here): FILTER (high pass at 18 kHz), then UTILITY -24 dB
                for (int b = 1; b < rk::numBuses; ++b)
                {
                    proc.rackSet (b, 0, rk::filter); proc.setRackParam (b, 0, "k1", 1.f); proc.setRackParam (b, 0, "k3", 1.f);
                    proc.rackSet (b, 1, rk::utility); proc.setRackParam (b, 1, "k1", 0.f);
                }
                rms (proc, 20);
                const double lp = rms (proc, 150);
                for (int b = 1; b < rk::numBuses; ++b) proc.rackClear (b);
                rms (proc, 20);
                const double back = rms (proc, 150);
                check (low < dry * 0.12 && lp < dry * 0.05 && std::abs (back - dry) < dry * 0.3,
                       "FX RACK: UTILITY -24 dB on MAIN (" + juce::String (low / dry, 3) + "x), FILTER + UTILITY on the decks (" + juce::String (lp / dry, 3) + "x), out again (" + juce::String (back / dry, 3) + "x)");
                proc.rackSet (2, 0, rk::filter); proc.setRackParam (2, 0, "k1", 0.2f);
                proc.rackSet (2, 1, rk::reverb); proc.setRackParam (2, 1, "k1", 0.9f);
                proc.rackSet (2, 2, rk::eq);
                proc.rackMove (2, 1, 0);
                const bool moved = proc.rack.typeAt (2, 0) == rk::reverb && proc.rack.typeAt (2, 1) == rk::filter && std::abs (proc.rackParam (2, 0, "k1") - 0.9f) < 0.01f
                                   && std::abs (proc.rackParam (2, 1, "k1") - 0.2f) < 0.01f;
                proc.rackCopyBus (2, 3);
                const bool copied = proc.rack.typeAt (3, 0) == rk::reverb && proc.rack.typeAt (3, 2) == rk::eq && std::abs (proc.rackParam (3, 0, "k1") - 0.9f) < 0.01f;
                proc.setRackParam (3, 0, "k1", 0.3f);
                const bool own = std::abs (proc.rackParam (2, 0, "k1") - 0.9f) < 0.01f;
                for (auto id : { "pd_on", "ds_on", "gt_on", "ml_on", "fz_on", "pp_on", "rv_on", "mb_on" }) setParam (proc, id, 0.f);   // (an old unit left on would move into the rack)
                juce::MemoryBlock mb; proc.getStateInformation (mb);
                proc.rackClear (2); proc.rackClear (3);
                proc.setStateInformation (mb.getData(), (int) mb.getSize());
                const bool kept = proc.rack.typeAt (2, 0) == rk::reverb && proc.rack.typeAt (2, 2) == rk::eq && proc.rack.typeAt (3, 1) == rk::filter
                                  && std::abs (proc.rackParam (3, 0, "k1") - 0.3f) < 0.01f;
                check (moved && copied && own && kept, juce::String ("FX RACK: reorder keeps settings ") + (moved ? "ok" : "NO") + ", copy to a bus " + (copied ? "ok" : "NO")
                       + ", copies have their own knobs " + (own ? "ok" : "NO") + ", session keeps the chains " + (kept ? "ok" : "NO"));
                // the drawer: open it, the decks become MiniDecks, + FX adds a row; close it, the decks come back
                me->setRackOpen (true);
                for (int i = 0; i < 12; ++i) pump (40);
                auto* rd = me->getRackDrawer();
                int minisShown = 0, stripsShown = 0;
                for (auto* c : rd->getParentComponent()->getChildren())
                    if (dynamic_cast<ui::MiniDeck*> (c) != nullptr && c->isVisible()) ++minisShown;
                for (int z = ui::zDeck; z < ui::numZones; ++z) if (me->box (z).isVisible()) ++stripsShown;   // every container under the top bar
                rd->setBus (2);
                rd->addDevice (rk::chorus);
                for (int i = 0; i < 3; ++i) pump (40);
                int rows = 0;
                std::function<void (juce::Component*)> countRows = [&] (juce::Component* c) { if (dynamic_cast<ui::RackDrawer::Row*> (c)) ++rows; for (auto* ch : c->getChildren()) countRows (ch); };
                countRows (rd);
                const bool inPlace = rd->isVisible() && rd->getBottom() <= rd->getParentComponent()->getHeight() && rd->getY() > 100;
                {
                    rd->addDevice (rk::filter); rd->addDevice (rk::reverb);
                    // the picture: MAIN (it has the test track) with DISTORT and GATE, so the live views move
                    rd->setBus (0);
                    if (proc.rack.used[0].load() == 0) { rd->addDevice (rk::distort); rd->addDevice (rk::gate); proc.setRackParam (0, 0, "k1", 0.9f); }
                    for (int i = 0; i < 12; ++i) { rms (proc, 4); pump (40); }
                    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                    juce::File out (png.getSiblingFile (png.getFileNameWithoutExtension() + "_rack.png"));
                    out.deleteFile();
                    juce::FileOutputStream os (out);
                    juce::PNGImageFormat().writeImageToStream (img, os);
                }
                rd->setBus (2);
                me->setRackOpen (false);
                for (int i = 0; i < 12; ++i) pump (40);
                int stripsBack = 0;
                for (int z = ui::zDeck; z < ui::numZones; ++z) if (me->box (z).isVisible()) ++stripsBack;
                juce::String types2;
                for (int q = 0; q < rk::numSlots; ++q) types2 << proc.rack.typeAt (2, q) << " ";
                check (minisShown == 4 && stripsShown == 0 && rows == 4 && inPlace && ! rd->isVisible() && stripsBack == 6,
                       "FX RACK drawer: " + juce::String (minisShown) + " MiniDecks, " + juce::String (rows) + " device rows on DECK 2 after + FX, closes back to " + juce::String (stripsBack) + " containers (" + types2 + ")");
                for (int b = 0; b < rk::numBuses; ++b) proc.rackClear (b);
                // the drawer's KIT sub-tabs: a kit bus shows its deck tab lit and its KIT letter lit
                rd->setBus (rk::kitBus (1, 2));
                check (rd->subTab (3).isVisible() && rd->subTab (3).getToggleState() && ! rd->subTab (0).getToggleState() && rd->getBus() == rk::kitBus (1, 2),
                       "FX RACK: DECK 2 > KIT C opens deck 2's third kit bus (" + rk::busName (rd->getBus()) + ")");
                rd->setBus (0);
                check (! rd->subTab (0).isVisible(), "FX RACK: MAIN has no KIT tabs");
            }
            // MACROS: the processor side (links, ranges, toggles, follow) and the panel (8 on screen, one-way scroll)
            {
                proc.macroTick();
                const auto d0 = proc.macroDef (0, 0);
                check (d0.name == "REPEAT" && ! d0.toggle && d0.links.size() == 1 && d0.links[0].pid == Params::d (0, "repLen") && d0.sw.size() == 1
                       && d0.sw[0].pid == Params::d (0, "repeat") && proc.macroDef (0, 7).name == "FILTER" && proc.macroDef (0, 8).links.empty() && proc.macroDef (0, 12).links.empty(),
                       "MACROS: one macro per effect, knob + ON / OFF key, on 1-8 (" + d0.name + " ... " + proc.macroDef (0, 7).name + "), 9-16 are free");
                auto* mp = proc.apvts.getParameter (Params::macroID (0, 12));
                auto* fp = proc.apvts.getParameter (Params::d (0, "filter"));
                auto* pp = proc.apvts.getParameter (Params::d (0, "pan"));
                const float f0 = fp->getValue(), p0 = pp->getValue();
                proc.macroAddLink (0, 12, Params::d (0, "filter"), 0.5f, 1.f);
                proc.macroAddLink (0, 12, Params::d (0, "pan"), 1.f, 0.f);   // inverted
                mp->setValueNotifyingHost (1.f); proc.macroTick();
                const bool full = std::abs (fp->getValue() - 1.f) < 0.01f && pp->getValue() < 0.01f;
                mp->setValueNotifyingHost (0.5f); proc.macroTick();
                const bool half = std::abs (fp->getValue() - 0.75f) < 0.01f && std::abs (pp->getValue() - 0.5f) < 0.01f;
                fp->setValueNotifyingHost (0.6f); proc.macroTick();   // the first target moved by hand: the macro follows, the pan stays
                const bool follow = std::abs (mp->getValue() - 0.2f) < 0.01f && std::abs (pp->getValue() - 0.5f) < 0.01f;
                auto* rp = proc.apvts.getParameter (Params::d (0, "repeat"));
                // a toggle macro (still possible, e.g. in an older session): jumps REPEAT on / off
                proc.macroSetToggle (0, 14, true);
                proc.macroAddLink (0, 14, Params::d (0, "repeat"));
                auto* m1 = proc.apvts.getParameter (Params::macroID (0, 14));
                m1->setValueNotifyingHost (1.f); proc.macroTick();
                const bool togOn = rp->getValue() > 0.5f;
                m1->setValueNotifyingHost (0.f); proc.macroTick();
                const bool togOff = rp->getValue() < 0.5f;
                proc.macroClear (0, 14);
                // the ON / OFF key under REPEAT's knob switches REPEAT itself; the knob still sets the length
                const bool k0 = ! proc.macroIsOn (0, 0);
                proc.macroPress (0, 0);
                const bool k1 = rp->getValue() > 0.5f && proc.macroIsOn (0, 0);
                proc.macroPress (0, 0);
                const bool k2 = rp->getValue() < 0.5f && ! proc.macroIsOn (0, 0);
                check (k0 && k1 && k2, "MACROS: the ON / OFF key under REPEAT turns REPEAT on and off");
                {
                    // a macro with no on / off of its own (FILTER): the key is a bypass, OFF = back to its default, the knob moves nothing
                    auto* m8 = proc.apvts.getParameter (Params::macroID (0, 7));
                    proc.macroResync(); proc.macroTick();
                    m8->setValueNotifyingHost (0.9f); proc.macroTick();
                    const float atOn = fp->getValue();
                    proc.macroPress (0, 7);
                    const bool offOk = ! proc.macroIsOn (0, 7) && std::abs (fp->getValue() - fp->getDefaultValue()) < 0.01f;
                    m8->setValueNotifyingHost (0.2f); proc.macroTick();
                    const bool still = std::abs (fp->getValue() - fp->getDefaultValue()) < 0.01f;
                    proc.macroPress (0, 7); proc.macroTick();
                    const bool back = proc.macroIsOn (0, 7) && std::abs (fp->getValue() - 0.2f) < 0.02f;
                    check (std::abs (atOn - 0.9f) < 0.02f && offOk && still && back, "MACROS: a bypass key (FILTER): OFF = default and the knob moves nothing, ON = the knob again ("
                           + juce::String (fp->getValue(), 2) + ")");
                    m8->setValueNotifyingHost (fp->getDefaultValue()); proc.macroTick();
                }
                {
                    // the old 12 defaults move to the new ones; macros the user changed stay as they are
                    auto oldSet = [&] (int dk)
                    {
                        for (int m = 0; m < Params::numMacros; ++m) proc.macroClear (dk, m);
                        const char* od[][3] { { "REPEAT", "repeat", "1" }, { "REPEAT LEN", "repLen", "" }, { "STUTTER", "stutter", "1" }, { "STUT RATE", "stutRate", "" },
                                              { "CHOP", "chop", "1" }, { "CHOP STEP", "chopRate", "" }, { "GLITCH", "glitch", "1" }, { "CHANCE", "glitchAmt", "" },
                                              { "TIME", "tdist", "1" }, { "TIME DEPTH", "tdDepth", "" }, { "TIME MODE", "tdMode", "" }, { "MASH", "mash", "" } };
                        for (int m = 0; m < 12; ++m) { proc.macroSetName (dk, m, od[m][0]); proc.macroSetToggle (dk, m, *od[m][2] != 0); proc.macroAddLink (dk, m, Params::d (dk, od[m][1])); }
                    };
                    oldSet (1);
                    proc.macroMigrate();
                    const bool moved = proc.macroDef (1, 0).sw.size() == 1 && proc.macroDef (1, 1).name == "STUTTER";
                    oldSet (1);
                    proc.macroSetName (1, 3, "MY RATE");
                    proc.macroMigrate();
                    const bool kept = proc.macroDef (1, 3).name == "MY RATE" && proc.macroDef (1, 0).toggle;
                    check (moved && kept, juce::String ("MACROS: old default macros become the new ones ") + (moved ? "ok" : "NO") + ", changed ones are kept " + (kept ? "ok" : "NO"));
                    proc.macroDefaults (1);
                }
                {
                    // MACRO EDIT: pick an effect (name, knob link, on / off), pick what the knob turns, LOOP / KIT / BOTH
                    ui::MacroEditPanel ep (proc, 0, 13, juce::Colours::orange);
                    int chopIx = -1, rackIx = -1;
                    for (int i = 0; i < (int) ep.fxList.size(); ++i) { if (ep.fxList[(size_t) i].key == "chop") chopIx = i; if (ep.fxList[(size_t) i].key.startsWith ("rk:")) rackIx = i; }
                    ep.pickFx (chopIx);
                    auto d13 = proc.macroDef (0, 13);
                    const bool picked = d13.name == "CHOP" && d13.links.size() == 1 && d13.links[0].pid == Params::d (0, "chopRate") && d13.sw.size() == 1 && d13.sw[0].pid == Params::d (0, "chop");
                    ep.pickKnob (1);
                    d13 = proc.macroDef (0, 13);
                    const bool knobOk = d13.links.size() == 1 && d13.links[0].pid == Params::d (0, "chopLen") && d13.sw.size() == 1;
                    ep.setAudio (1);
                    auto P = [&] (const char* id) { return proc.apvts.getRawParameterValue (Params::d (0, id))->load() > 0.5f; };
                    const bool kitOnly = ep.audioNow() == 1 && ! P ("chopLoop") && P ("chopKit");
                    ep.setAudio (0);
                    const bool loopOnly = ep.audioNow() == 0 && P ("chopLoop") && ! P ("chopKit");
                    ep.setAudio (2);
                    const bool both = ep.audioNow() == 2 && P ("chopLoop") && P ("chopKit");
                    ep.setVisible (true);
                    {
                        auto img = ep.createComponentSnapshot (ep.getLocalBounds(), true, 2.f);
                        juce::File out (png.getSiblingFile (png.getFileNameWithoutExtension() + "_macroedit.png"));
                        out.deleteFile(); juce::FileOutputStream os (out); juce::PNGImageFormat().writeImageToStream (img, os);
                    }
                    ep.clearB.triggerClick();
                    for (int i = 0; i < 100 && ! proc.macroDef (0, 13).links.empty(); ++i) pump (5);
                    const bool cleared = proc.macroDef (0, 13).links.empty() && proc.macroDef (0, 13).name == "MACRO 14";
                    check (chopIx >= 0 && picked && knobOk && kitOnly && loopOnly && both && cleared,
                           juce::String ("MACRO EDIT: pick CHOP ") + (picked ? "ok" : "NO") + ", knob = LENGTH " + (knobOk ? "ok" : "NO") + ", AUDIO KIT / LOOP / BOTH "
                           + (kitOnly && loopOnly && both ? "ok" : "NO") + ", CLEAR " + (cleared ? "ok" : "NO") + " (" + juce::String ((int) ep.fxList.size()) + " effects, rack " + juce::String (rackIx) + ")");
                }
                check (full && half && follow && togOn && togOff, juce::String ("MACROS: a knob sweeps each link's range (inverted too) ") + (full && half ? "ok" : "NO")
                       + ", follows its first target " + (follow ? "ok" : "NO") + ", a toggle macro switches REPEAT " + (togOn && togOff ? "ok" : "NO"));
                juce::MemoryBlock mb; proc.getStateInformation (mb);
                proc.macroClear (0, 12);
                proc.setStateInformation (mb.getData(), (int) mb.getSize());
                check (proc.macroDef (0, 12).links.size() == 2 && std::abs (proc.macroDef (0, 12).links[1].lo - 1.f) < 0.01f, "MACROS: a session keeps the links and their ranges");
                proc.macroDefaults (0);
                fp->setValueNotifyingHost (f0); pp->setValueNotifyingHost (p0);
                proc.macroResync(); proc.macroTick();
                // the panel: on the open deck under the VIS screen, 8 of 16 on screen, scrolls one way
                std::function<ui::MacroPanel* (juce::Component*)> findMp = [&] (juce::Component* c) -> ui::MacroPanel*
                {
                    if (auto* m = dynamic_cast<ui::MacroPanel*> (c); m != nullptr && m->isVisible() && m->getWidth() > 0) return m;
                    for (auto* ch : c->getChildren()) if (ch->isVisible()) if (auto* r = findMp (ch)) return r;
                    return nullptr;
                };
                std::function<void (juce::Component*)> showAll = [&] (juce::Component* c)
                { if (auto* st = dynamic_cast<ui::DeckStrip*> (c)) st->showMacros(); for (auto* ch : c->getChildren()) showAll (ch); };
                showAll (ed.get());
                pump (60);
                auto* panel = findMp (ed.get());
                bool okSide = false, okUp = false;
                int shown = 0;
                if (panel != nullptr)
                {
                    panel->setAxis (0); panel->scrollTo (0, false);
                    for (int m = 0; m < Params::numMacros; ++m) shown += panel->isMacroShown (m) ? 1 : 0;
                    const bool first8 = panel->isMacroShown (0) && panel->isMacroShown (7) && ! panel->isMacroShown (8);
                    panel->scrollTo (panel->maxStep(), false);
                    okSide = first8 && panel->isMacroShown (15) && panel->isMacroShown (8) && ! panel->isMacroShown (0);
                    // the wheel: SIDE takes an up / down wheel as sideways
                    panel->scrollTo (0, false);
                    panel->wheel (0.f, -0.5f);
                    const bool wheel = panel->scrollStep() == 1;
                    panel->setAxis (1); panel->scrollTo (panel->maxStep(), false);
                    okUp = wheel && panel->maxStep() == 2 && panel->isMacroShown (12) && ! panel->isMacroShown (3);
                    panel->setAxis (0); panel->scrollTo (0, false);
                    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                    juce::File out (png.getSiblingFile (png.getFileNameWithoutExtension() + "_macros.png"));
                    out.deleteFile();
                    juce::FileOutputStream os (out);
                    juce::PNGImageFormat().writeImageToStream (img, os);
                    {
                        auto pimg = panel->createComponentSnapshot (panel->getLocalBounds(), true, 2.f);
                        juce::File po (png.getSiblingFile (png.getFileNameWithoutExtension() + "_macropanel.png"));
                        po.deleteFile(); juce::FileOutputStream pos (po); juce::PNGImageFormat().writeImageToStream (pimg, pos);
                    }
                }
                check (panel != nullptr && shown == 8 && okSide && okUp,
                       "MACROS panel " + (panel != nullptr ? panel->getBounds().toString() : juce::String ("missing")) + ": on the open deck, " + juce::String (shown) + " of 16 on screen, SIDE scroll shows 9-16 " + (okSide ? "ok" : "NO") + ", UP / DOWN " + (okUp ? "ok" : "NO"));
            }
            {
                // RIGHT-CLICK SWEEP over the kit page's slice names, arrows and bottom strip: nothing may change
                ui::RightClickGuard* g2 = nullptr;
                for (auto* c : ed->getChildren()) if (auto* g = dynamic_cast<ui::RightClickGuard*> (c)) g2 = g;
                std::function<ui::KitPage* (juce::Component*)> fk = [&] (juce::Component* c) -> ui::KitPage*
                { if (auto* k = dynamic_cast<ui::KitPage*> (c); k != nullptr && k->isVisible() && k->getWidth() > 0) return k;
                  for (auto* ch : c->getChildren()) if (ch->isVisible()) if (auto* r = fk (ch)) return r; return nullptr; };
                auto* kq = fk (ed.get());
                auto& kt2 = proc.getKit (0);
                int bad = 0, tried = 0; juce::String where;
                if (g2 != nullptr && kq != nullptr)
                {
                    auto snap = [&] { juce::String st; for (int r = 0; r < bd::numRows; ++r) st << kt2.rs[r].sel.load() << ","; st << "i" << kq->inspRank(); return st; };
                    const int H = kq->getHeight(), W = kq->getWidth();
                    for (int y = 2; y < H; y += 6)
                        for (int x = 2; x < juce::jmin (W, 420); x += 6)
                        {
                            const auto edp = ed->getLocalPoint (kq, juce::Point<int> (x, y));
                            const auto before = snap();
                            juce::ModifierKeys rm (juce::ModifierKeys::rightButtonModifier);
                            juce::ModifierKeys::currentModifiers = rm;
                            if (g2->takes (edp))
                            {
                                juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), edp.toFloat(), rm, 1.f, 0.f, 0.f, 0.f, 0.f, g2, g2, juce::Time::getCurrentTime(), edp.toFloat(), juce::Time::getCurrentTime(), 1, false);
                                g2->mouseDown (me);
                            }
                            else if (auto* t = g2->targetAt (edp))
                            {
                                const auto lp = t->getLocalPoint (ed.get(), edp).toFloat();
                                juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), lp, rm, 1.f, 0.f, 0.f, 0.f, 0.f, t, t, juce::Time::getCurrentTime(), lp, juce::Time::getCurrentTime(), 1, false);
                                juce::Component::SafePointer<juce::Component> st (t);
                                t->mouseDown (me);
                                if (st != nullptr) t->mouseUp (me);
                            }
                            juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
                            juce::PopupMenu::dismissAllActiveMenus();
                            pump (2);
                            ++tried;
                            if (snap() != before)
                            {
                                if (bad < 15) where << " (" << x << "," << y << " " << before << " -> " << snap() << ")";
                                ++bad;
                                // put it back
                            }
                        }
                }
                check (kq != nullptr && tried > 100 && bad == 0, "RIGHT-CLICK SWEEP: no slice / rank change from a right-click on the kit page (" + juce::String (bad) + " of " + juce::String (tried) + ")" + where);
            }
            // gestures over the waveform: pinch / scroll zoom smoothly, never move the track, and the knob follows
            {
                ui::Waveform* wv = nullptr;
                std::function<void (juce::Component&)> findW = [&] (juce::Component& c) { for (auto* ch : c.getChildren()) { if (auto* q = dynamic_cast<ui::Waveform*> (ch); q != nullptr && wv == nullptr && q->isShowing() == ed->isShowing()) wv = q; if (wv == nullptr) findW (*ch); } };
                findW (*ed);
                check (wv != nullptr, "zoom gestures: a waveform is there");
                if (wv != nullptr)
                {
                    const auto ce = wv->getLocalBounds().getCentre().toFloat();
                    const juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), ce, {}, 0.f, 0.f, 0.f, 0.f, 0.f, wv, wv, {}, ce, {}, 0, false);
                    const double wasZ = wv->zoom;
                    auto spanNow = [&] { double a = 0, b = 0; wv->getView (a, b); return b - a; };
                    auto posNow = [&] { juce::String q; for (int d = 0; d < Params::numDecks; ++d) q << proc.getDeck (d).uiPos.load() << " "; return q; };
                    wv->zoom = 0.0;
                    const auto p0 = posNow(); const double whole = spanNow();
                    double last = whole, biggest = 1.0; bool mono = true;
                    for (int i = 0; i < 200; ++i) { wv->mouseMagnify (me, 1.05f); const double n = spanNow(); mono = mono && n <= last + 1.0; biggest = juce::jmax (biggest, last / n); last = n; }
                    check (mono && wv->zoom == 5.0 && biggest < 1.35, "pinch apart: zooms in smoothly from the whole track to 1 bar (biggest jump x" + juce::String (biggest, 2) + ")");
                    for (int i = 0; i < 200; ++i) wv->mouseMagnify (me, 0.95f);
                    check (wv->zoom == 0.0 && std::abs (spanNow() - whole) < 1.0, "pinch together: back to the whole track");
                    juce::MouseWheelDetails w { 0.f, 0.05f, false, true, false };
                    for (int i = 0; i < 6; ++i) wv->mouseWheelMove (me, w);
                    const double zUp = wv->zoom;
                    pump (300);
                    w.deltaY = -0.05f; w.isReversed = true;   // natural scrolling: the same finger direction
                    for (int i = 0; i < 3; ++i) wv->mouseWheelMove (me, w);
                    const double zUp2 = wv->zoom;
                    pump (300);
                    w = { 0.2f, 0.01f, false, true, false };
                    for (int i = 0; i < 6; ++i) wv->mouseWheelMove (me, w);
                    check (zUp > 0.1 && zUp2 > zUp && wv->zoom == zUp2, "scroll up zooms in (both scroll settings); side to side does nothing");
                    check (posNow() == p0, "zoom gestures never move the track");
                    wv->zoom = wasZ; if (wv->onZoom) wv->onZoom();
                }
            }
            {
                juce::String info;
                MeltdeckProcessor sp; sp.prepareToPlay (44100.0, 512);
                const auto wrong = startCheck (sp, info);
                juce::String i2;
                MeltdeckProcessor sq; sq.prepareToPlay (44100.0, 512);
                const auto w2 = quantTakesCheck (sq, i2, png);
                check (w2.isEmpty(), "slice QUANTIZE and LOOP take lanes" + (w2.isEmpty() ? juce::String() : "  [" + w2 + "]"));
                check (wrong.isEmpty(), "PLAY begins at START, heard and drawn (KEY / SYNC / LAUNCH)" + (wrong.isEmpty() ? juce::String() : "  [" + wrong + "]"));
            }
            // (real mouse events over the whole window: its own run, MeltdeckTest rightclick <audio file> [step])
            // kit grid: select bars 1-2 of some rows, copy, go to bars 3-4, paste; it must stay after paging back and forth
            std::function<ui::KitPage* (juce::Component*)> findKp = [&] (juce::Component* c) -> ui::KitPage*
            {
                if (auto* kp = dynamic_cast<ui::KitPage*> (c); kp != nullptr && kp->isVisible() && kp->getWidth() > 0) return kp;
                for (auto* ch : c->getChildren()) if (ch->isVisible()) if (auto* r = findKp (ch)) return r;
                return nullptr;
            };
            auto* kp = findKp (ed.get());
            auto& kt = proc.getKit (0);
            const int ep = kt.editPat.load();
            if (kp != nullptr && kt.patSteps (ep) >= 64)
            {
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                const float grid = 22.f + 56.f + 14.f + 80.f + 15.f + 21.f + 22.f + 21.f + 24.f;
                const float gridW = (kp->getWidth() - 24.f - 23.f - 9 * 23.f - 4.f) - 8.f - grid;
                juce::ignoreUnused (grid, gridW);
                auto at = [&] (int r, int k) { return kp->cellRect (r, k).getCentre(); };
                auto ev = [&] (juce::Point<float> p, juce::Point<float> down, juce::ModifierKeys m, bool dragged)
                { return juce::MouseEvent (src, p, m, 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged); };
                auto btn = [&] (const juce::String& t) { for (auto* ch : kp->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (ch); b != nullptr && b->getButtonText() == t) return b; return (juce::TextButton*) nullptr; };
                const auto shift = juce::ModifierKeys (juce::ModifierKeys::shiftModifier | juce::ModifierKeys::leftButtonModifier);
                const auto plain = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
                std::vector<int> before;
                for (int r = 0; r < 4; ++r) for (int st = 0; st < 32; ++st) before.push_back (kt.hitAt (ep, r, st));
                // 2 bars on screen (= zooms in from 4; the view moves 1 bar per < >): go to bars 1-2 first
                kp->setZoomSteps (64);
                kp->keyPressed (juce::KeyPress ('=', 0, '='));
                for (int k = 0; k < 4; ++k) if (auto* pb = btn ("<")) pb->onClick();
                pump (50);
                kp->mouseDown (ev (at (0, 0), at (0, 0), shift, false));
                kp->mouseDrag (ev (at (3, 31), at (0, 0), shift, true));
                kp->mouseUp (ev (at (3, 31), at (0, 0), shift, true));
                kp->keyPressed (juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0));
                for (int k = 0; k < 2; ++k) if (auto* nb = btn (">")) nb->onClick();   // 2 bars on (half a view each)
                pump (50);
                kp->mouseDown (ev (at (0, 0), at (0, 0), shift, false));
                kp->mouseUp (ev (at (0, 0), at (0, 0), shift, false));
                kp->keyPressed (juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0));
                auto same = [&] { for (int r = 0; r < 4; ++r) for (int st = 0; st < 32; ++st) if (kt.hitAt (ep, r, 32 + st) != before[(size_t) (r * 32 + st)]) return false; return true; };
                const bool afterPaste = same();
                if (auto* pb = btn ("<")) pb->onClick();
                for (int i = 0; i < 10; ++i) { rms (proc, 4); pump (33); }
                if (auto* nb = btn (">")) nb->onClick();
                for (int i = 0; i < 10; ++i) { rms (proc, 4); pump (33); }
                const bool afterPaging = same();
                for (int i = 0; i < 60; ++i) { rms (proc, 4); pump (100); }
                const bool later = same();
                check (afterPaste && afterPaging && later, "kit paste into bars 3-4 stays after paging back and forth");
                // a copy of the last bars: the paste point wraps round to bar 1 (it used to fall off the end)
                kp->keyPressed (juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0));   // copies the pasted box (bars 3-4)
                kt.clearRow (0); kt.clearRow (1); kt.clearRow (2); kt.clearRow (3);
                for (int r = 0; r < 4; ++r) for (int st = 32; st < 64; ++st) kt.setStep (ep, r, st, before[(size_t) (r * 32 + st - 32)]);
                kp->keyPressed (juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0));
                bool wrapped = true;
                for (int r = 0; r < 4; ++r) for (int st = 0; st < 32; ++st) wrapped &= kt.hitAt (ep, r, st) == before[(size_t) (r * 32 + st)];
                check (wrapped, "a paste after the last bar wraps round to bar 1");
                // view hotkeys: = zooms in, - zooms out, Shift+F turns FOLLOW off and on
                kp->keyPressed (juce::KeyPress ('=', 0, '='));
                const int z1 = (int) proc.apvts.state.getProperty ("kitZoom5_0", 0);
                kp->keyPressed (juce::KeyPress ('-', 0, '-')); kp->keyPressed (juce::KeyPress ('-', 0, '-'));
                const int z2 = (int) proc.apvts.state.getProperty ("kitZoom5_0", 0);
                kp->keyPressed (juce::KeyPress ('F', juce::ModifierKeys::shiftModifier, 'F'));
                const bool f1 = (bool) proc.apvts.state.getProperty ("kitFollow0", true);
                kp->keyPressed (juce::KeyPress ('F', juce::ModifierKeys::shiftModifier, 'F'));
                const bool f2 = (bool) proc.apvts.state.getProperty ("kitFollow0", false);
                check (z1 == 16 && z2 == 64 && ! f1 && f2, "kit hotkeys: zoom in / out (" + juce::String (z1) + ", " + juce::String (z2) + "), FOLLOW off / on");
                {
                    // a click on a lit note picks it (it stays); a double-click clears it; a double-click on an empty step
                    // places a note and keeps it (the 2nd click does not clear the note that the 1st click placed)
                    auto evN = [&] (juce::Point<float> p, int clicks)
                    { return juce::MouseEvent (src, p, plain, 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), clicks, false); };
                    auto click = [&] (int clicks) { auto e2 = evN (at (0, 2), clicks); kp->mouseDown (e2); kp->mouseUp (e2); };
                    const int n = kt.patSteps (ep);
                    std::vector<int> keep; for (int st = 0; st < n; ++st) keep.push_back (kt.hitAt (ep, 0, st));
                    for (int st = 0; st < n; ++st) kt.setStep (ep, 0, st, 0);
                    auto lit = [&] { int f = -1; for (int st = 0; st < n; ++st) if (kt.hitAt (ep, 0, st) != 0) f = st; return f; };
                    click (1); click (2);                    // a quick double-click on an empty step: places it, keeps it
                    const int S = lit();
                    pump (900);
                    click (1);                               // a click on the lit note: picks it
                    const bool picked = S >= 0 && kt.hitAt (ep, 0, S) != 0;
                    pump (900);
                    click (1); click (2);                    // a double-click on the lit note: clears it
                    const bool cleared = S >= 0 && lit() < 0;
                    for (int st = 0; st < n; ++st) kt.setStep (ep, 0, st, keep[(size_t) st]);
                    check (S >= 0 && picked && cleared, "kit: a click picks a note (it stays), a double-click clears it (step " + juce::String (S) + ")");
                }
                {
                    // MOVE: drag a lit note sideways: it goes with the mouse (its velocity and pitch too); a note it passes comes back
                    auto evN = [&] (juce::Point<float> p, int clicks)
                    { return juce::MouseEvent (src, p, plain, 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), clicks, false); };
                    const int n = kt.patSteps (ep);
                    std::vector<int> keep; for (int st = 0; st < n; ++st) keep.push_back (kt.hitAt (ep, 0, st));
                    std::vector<int> keepV; for (int st = 0; st < n; ++st) keepV.push_back (kt.rawAt (ep, 0, st));
                    for (int st = 0; st < n; ++st) kt.setStep (ep, 0, st, 0);
                    auto lit = [&] { int f = -1; for (int st = 0; st < n; ++st) if (kt.hitAt (ep, 0, st) != 0) f = st; return f; };
                    // put a note at view step 2 (find its step), and another 1 step to the right
                    auto c2 = evN (at (0, 2), 1); kp->mouseDown (c2); kp->mouseUp (c2);
                    const int A = lit();
                    bool ok = A >= 0;
                    if (ok)
                    {
                        kt.vel[ep][0][A].store ((uint8_t) 40); kt.setSemis (ep, 0, A, 5);
                        kt.setStep (ep, 0, A + 1, 2, 90);
                        pump (900);
                        auto d0 = evN (at (0, 2), 1);
                        kp->mouseDown (d0);
                        auto dr = [&] (int k) { auto p = at (0, k); return juce::MouseEvent (src, p, plain, 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), at (0, 2), juce::Time::getCurrentTime(), 1, true); };
                        kp->mouseDrag (dr (3));   // over the other note
                        const bool overIt = kt.hitAt (ep, 0, A + 1) != 0 && kt.velAt (ep, 0, A + 1) == 40;
                        kp->mouseDrag (dr (5));   // on past it: it comes back
                        kp->mouseUp (dr (5));
                        ok = overIt && kt.hitAt (ep, 0, A) == 0 && kt.hitAt (ep, 0, A + 1) == 2 && kt.velAt (ep, 0, A + 1) == 90
                             && kt.hitAt (ep, 0, A + 3) != 0 && kt.velAt (ep, 0, A + 3) == 40 && kt.semisAt (ep, 0, A + 3) == 5;
                    }
                    for (int st = 0; st < n; ++st) kt.setStep (ep, 0, st, keep[(size_t) st], keepV[(size_t) st]);
                    check (ok, "kit: drag a note sideways: it moves with its velocity and pitch; a note it passes over comes back");
                    {
                        // Cmd + drag sideways: the note plays another slice (it stays where it is); a plain drag up: louder
                        const auto cmdM = juce::ModifierKeys (juce::ModifierKeys::commandModifier | juce::ModifierKeys::leftButtonModifier);
                        std::vector<int> keep2; for (int st = 0; st < n; ++st) keep2.push_back (kt.hitAt (ep, 0, st));
                        std::vector<int> keepV2; for (int st = 0; st < n; ++st) keepV2.push_back (kt.rawAt (ep, 0, st));
                        for (int st = 0; st < n; ++st) kt.setStep (ep, 0, st, 0);
                        auto c3 = evN (at (0, 2), 1); kp->mouseDown (c3); kp->mouseUp (c3);
                        const int B = lit();
                        bool ok2 = B >= 0 && proc.getKit (0).getKitForGui()->rows[0].size() > 2;
                        if (ok2)
                        {
                            pump (900);
                            const int h0 = kt.hitAt (ep, 0, B);
                            auto p0 = at (0, 2);
                            auto mk = [&] (juce::Point<float> p, juce::ModifierKeys m, bool drag) { return juce::MouseEvent (src, p, m, 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), p0, juce::Time::getCurrentTime(), 1, drag); };
                            kp->mouseDown (mk (p0, cmdM, false));
                            kp->mouseDrag (mk (p0.translated (30.f, 0.f), cmdM, true));
                            kp->mouseUp (mk (p0.translated (30.f, 0.f), cmdM, true));
                            const int h1 = kt.hitAt (ep, 0, B);
                            const bool stayed = lit() == B;
                            pump (900);
                            kt.vel[ep][0][B].store ((uint8_t) 60);
                            kp->mouseDown (mk (p0, plain, false));
                            kp->mouseDrag (mk (p0.translated (0.f, -20.f), plain, true));
                            kp->mouseUp (mk (p0.translated (0.f, -20.f), plain, true));
                            ok2 = stayed && h1 != h0 && kt.velAt (ep, 0, B) > 60;
                            std::cout << "    (cmd drag) slice " << h0 << " -> " << h1 << ", vel 60 -> " << kt.velAt (ep, 0, B) << "\n";
                        }
                        for (int st = 0; st < n; ++st) kt.setStep (ep, 0, st, keep2[(size_t) st], keepV2[(size_t) st]);
                        check (ok2, "kit: Cmd + drag sideways picks another slice (the note stays), a drag up makes it louder");
                    }
                    {
                        // AUDITION NOTE: on + a knob touch (track stopped) = the rank's note plays; off = the sound is cut at once
                        auto& dk = proc.getDeck (0);
                        const bool wasPlaying = dk.uiPlaying.load();
                        if (wasPlaying) { proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0); pump (60); }
                        juce::AudioBuffer<float> bb (2, 512); juce::MidiBuffer mb2;
                        for (int i = 0; i < 400; ++i) { bb.clear(); proc.processBlock (bb, mb2); }   // the tails die away
                        auto& ab = kp->trackAuditionButton();
                        ab.triggerClick(); pump (30);
                        kp->pokeAudition();
                        double e1 = 0.0;
                        for (int i = 0; i < 20; ++i) { bb.clear(); proc.processBlock (bb, mb2); e1 += bb.getRMSLevel (0, 0, 512); }
                        ab.triggerClick(); pump (30);
                        double e2 = 0.0;
                        for (int i = 0; i < 4; ++i) { bb.clear(); proc.processBlock (bb, mb2); }
                        for (int i = 0; i < 20; ++i) { bb.clear(); proc.processBlock (bb, mb2); e2 += bb.getRMSLevel (0, 0, 512); }
                        const bool stillStopped = ! dk.uiPlaying.load();
                        std::cout << "    (audition note) sound " << e1 << " -> after off " << e2 << "\n";
                        check (e1 > 1.0e-3 && e2 < e1 * 0.05 && stillStopped, "AUDITION NOTE: a knob touch plays the rank's note (the track stays stopped), off cuts it at once");
                        if (wasPlaying && ! dk.uiPlaying.load()) { proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0); pump (60); }
                    }
                }
                {
                    // SWIPES: over a note, up / down = its pitch (the slice stays); side to side = the view only;
                    // a gesture keeps its first direction; over the bar strip any swipe moves the view
                    auto wh = [&] (juce::Point<float> p, float dx, float dy, bool inertial = false)
                    {
                        juce::MouseWheelDetails w; w.deltaX = dx; w.deltaY = dy; w.isReversed = false; w.isSmooth = true; w.isInertial = inertial;
                        kp->mouseWheelMove (juce::MouseEvent (src, p, juce::ModifierKeys(), 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 0, false), w);
                    };
                    kp->setZoomSteps (16);   // 1 bar on screen, so the view can move
                    for (int k = 0; k < 8; ++k) if (auto* pb = btn ("<")) pb->onClick();   // back to the start
                    pump (50);
                    const int f0 = kp->firstStep();
                    const int S = f0 + 2;
                    const int keepH = kt.hitAt (ep, 0, S), keepR = kt.rawAt (ep, 0, S), keepS = kt.semisAt (ep, 0, S);
                    kt.setStep (ep, 0, S, 1, 100); kt.setSemis (ep, 0, S, 0);
                    pump (300);
                    wh (at (0, 2), 0.f, 0.1f);                                  // up: +1 st
                    const bool up = kt.semisAt (ep, 0, S) == 1 && kt.hitAt (ep, 0, S) == 1;
                    pump (300);
                    wh (at (0, 2), 0.f, 0.1f, true);                            // the glide after the fingers lift: nothing
                    const bool glide = kt.semisAt (ep, 0, S) == 1;
                    pump (300);
                    wh (at (0, 2), 0.3f, 0.02f);                                // a sideways gesture ...
                    wh (at (0, 2), 0.f, 0.2f);                                  // ... that drifts up / down: still sideways
                    const int f1 = kp->firstStep();
                    const bool side = f1 > f0 && kt.semisAt (ep, 0, S) == 1 && kt.hitAt (ep, 0, S) == 1;
                    pump (300);
                    const auto sp = kp->posStrip().getCentre();
                    wh (sp, 0.f, 0.3f);                                         // over the strip: up / down moves the view back
                    const int f2 = kp->firstStep();
                    kt.setStep (ep, 0, S, keepH, keepR); kt.setSemis (ep, 0, S, keepS);
                    check (up && glide && side && f2 < f1 && kp->posStrip().getHeight() >= 10.f,
                           "kit swipes: up = note pitch (" + juce::String (up ? "ok" : "NO") + "), glide ignored (" + (glide ? "ok" : "NO")
                               + "), sideways only moves the view (" + juce::String (f0) + " -> " + juce::String (f1) + "), the bar strip scrolls (" + juce::String (f2) + ")");
                }
                kp->keyPressed (juce::KeyPress ('=', 0, '='));
                // the editor sends Cmd keys to the open kit grid, also when the grid has no keyboard focus
                kp->mouseDown (ev (at (0, 0), at (0, 0), shift, false));
                kp->mouseDrag (ev (at (0, 3), at (0, 0), shift, true));
                kp->mouseUp (ev (at (0, 3), at (0, 0), shift, true));
                kp->giveAwayKeyboardFocus();
                ed->keyPressed (juce::KeyPress ('x', juce::ModifierKeys::commandModifier, 0));
                bool cut = true;
                for (int st = 0; st < 4; ++st) cut &= kt.hitAt (ep, 0, st) == 0;
                check (cut, "Cmd+X from the editor cuts the kit selection");
                // ONE rank list: 9 ranks on screen, a notch scrolls one rank, a long swipe reaches BREAK; steps move by 2 of 4 bars
                {
                    const bool allFit = kp->rowsVis() == bd::numRows;   // the default layout shows all 15 ranks
                    check (allFit, "kit: the default layout shows " + juce::String (kp->rowsVis()) + " of 15 ranks");
                    ui::prefs().bigRows = true; kp->prefsChanged();     // LAYOUT > Big ranks: fewer, and the list scrolls
                    kp->setRowPage (0);
                    const int y0 = (int) kp->cellRect (0, 0).getCentreY();
                    const float h0 = kp->cellRect (1, 0).getY() - kp->cellRect (0, 0).getY();
                    const juce::Point<float> nameAt (20.f, (float) y0);
                    juce::MouseWheelDetails w {}; w.deltaY = -0.07f; w.isSmooth = true;
                    kp->mouseWheelMove (ev (nameAt, nameAt, juce::ModifierKeys(), false), w);
                    const bool one = kp->rowTopNow() == 1 && kp->rowAt ((float) ui::KitPage::headH + 2.f) == 1;
                    w.deltaY = -2.f;
                    kp->mouseWheelMove (ev (nameAt, nameAt, juce::ModifierKeys(), false), w);
                    const bool end = kp->rowTopNow() == bd::numRows - kp->rowsVis()
                                     && kp->rowAt ((float) ui::KitPage::headH + (kp->rowsVis() - 1) * h0 + 2.f) == bd::numRows - 1;
                    kp->setRowPage (0);
                    const bool back = kp->rowTopNow() == 0 && kp->rowAt ((float) ui::KitPage::headH + 2.f) == bd::sub;
                    // steps: an 8-bar pattern, 4 bars on screen, the view moves 2 bars at a time
                    const int ep2 = kt.editPat.load(), li = kt.lenIdx[ep2].load();
                    kt.lenIdx[ep2].store (3);   // 8 bars
                    const bool fol = (bool) proc.apvts.state.getProperty ("kitFollow0", true);
                    juce::ignoreUnused (fol);
                    kp->setZoomSteps (64);   // 4 bars
                    const int f0 = kp->viewFirst();
                    kp->stepScroll (1);
                    const int f1 = kp->viewFirst();
                    kp->stepScroll (5);
                    const int f2 = kp->viewFirst();
                    kp->stepScroll (-10);
                    kt.lenIdx[ep2].store (li);
                    check (one && end && back && h0 >= 20.f && f1 - f0 == 32 && f2 == 64,
                           "kit: one rank list (a notch = 1 rank, the end shows BREAK, back to SUB BASS; rows " + juce::String (h0, 0)
                           + " px); steps move 2 bars at a time with 4 on screen (" + juce::String (f0) + " > " + juce::String (f1) + " > " + juce::String (f2) + ")");
                }
                ui::prefs().bigRows = false; kp->prefsChanged();
                bool startedForSplit = false;
                {
                    // DRUMS and MUSIC cue apart: MUSIC plays B while DRUMS stays on its pattern
                    const bool wasPlaying = proc.getDeck (0).uiPlaying.load();
                    if (! wasPlaying) { proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0); for (int i = 0; i < 100 && ! proc.getDeck (0).uiPlaying.load(); ++i) rms (proc, 8); }
                    startedForSplit = ! wasPlaying;
                    const int oldQ = kt.cueQ.load();
                    kt.cueQ.store (5);   // CUE 1/16: the cued pattern takes over on the next step
                    kt.selectPattern (ep, true);
                    kt.selectPatternFor (1, (ep + 1) % bd::numPats, true);   // cued (the kit is playing)
                    for (int i = 0; i < 80 && kt.uiPatG[1].load() != (ep + 1) % bd::numPats; ++i) { rms (proc, 16); pump (5); }
                    const bool split = kt.uiPatG[0].load() == ep && kt.uiPatG[1].load() == (ep + 1) % bd::numPats;
                    kt.selectPatternFor (1, ep, true);   // cued back while playing: it comes back at the CUE point
                    for (int i = 0; i < 40 && kt.uiPatG[1].load() != ep; ++i) { rms (proc, 16); pump (5); }
                    check (split && kt.uiPatG[1].load() == ep, "kit: MUSIC plays its own pattern (DRUMS " + juce::String (kt.uiPatG[0].load())
                           + "), and is cued back on its own");
                    {
                        // CUE END: the cued pattern takes over when the playing one ends
                        kt.cueQ.store (0);
                        kt.selectPatternFor (1, (ep + 2) % bd::numPats, true);
                        int maxStep = 0;
                        for (int i = 0; i < 120 && kt.uiPatG[1].load() != (ep + 2) % bd::numPats; ++i) { rms (proc, 16); maxStep = juce::jmax (maxStep, kt.uiStepG[1].load()); }
                        check (kt.uiPatG[1].load() == (ep + 2) % bd::numPats, "kit CUE END: MUSIC's cued pattern takes over at the end of the playing one (also with the track reversed)");
                    }
                    {
                        // CUE NOW: the cued pattern takes over on the next 1/16 and keeps the place (it does not go back to step 1)
                        kt.cueQ.store (bd::KitPlayer::cueNow);
                        for (int i = 0; i < 200 && kt.uiStepG[1].load() < 4; ++i) rms (proc, 1);
                        const int target = (kt.uiPatG[1].load() + 1) % bd::numPats;
                        kt.selectPatternFor (1, target, true);
                        int blocks = 0;
                        for (; blocks < 60 && kt.uiPatG[1].load() != target; ++blocks) rms (proc, 1);
                        const int stepAfter = kt.uiStepG[1].load();
                        check (kt.uiPatG[1].load() == target && blocks <= 13 && stepAfter >= 3,   // (a 1/16 at 120 BPM is up to 12 blocks)
                               "kit CUE NOW: the pattern takes over at once (" + juce::String (blocks) + " blocks) and keeps its place (step " + juce::String (stepAfter + 1) + ")");
                    }
                    kt.selectPattern (ep, false);
                    kt.cueQ.store (oldQ);
                }
                {
                    // WHOLE TRACK drag-out: the track as in the file + the kit looped over all of it
                    auto smp = proc.getDeck (0).getSampleForGui();
                    const auto two = proc.renderWholeTrack (0, (1 << bd::numRows) - 1, "Kit", true);
                    const auto one = proc.renderWholeTrack (0, (1 << bd::numRows) - 1, "Kit", false);
                    juce::AudioFormatManager fm; fm.registerBasicFormats();
                    auto lenOf = [&] (const juce::String& path) { std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (path))); return r != nullptr ? (long long) r->lengthInSamples : -1LL; };
                    auto rmsOf = [&] (const juce::String& path)
                    {
                        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (path)));
                        if (r == nullptr) return 0.f;
                        juce::AudioBuffer<float> b (2, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true);
                        return b.getRMSLevel (0, 0, b.getNumSamples());
                    };
                    const long long n = smp != nullptr ? smp->buffer.getNumSamples() : -2;
                    const bool ok = two.size() == 2 && one.size() == 1 && lenOf (two[0]) == n && lenOf (two[1]) == n && lenOf (one[0]) == n
                                    && rmsOf (two[1]) > 0.001f && rmsOf (one[0]) > 0.001f;
                    check (ok, "WHOLE TRACK drag-out: track + kit as 2 files and as 1, each the full track length (" + juce::String (n / 44100.0, 1) + " s)");
                }
                {
                    // TYPE A VALUE on any knob: plain numbers, and the knob's own words (1/16, BARS, HP 40%, AS CUT)
                    juce::Component holder; holder.setSize (300, 200);
                    ui::Knob k; holder.addAndMakeVisible (k); k.setBounds (100, 80, 30, 30);
                    k.setRange (-24.0, 24.0, 1.0);
                    k.typeAndCommit ("7"); const bool plain = k.getValue() == 7.0;
                    ui::Knob s2; holder.addAndMakeVisible (s2); s2.setBounds (10, 10, 30, 30); s2.setRange (0.0, 1.0, 0.0);
                    s2.textFromValueFunction = [] (double v) { return bd::susText ((float) v); };
                    s2.typeAndCommit ("as cut"); const bool asCut = bd::susText ((float) s2.getValue()) == "AS CUT";
                    s2.typeAndCommit ("2 bars"); const auto twoBars = bd::susText ((float) s2.getValue());
                    s2.typeAndCommit ("4/16"); const auto q16 = bd::susText ((float) s2.getValue());
                    ui::Knob d3; holder.addAndMakeVisible (d3); d3.setRange (0.0, bd::numDlyTimes - 1.0, 1.0);
                    d3.textFromValueFunction = [] (double v) { return juce::String (bd::dlyNames[juce::jlimit (0, bd::numDlyTimes - 1, (int) std::round (v))]); };
                    d3.typeAndCommit ("3/8"); const bool dly = juce::String (bd::dlyNames[(int) d3.getValue()]) == "3/8";
                    ui::Knob z; holder.addAndMakeVisible (z); z.setBounds (200, 150, 30, 30); z.setRange (0.0, 1.0);
                    z.startTyping(); const bool box = z.isTyping();
                    check (plain && asCut && twoBars.startsWith ("2") && twoBars.contains ("BAR") && q16.startsWith ("4") && q16.endsWith ("/16") && dly && box,
                           "type a value on any knob: 7, AS CUT, " + twoBars + ", " + q16 + ", 3/8 delay; the box opens on a plain knob");
                }
                {
                    // MASTER > all decks in turn: every deck's kit A-D, one deck after another, in one file
                    long long want = 0; int decksWith = 0;
                    const double spStep = 0.25 * 60.0 / juce::jmax (1.0, (double) proc.uiBpm.load()) * 44100.0;
                    for (int d = 0; d < Params::numDecks; ++d)
                    {
                        auto& k = proc.getKit (d);
                        if (k.getKitForGui() == nullptr) continue;
                        int steps = 0;
                        for (int q = 0; q < bd::numPats; ++q) if (k.patternHasNotes (q)) steps += k.patSteps (q);
                        if (steps > 0) { want += (long long) std::llround (steps * spStep); ++decksWith; }
                    }
                    const auto path = proc.renderDecksInTurn();
                    juce::AudioFormatManager fm; fm.registerBasicFormats();
                    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (path)));
                    float lvl = 0.f;
                    if (r != nullptr) { juce::AudioBuffer<float> b (2, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true); lvl = b.getRMSLevel (0, 0, b.getNumSamples()); }
                    check (r != nullptr && decksWith > 0 && (long long) r->lengthInSamples >= want - 64 && lvl > 0.001f,
                           "MASTER all decks in turn: " + juce::String (decksWith) + " deck(s) A-D in one file, "
                           + juce::String (r != nullptr ? r->lengthInSamples / 44100.0 : 0.0, 1) + " s (at least " + juce::String (want / 44100.0, 1) + " s)");
                }
                {
                    // the live loop spectrogram on the playing deck: the sweep paints columns as the clock moves
                    ui::DeckStrip* st0 = nullptr;
                    std::function<void (juce::Component*)> findSt = [&] (juce::Component* c) { if (auto* d = dynamic_cast<ui::DeckStrip*> (c); d != nullptr && st0 == nullptr) st0 = d; for (auto* ch : c->getChildren()) findSt (ch); };
                    findSt (ed.get());
                    if (st0 != nullptr)
                    {
                        const int before = st0->spec.columnsDrawn;
                        for (int i = 0; i < 40; ++i) { rms (proc, 6); st0->spec.tick(); pump (5); }
                        const int drawn = st0->spec.columnsDrawn - before;
                        check (drawn > 20 && st0->spec.getWidth() > 0 && st0->spec.loopBeats() > 0.0,
                               "LOOP CLOCK: moved " + juce::String (drawn) + " times over " + juce::String (st0->spec.loopBeats(), 2) + " beats");
                    }
                    else check (false, "loop spectrogram: deck found");
                }
                {
                    // SAMPLER: opening a deck's SAMPLER tab sets REC TO that deck (each deck its own)
                    std::vector<ui::DeckStrip*> sts;
                    std::function<void (juce::Component*)> findAll = [&] (juce::Component* c) { if (auto* d = dynamic_cast<ui::DeckStrip*> (c)) sts.push_back (d); for (auto* ch : c->getChildren()) findAll (ch); };
                    findAll (ed.get());
                    auto* tg = proc.apvts.getParameter ("recTarget");
                    std::set<int> got;
                    for (auto* st : sts)
                    {
                        tg->setValueNotifyingHost (tg->convertTo0to1 (st == sts.front() ? 3.f : 0.f));
                        st->pressSamplerTab(); pump (20);
                        got.insert (juce::roundToInt (tg->convertFrom0to1 (tg->getValue())));
                        st->pressEqTab(); pump (20);
                    }
                    tg->setValueNotifyingHost (tg->convertTo0to1 (0.f));
                    check (sts.size() == 4 && got.size() == 4, "SAMPLER tab: each deck's tab sets REC TO its own deck (" + juce::String ((int) got.size()) + " of " + juce::String ((int) sts.size()) + ")");
                }
                if (startedForSplit) { proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0); rms (proc, 10); }
            }
            else check (false, "kit paste test: kit page found with a 4-bar pattern");
        }
        ed.reset();
        // second snapshot: deck 1's kit in pad view, squash working
        proc.apvts.state.setProperty ("kitPads0", true, nullptr);
        proc.apvts.state.setProperty ("kitFx0", true, nullptr);
        proc.getKit (0).rs[bd::snare].rev.store (0.5f); proc.getKit (0).rs[bd::kick].filt.store (-0.4f);
        setParam (proc, "mb_on", 1.f); setParam (proc, "mb_amt", 0.8f); setParam (proc, "mb_low", 3.f);
        proc.getKit (0).chain.store (true);
        std::unique_ptr<juce::AudioProcessorEditor> ed2 (proc.createEditor());
        ed2->setSize (MeltdeckEditor::designW, MeltdeckEditor::designH);
        for (int i = 0; i < 20; ++i) { if (i == 15) proc.sendCommand (MeltdeckProcessor::CmdType::KitPad, 0, 1 * 256 + 120); rms (proc, 4); pump (33); }
        auto img2 = ed2->createComponentSnapshot (ed2->getLocalBounds(), true, 1.0f);
        auto out2 = png.getSiblingFile (png.getFileNameWithoutExtension() + "_pads.png");
        out2.deleteFile();
        juce::FileOutputStream os2 (out2);
        juce::PNGImageFormat().writeImageToStream (img2, os2);
        check (out2.existsAsFile(), "UI snapshot (pad view) " + out2.getFileName());
        proc.apvts.state.setProperty ("kitPads0", false, nullptr);
        proc.apvts.state.setProperty ("kitFx0", false, nullptr);
        ed2.reset();
        // manual snapshots: deck 1 on the LOOP tab (effects screen), on MORE (sampler screen), and LOOP in Skinny Cream
        auto shot = [&] (const char* suffix, int focus, int scr, bool cream)
        {
            proc.apvts.state.setProperty ("focus0", focus, nullptr);
            proc.apvts.state.setProperty ("scr0", scr, nullptr);
            proc.apvts.state.setProperty ("daylight", cream, nullptr);
            std::unique_ptr<juce::AudioProcessorEditor> e3 (proc.createEditor());
            e3->setSize (MeltdeckEditor::designW, MeltdeckEditor::designH);
            for (int i = 0; i < 10; ++i) { rms (proc, 4); pump (33); }
            {
                // overlap audit: visible sibling controls must not cover each other
                int overlaps = 0;
                std::function<void (juce::Component&, juce::String)> walk = [&] (juce::Component& c, juce::String path)
                {
                    auto nm = [] (juce::Component* x)
                    {
                        juce::String n = typeid (*x).name();
                        if (auto* b = dynamic_cast<juce::Button*> (x)) n << " '" << b->getButtonText() << "'";
                        if (auto* l = dynamic_cast<juce::Label*> (x)) n << " '" << l->getText().substring (0, 20) << "'";
                        if (x->getComponentID().isNotEmpty()) n << " #" << x->getComponentID();
                        return n;
                    };
                    const int nc = c.getNumChildComponents();
                    for (int i = 0; i < nc; ++i)
                    {
                        auto* a = c.getChildComponent (i);
                        if (! a->isVisible() || a->getBounds().isEmpty()) continue;
                        for (int j = i + 1; j < nc; ++j)
                        {
                            auto* b = c.getChildComponent (j);
                            if (! b->isVisible() || b->getBounds().isEmpty()) continue;
                            if (a->getProperties().contains ("overlay") || b->getProperties().contains ("overlay")) continue;
                            {
                                // planned layers: the cable hit layer, the window corner, the scope over the cover art, the EQ / VIS screens in one slot
                                const juce::String ta = typeid (*a).name(), tb = typeid (*b).name(), both = ta + "|" + tb;
                                if (both.contains ("CableHit") || both.contains ("RightClickGuard") || both.contains ("ResizableCorner") || both.contains ("DuckTag")
                                    || (both.contains ("ArtView") && both.contains ("Scope")) || (both.contains ("VisScreen") && both.contains ("EqScreen")))
                                    continue;
                            }
                            const auto x = a->getBounds().getIntersection (b->getBounds());
                            if (x.getWidth() > 2 && x.getHeight() > 2 && ++overlaps > 0)
                                std::cout << "  OVERLAP" << suffix << " in " << path << ": " << nm (a) << " " << a->getBounds().toString()
                                          << "  x  " << nm (b) << " " << b->getBounds().toString() << "\n";
                        }
                        walk (*a, path + "/" + juce::String (typeid (*a).name()).fromLastOccurrenceOf ("::", false, false).substring (0, 24));
                    }
                };
                walk (*e3, "Editor");
                check (overlaps == 0, juce::String ("no controls cover each other (") + suffix + ", " + juce::String (overlaps) + " overlaps)");
            }
            auto im = e3->createComponentSnapshot (e3->getLocalBounds(), true, 1.0f);
            auto of = png.getSiblingFile (png.getFileNameWithoutExtension() + suffix);
            of.deleteFile();
            { juce::FileOutputStream o3 (of); juce::PNGImageFormat().writeImageToStream (im, o3); }
            check (of.existsAsFile(), juce::String ("UI snapshot ") + of.getFileName());
            e3.reset();
            proc.apvts.state.setProperty ("daylight", false, nullptr);
            ui::ck::setDaylight (false);
        };
        proc.apvts.state.setProperty ("fxDrawer", 3, nullptr);    // the MELT drawer pulled out
        shot ("_loop.png", 0, 2, false);
        proc.apvts.state.setProperty ("fxDrawer", 7, nullptr);    // the SQUASH drawer pulled out
        shot ("_more.png", 9, 1, false);
        proc.apvts.state.setProperty ("fxDrawer", -1, nullptr);   // all tucked away
        shot ("_loop_cream.png", 0, 0, true);
        proc.apvts.state.setProperty ("textSize", 2, nullptr);    // TEXT SIZE Large (about what Auto gives on a 13" screen)
        proc.apvts.state.setProperty ("fxDrawer", 3, nullptr);
        shot ("_bigtext.png", 0, 0, false);
        shot ("_bigkit.png", 8, 0, false);
        check (ui::textBoost > 1.1f, "TEXT SIZE Large makes the fonts bigger");
        proc.apvts.state.setProperty ("textSize", 0, nullptr);
        proc.apvts.state.setProperty ("fxDrawer", -1, nullptr);
        shot ("_kit_cream_eq.png", 8, 0, true);
        // ---- the layout: containers, own windows, rank order, colours, profiles ----
        {
            proc.apvts.state.setProperty ("focus0", 8, nullptr); proc.apvts.state.setProperty ("stackFocus", 0, nullptr);
            auto& kt = proc.getKit (0);
            const int ep = kt.editPat.load(), li = kt.lenIdx[ep].load();
            kt.lenIdx[ep].store (4);   // 16 bars
            const int total = kt.patSteps (ep);
            for (int r = 0; r < bd::numRows; ++r) for (int q = 0; q < total; ++q) if ((q * 7 + r * 5) % (r < 3 ? 8 : 11) == 0) kt.setStep (ep, r, q, 1);
            proc.apvts.state.removeProperty ("kitZoom5_0", nullptr);
            std::unique_ptr<juce::AudioProcessorEditor> e4 (proc.createEditor());
            e4->setSize (MeltdeckEditor::designW, MeltdeckEditor::designH);
            auto* me = dynamic_cast<MeltdeckEditor*> (e4.get());
            auto save = [&] (juce::Component& c, const char* suffix)
            {
                for (int i = 0; i < 4; ++i) { rms (proc, 4); pump (33); }
                auto im = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
                auto of = png.getSiblingFile (png.getFileNameWithoutExtension() + suffix);
                of.deleteFile();
                juce::FileOutputStream o3 (of); juce::PNGImageFormat().writeImageToStream (im, o3);
            };
            auto findKit = [&] (juce::Component& root)
            {
                ui::KitPage* f = nullptr;
                std::function<void (juce::Component&)> w = [&] (juce::Component& c) { if (auto* k = dynamic_cast<ui::KitPage*> (&c); k != nullptr && k->isVisible() && k->getWidth() > 0) f = k; for (auto* ch : c.getChildren()) if (ch->isVisible()) w (*ch); };
                w (root);
                return f;
            };
            auto* kp = findKit (me->box (ui::zKit));
            save (*e4, "_16bars.png");
            check (total == 256 && kp != nullptr && kp->cellRect (0, 255).getRight() <= kp->getWidth() && kp->cellRect (0, 255).getX() > kp->getWidth() - 12
                   && kp->cellRect (0, 0).getWidth() >= 2.5f, "kit: 16 bars on screen, " + juce::String ((kp->cellRect (0, 255).getX() - kp->cellRect (0, 0).getX()) / 255.f, 2) + " px a step");

            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 10; ++i) kp->createComponentSnapshot (kp->getLocalBounds(), true, 1.f);
                const double ms = (juce::Time::getMillisecondCounterHiRes() - t0) / 10.0;
                check (ms < 60.0, "kit: 15 ranks x 256 steps draw in " + juce::String (ms, 1) + " ms");
            }
            // rank order: drag HAT's grip to the top; the steps stay with their rank, copy / paste uses what you see
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            auto ev = [&] (juce::Point<float> p, juce::Point<float> down, int mods, bool dragged)
            { return juce::MouseEvent (src, p, juce::ModifierKeys (mods), 0.f, 0.f, 0.f, 0.f, 0.f, kp, kp, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged); };
            const int lb = juce::ModifierKeys::leftButtonModifier, sh = lb | juce::ModifierKeys::shiftModifier;
            const auto from = juce::Point<float> (12.f, kp->cellRect (bd::hat, 0).getCentreY()), to = juce::Point<float> (12.f, (float) ui::KitPage::headH + 1.f);
            kp->mouseDown (ev (from, from, lb, false)); kp->mouseDrag (ev (to, from, lb, true)); kp->mouseUp (ev (to, from, lb, true));
            const bool moved = ui::prefs().order[0] == bd::hat && ui::prefs().order[1] == bd::sub && kp->rowAt ((float) ui::KitPage::headH + 3.f) == bd::hat && kp->cellRect (bd::hat, 0).getY() < kp->cellRect (bd::sub, 0).getY();
            {
                // PINCH over the steps: apart = fewer bars (zoom in), together = more bars; Cmd + wheel does the same
                kp->setZoomSteps (64);
                const int bs = juce::jmax (4, kt.barSteps.load());
                const auto pm = kp->cellRect (bd::kick, 2).getCentre();
                const int v4 = kp->visSteps();
                kp->mouseMagnify (ev (pm, pm, 0, false), 1.5f);
                const int v2 = kp->visSteps();
                kp->mouseMagnify (ev (pm, pm, 0, false), 1.01f);   // a tiny move: no change
                const int v2b = kp->visSteps();
                juce::Thread::sleep (450);
                kp->mouseMagnify (ev (pm, pm, 0, false), 0.6f);
                juce::Thread::sleep (450);
                kp->mouseMagnify (ev (pm, pm, 0, false), 0.6f);
                const int v8 = kp->visSteps();
                juce::Thread::sleep (300);
                juce::MouseWheelDetails wd {}; wd.deltaY = 0.2f;
                kp->mouseWheelMove (ev (pm, pm, juce::ModifierKeys::commandModifier, false), wd);
                const int vw = kp->visSteps();
                const bool ok = v2 * 2 == v4 && v2b == v2 && v8 >= v4 && vw < v8 && kp->viewFirst() <= kp->cellRect (bd::kick, 2).getX() + 1e9f;
                check (ok && v4 >= 4 * bs - 1, "kit: pinch zooms the steps (" + juce::String (v4) + " > " + juce::String (v2) + " > " + juce::String (v8) + ", Cmd+wheel " + juce::String (vw) + ")");
            }
            kp->setZoomSteps (64);
            for (int q = 0; q < 32; ++q) { kt.setStep (ep, bd::hat, q, q < 16 && q % 3 == 0 ? 1 : 0); kt.setStep (ep, bd::sub, q, q < 16 && q % 5 == 0 ? 1 : 0); }
            const int kickWas = kt.hitAt (ep, bd::kick, 16);
            const auto a = kp->cellRect (bd::hat, 0).getCentre(), b = kp->cellRect (bd::sub, 15).getCentre(), c = kp->cellRect (bd::hat, 16).getCentre();
            kp->mouseDown (ev (a, a, sh, false)); kp->mouseDrag (ev (b, a, sh, true)); kp->mouseUp (ev (b, a, sh, true));
            kp->keyPressed (juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0));
            kp->mouseDown (ev (c, c, sh, false)); kp->mouseUp (ev (c, c, sh, false));
            kp->keyPressed (juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0));
            bool pasted = kt.hitAt (ep, bd::kick, 16) == kickWas;
            for (int q = 0; q < 16; ++q) pasted &= (kt.hitAt (ep, bd::hat, 16 + q) > 0) == (q % 3 == 0) && (kt.hitAt (ep, bd::sub, 16 + q) > 0) == (q % 5 == 0);
            check (moved && pasted, juce::String ("kit: a rank's grip moves it in the list ") + (moved ? "ok" : "NO") + ", copy / paste of a box follows your order " + (pasted ? "ok" : "NO"));

            {
                // STEP PITCH on the grid: PITCH + drag, the box, the wheel, copy / paste, undo, save / load
                std::function<juce::TextButton* (juce::Component&, const juce::String&)> btn = [&] (juce::Component& c2, const juce::String& t) -> juce::TextButton*
                { for (auto* ch : c2.getChildren()) if (auto* b2 = dynamic_cast<juce::TextButton*> (ch); b2 != nullptr && b2->getButtonText() == t) return b2; return nullptr; };
                for (int q = 0; q < 64; ++q) { kt.setStep (ep, bd::bass, q, q % 4 == 0 ? 1 : 0); kt.setStep (ep, bd::kick, q, q % 8 == 0 ? 1 : 0); }
                kp->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
                auto* pb = btn (*kp, "PITCH");
                check (pb != nullptr && pb->isVisible() && pb->getWidth() > 30, "kit: the PITCH key is there");
                pb->setToggleState (true, juce::sendNotificationSync);
                auto dragStep = [&] (int r, int q, float dy) { const auto p0 = kp->cellRect (r, q).getCentre(), p1 = p0.translated (0.f, dy); kp->mouseDown (ev (p0, p0, lb, false)); kp->mouseDrag (ev (p1, p0, lb, true)); kp->mouseUp (ev (p1, p0, lb, true)); };
                dragStep (bd::bass, 4, -21.f); dragStep (bd::bass, 8, 35.f);
                const bool dr = kt.semisAt (ep, bd::bass, 4) == 3 && kt.semisAt (ep, bd::bass, 8) == -5 && kt.semisAt (ep, bd::bass, 0) == 0 && kt.hitAt (ep, bd::bass, 4) == 1;
                // a box over steps 0-15 of BASSLINE: a drag on one step moves all of them; copy / paste keeps the pitches
                const auto b0 = kp->cellRect (bd::bass, 0).getCentre(), b1 = kp->cellRect (bd::bass, 15).getCentre(), b2 = kp->cellRect (bd::bass, 16).getCentre();
                kp->mouseDown (ev (b0, b0, sh, false)); kp->mouseDrag (ev (b1, b0, sh, true)); kp->mouseUp (ev (b1, b0, sh, true));
                dragStep (bd::bass, 0, -14.f);
                const bool bx = kt.semisAt (ep, bd::bass, 0) == 2 && kt.semisAt (ep, bd::bass, 4) == 5 && kt.semisAt (ep, bd::bass, 8) == -3 && kt.semisAt (ep, bd::bass, 16) == 0 && kt.semisAt (ep, bd::bass, 1) == 0;
                kp->keyPressed (juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0));
                kp->mouseDown (ev (b2, b2, sh, false)); kp->mouseUp (ev (b2, b2, sh, false));
                kp->keyPressed (juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0));
                const bool cpy = kt.semisAt (ep, bd::bass, 16) == 2 && kt.semisAt (ep, bd::bass, 20) == 5 && kt.semisAt (ep, bd::bass, 24) == -3;
                kp->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
                juce::MouseWheelDetails wd; wd.deltaX = 0.f; wd.deltaY = 0.1f; wd.isReversed = wd.isSmooth = wd.isInertial = false;
                const auto wp = kp->cellRect (bd::bass, 32).getCentre();
                kp->mouseWheelMove (ev (wp, wp, 0, false), wd); kp->mouseWheelMove (ev (wp, wp, 0, false), wd);
                const bool wh = kt.semisAt (ep, bd::bass, 32) == 2 && kt.hitAt (ep, bd::bass, 32) == 1;
                check (dr && bx && cpy && wh, juce::String ("step pitch on the grid: drag ") + (dr ? "ok" : "NO") + ", box " + (bx ? "ok" : "NO") + ", copy / paste " + (cpy ? "ok" : "NO") + ", wheel " + (wh ? "ok" : "NO"));
                {
                    // NOTE PITCH: one note only. In PITCH mode a click picks a note (it stays lit); the NOTE knob moves that
                    // note and no other; the rank's ROW PITCH stays; a new note starts at the picked note's pitch
                    kp->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
                    const float rowWas = kt.rs[bd::bass].pitch.load();
                    const auto c36 = kp->cellRect (bd::bass, 36).getCentre();
                    kp->mouseDown (ev (c36, c36, lb, false)); kp->mouseUp (ev (c36, c36, lb, false));
                    const bool kept = kt.hitAt (ep, bd::bass, 36) > 0;
                    auto& nk = kp->noteKnob();
                    const bool on = nk.isEnabled() && nk.isVisible() && nk.getWidth() > 10;
                    nk.setValue (4.0, juce::sendNotificationSync);
                    const bool one = kt.semisAt (ep, bd::bass, 36) == 4 && kt.semisAt (ep, bd::bass, 40) == 0 && kt.semisAt (ep, bd::bass, 44) == 0 && kt.rs[bd::bass].pitch.load() == rowWas;
                    const auto c37 = kp->cellRect (bd::bass, 37).getCentre();
                    kp->mouseDown (ev (c37, c37, lb, false)); kp->mouseUp (ev (c37, c37, lb, false));
                    const bool carry = kt.hitAt (ep, bd::bass, 37) > 0 && kt.semisAt (ep, bd::bass, 37) == 4 && (int) nk.getValue() == 4;
                    nk.setValue (-7.0, juce::sendNotificationSync);
                    const bool sep = kt.semisAt (ep, bd::bass, 37) == -7 && kt.semisAt (ep, bd::bass, 36) == 4;
                    save (*kp, "_notepitch.png");
                    check (kept && on && one && carry && sep, juce::String ("NOTE PITCH: click picks ") + (kept ? "ok" : "NO") + ", knob on " + (on ? "ok" : "NO")
                           + ", one note only " + (one ? "ok" : "NO") + ", new note carries the pitch " + (carry ? "ok" : "NO") + ", each note apart " + (sep ? "ok" : "NO"));
                    kt.setStep (ep, bd::bass, 37, 0); kt.setSemis (ep, bd::bass, 36, 0);
                }
                save (*kp, "_pitch4.png");
                kp->setZoomSteps (256); save (*kp, "_pitch16.png"); kp->setZoomSteps (64);
                btn (*kp, "HIT")->setToggleState (true, juce::sendNotificationSync);
                save (*kp, "_pitchhit.png");
                {
                    juce::MemoryBlock mb; proc.getStateInformation (mb);
                    MeltdeckProcessor p2; p2.prepareToPlay (48000.0, 512);
                    p2.setStateInformation (mb.getData(), (int) mb.getSize());
                    auto& k2 = p2.getKit (0);
                    const bool loaded = k2.hitAt (ep, bd::bass, 4) == 1;
                    check (loaded && k2.semisAt (ep, bd::bass, 4) == 5 && k2.semisAt (ep, bd::bass, 8) == -3 && k2.semisAt (ep, bd::bass, 32) == 2 && k2.semisAt (ep, bd::bass, 12) == 2, "step pitch is saved with the session");
                }
                // a knob shows its name and value over it while it turns, also the rank knobs
                ui::Knob* pk = nullptr;
                std::function<void (juce::Component&)> fk = [&] (juce::Component& c2) { for (auto* ch : c2.getChildren()) if (auto* k2 = dynamic_cast<ui::Knob*> (ch); k2 != nullptr && k2->isVisible() && k2->getWidth() > 10 && k2->popupName.endsWith (" ROW PITCH")) pk = k2; };
                fk (*kp);
                if (pk != nullptr)
                {
                    const double was = pk->getValue();
                    pk->setValue (3.0, juce::sendNotificationSync); pk->flashValue();
                    pb->setToggleState (true, juce::sendNotificationSync);
                    save (*e4, "_knobtip.png");
                    btn (*kp, "HIT")->setToggleState (true, juce::sendNotificationSync);
                    const auto t = pk->shownTip();
                    check (t.contains ("PITCH") && t.contains ("+3 st") && ui::knobReadout.contains ("+3 st"), "knob: name and value over the knob: " + t);
                    pk->typeAndCommit ("-4"); const bool ty = pk->getValue() == -4.0;
                    check (ty, "knob: a typed pitch");
                    pk->setValue (was, juce::sendNotificationSync);
                }
                else check (false, "knob: the rank's PITCH knob is there");
                {
                    proc.undoTick(); pump (50); proc.undoTick(); pump (700); proc.undoTick();
                    kt.setSemis (ep, bd::bass, 40, 7);
                    proc.undoTick(); pump (700); proc.undoTick();
                    proc.undo();
                    const int back = kt.semisAt (ep, bd::bass, 40);
                    proc.redo();
                    check (back == 0 && kt.semisAt (ep, bd::bass, 40) == 7, "step pitch: undo and redo");
                    kt.setSemis (ep, bd::bass, 40, 0);
                }
                {
                    // a knob on a MIDI controller: the name and value show
                    const auto pid = Params::d (0, "gain");
                    const float was = proc.apvts.getParameter (pid)->getValue();
                    juce::AudioBuffer<float> mb2 (2, 512); juce::MidiBuffer mm;
                    auto cc = [&] (int v) { mm.clear(); mm.addEvent (juce::MidiMessage::controllerEvent (3, 99, v), 0); mb2.clear(); proc.processBlock (mb2, mm); };
                    proc.setLearnTarget (proc.targetForParam (pid)); cc (64); ui::knobReadout.clear(); cc (30);
                    for (int i = 0; i < 6; ++i) pump (40);
                    check (ui::knobReadout.containsIgnoreCase (proc.describeTarget (proc.targetForParam (pid))), "a MIDI controller knob shows what it moves: " + ui::knobReadout);
                    proc.clearMappingsFor (proc.targetForParam (pid));
                    proc.apvts.getParameter (pid)->setValueNotifyingHost (was);
                }
                kp->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            }

            {
                // the loop's waveform stays on screen on the KIT tab with KIT ON: an old "kit scope only" choice, and a full duck too
                ui::Waveform* wv = nullptr;
                std::function<void (juce::Component&)> fw = [&] (juce::Component& c2) { for (auto* ch : c2.getChildren()) { if (! ch->isVisible()) continue; if (auto* w2 = dynamic_cast<ui::Waveform*> (ch); w2 != nullptr && w2->getWidth() > 50) wv = w2; fw (*ch); } };
                fw (me->box (ui::zWave));
                const float kitWas = proc.apvts.getRawParameterValue (Params::d (0, "kit"))->load(), duckWas = proc.apvts.getRawParameterValue (Params::d (0, "lkDuck"))->load();
                const float lduWas = proc.uiLkDuck[0].load();
                proc.apvts.state.setProperty ("kitScr0", 0, nullptr);
                setParam (proc, Params::d (0, "kit"), 1.f); setParam (proc, Params::d (0, "lkDuck"), 1.f);
                auto lit = [&] (float duck)
                {
                    proc.uiLkDuck[0].store (duck);
                    auto im = wv->createComponentSnapshot (wv->getLocalBounds(), true, 1.f);
                    int n2 = 0;
                    for (int y = 12; y < im.getHeight() / 2 - 4; ++y) for (int x = 2; x < im.getWidth() - 2; ++x) n2 += im.getPixelAt (x, y).getBrightness() > 0.35f ? 1 : 0;
                    return n2;
                };
                const int open = wv != nullptr ? lit (0.f) : 0, ducked = wv != nullptr ? lit (1.f) : 0;
                check (wv != nullptr && wv->kitTab && open > wv->getWidth() * wv->getHeight() / 8 && ducked > open / 2, "KIT tab: the loop's waveform stays on screen (" + juce::String (open) + " lit pixels, " + juce::String (ducked) + " fully ducked)");
                proc.uiLkDuck[0].store (0.f);
                save (*e4, "_loopwave.png");
                proc.uiLkDuck[0].store (lduWas);
                setParam (proc, Params::d (0, "kit"), kitWas); setParam (proc, Params::d (0, "lkDuck"), duckWas);
                proc.apvts.state.removeProperty ("kitScr0", nullptr);
            }

            // any layout: nothing covers anything, nothing leaves the board, every container shows its content
            auto sound = [&]
            {
                for (int z = 0; z < ui::numZones; ++z)
                {
                    if (me->isPoppedOut (z)) continue;
                    const auto r = me->box (z).getBounds();
                    if (r.getWidth() < 20 || r.getHeight() < 14 || ! me->box (z).getParentComponent()->getLocalBounds().contains (r) || me->box (z).content.getWidth() < 10) { std::cout << "  LAYOUT " << ui::zoneNames[z] << " " << r.toString() << "\n"; return false; }
                    for (int y = z + 1; y < ui::numZones; ++y) if (! me->isPoppedOut (y) && r.intersects (me->box (y).getBounds())) return false;
                }
                return true;
            };
            juce::Random rnd (5);
            bool good = sound();
            for (int i = 0; i < 60 && good; ++i)
            {
                me->swapZones (rnd.nextInt (ui::numZones), rnd.nextInt (ui::numZones));
                if (auto* bar = me->borderBar (rnd.nextInt (5)); bar != nullptr && bar->isVisible()) { bar->onDrag (0, true); bar->onDrag (rnd.nextInt (1200) - 600, false); bar->onDone(); }
                good = sound() && ui::LayoutTree().set (ui::prefs().layout);
            }
            check (good, "layout: 60 random swaps and border drags, no container covers another or is lost");
            check (! ui::LayoutTree().set ("1:C(100:top)") && ! ui::LayoutTree().set ("") && ! ui::LayoutTree().set ("1:C(1:top,1:top,1:deck,1:wave,1:screen,1:kit,1:cards,1:rack)"), "layout: a broken layout text is refused");
            me->setLayoutText (ui::LayoutTree::classicText());
            save (*e4, "_classic.png");
            check (sound() && me->box (ui::zKit).scale == 1.f && me->box (ui::zScreen).scale == 1.f && me->box (ui::zDeck).scale == 1.f, "layout: the Classic template fits without shrinking");
            me->setLayoutText (ui::LayoutTree::defaultText());
            bool full = true;
            for (int z = 0; z < ui::numZones; ++z) full &= me->box (z).scale == 1.f;
            check (full, "layout: the default fits without shrinking");
            me->swapZones (ui::zTop, ui::zScreen);
            save (*e4, "_swap.png");
            me->swapZones (ui::zTop, ui::zScreen);

            // own window: the kit goes, works there (keys too), and comes back
            me->popOut (ui::zKit, { 100, 100, 1500, 800 });
            auto& kb = me->box (ui::zKit);
            kp = findKit (kb);
            const bool out = me->isPoppedOut (ui::zKit) && ! e4->isParentOf (&kb) && kp != nullptr && MeltdeckEditor::of (*kp) == me && sound() && ui::prefs().windows.count (ui::zKit) == 1;
            save (*kb.getParentComponent(), "_window.png");
            save (*e4, "_without_kit.png");
            me->setRackOpen (true); me->setRackOpen (false);
            me->dock (ui::zKit);
            const bool in = ! me->isPoppedOut (ui::zKit) && e4->isParentOf (&kb) && kb.scale == 1.f && findKit (kb) != nullptr && ui::prefs().windows.empty() && sound();
            check (out && in, juce::String ("own window: the KIT goes out ") + (out ? "ok" : "NO") + " and comes back " + (in ? "ok" : "NO"));

            // a profile keeps all of it
            ui::prefs().rowCol[bd::kick] = juce::Colour (0xff12ab34); ui::prefs().deckC[0] = juce::Colour (0xffaa22ee);
            me->setLayoutText (ui::LayoutTree::kitFirstText());
            const auto pf = ui::UiPrefs::folder().getChildFile ("test look.xml");
            const bool saved = ui::prefs().save (pf);
            { const int g = ui::prefs().gen; ui::prefs() = ui::UiPrefs(); ui::prefs().gen = g + 1; me->prefsApplied(); }
            const bool reset = ui::prefs().order[0] == bd::sub && ui::deckCol[0] == juce::Colour (0xffff3b30);
            me->applyProfile (pf);
            for (int i = 0; i < 3; ++i) { rms (proc, 4); pump (33); }
            kp = findKit (me->box (ui::zKit));
            const bool back = ui::prefs().order[0] == bd::hat && ui::prefs().rowCol[bd::kick] == juce::Colour (0xff12ab34) && ui::deckCol[0] == juce::Colour (0xffaa22ee)
                              && ui::prefs().layout == ui::LayoutTree::kitFirstText() && me->box (ui::zKit).getY() < me->box (ui::zWave).getY() && kp != nullptr && sound();
            save (*e4, "_profile.png");
            check (saved && reset && back, juce::String ("profile: saved ") + (saved ? "ok" : "NO") + ", default " + (reset ? "ok" : "NO") + ", opened again ok " + (back ? "ok" : "NO"));
            e4.reset();
            std::unique_ptr<juce::AudioProcessorEditor> e5 (proc.createEditor());   // the next start: the same look
            auto* m5 = dynamic_cast<MeltdeckEditor*> (e5.get());
            check (m5->box (ui::zKit).getY() < m5->box (ui::zWave).getY() && ui::deckCol[0] == juce::Colour (0xffaa22ee), "the next start keeps the look");
            { const int g = ui::prefs().gen; ui::prefs() = ui::UiPrefs(); ui::prefs().gen = g + 1; m5->prefsApplied(); ui::prefs().keep(); }
            e5.reset();
            kt.lenIdx[ep].store (li);
        }
        proc.apvts.state.setProperty ("focus0", 8, nullptr);
        proc.apvts.state.setProperty ("scr0", 0, nullptr);
    }
    // ---- movable slices: SLICE HERE moves the set, dragging one line moves only that slice ----
    {
        auto& dk = proc.getDeck (0);
        setParam (proc, Params::d (0, "pads"), 1.f);
        setParam (proc, Params::d (0, "sliceMode"), 0.f);
        dk.resetSlices();
        std::vector<double> a, b, c;
        dk.getSlicesForGui (a);
        const double to = (a.empty() ? 0.0 : a[0]) + 44100.0;
        dk.sliceHere (to);
        dk.getSlicesForGui (b);
        check (! a.empty() && dk.sliceManual.load() == (int) a.size() && b.size() == a.size() && std::abs (b[0] - to) < 1.0
               && std::abs ((b.back() - a.back()) - 44100.0) < 1.0, "SLICE HERE moves the whole slice set (" + juce::String ((int) b.size()) + " slices)");
        if (b.size() > 2)
        {
            dk.moveSlice (1, b[1] + 1000.0);
            dk.getSlicesForGui (c);
            check (std::abs (c[1] - b[1] - 1000.0) < 1.0 && std::abs (c[0] - b[0]) < 1.0 && std::abs (c[2] - b[2]) < 1.0,
                   "dragging one slice line moves only that slice");
        }
        dk.resetSlices();
        check (dk.sliceManual.load() == 0, "RESET goes back to the slices from Slice By");
        setParam (proc, Params::d (0, "pads"), 0.f);
    }
    // ---- master limiter: full volume stays under the ceiling and is louder than before (no squash at 0.9) ----
    {
        setParam (proc, "mgain", 2.f);
        float pk = 0.f;
        for (int b = 0; b < 60; ++b) { rms (proc, 1); pk = juce::jmax (pk, lastBlockPeak (proc)); }
        check (pk <= 0.967f, "master limiter: peaks stay under -0.3 dBFS at full volume (" + juce::String (pk, 3) + ")");
        setParam (proc, "mgain", 1.f);
    }
    // ---- LOOP DRAG OUT: a bounce of the loop, dry and with an effect printed on it ----
    {
        auto dry = proc.exportLoop (0, 1, 0);
        auto gl = proc.exportLoop (0, 1, 4);
        auto asSet = proc.exportLoop (0, 1, -1);
        check (dry.size() == 1 && gl.size() == 1 && asSet.size() == 1, "loop drag: dry, + Glitch and FX-as-set each give one WAV");
        if (dry.size() == 1 && gl.size() == 1)
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            auto readAll = [&] (const juce::String& path)
            {
                juce::AudioBuffer<float> b;
                if (std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (path))); rd != nullptr)
                { b.setSize (2, (int) rd->lengthInSamples); rd->read (&b, 0, b.getNumSamples(), 0, true, true); }
                return b;
            };
            auto a = readAll (dry[0]), b = readAll (gl[0]);
            double diff = 0.0, e = 0.0;
            const int n = juce::jmin (a.getNumSamples(), b.getNumSamples());
            for (int i = 0; i < n; ++i) { diff += std::abs (a.getSample (0, i) - b.getSample (0, i)); e += std::abs (a.getSample (0, i)); }
            check (n > 1000 && e > 1.0, "loop drag: the dry bounce has sound (" + juce::String (n) + " samples)");
            check (diff > 0.05 * e, "loop drag: + Glitch differs from dry (" + juce::String (diff / juce::jmax (1.0e-9, e), 2) + ")");
        }
    }
    // ---- launch grid, pause to START, master transport ----
    {
        for (int i = 0; i < Params::numDecks; ++i) setParam (proc, Params::d (i, "route"), 0.f);
        proc.loadFile (1, file);   // an older test left deck 2 empty
        pump (200);
        setParam (proc, Params::d (1, "wrap"), 1.f);
        setParam (proc, Params::d (1, "kit"), 0.f);
        auto& d1 = proc.getDeck (1);
        if (d1.uiPlaying.load()) { proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1); rms (proc, 4); }
        setParam (proc, "launchQ", 3.f);   // 1/4
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
        rms (proc, 1);
        bool sawWait = d1.uiPending.load() || d1.uiPlaying.load();
        int blocks = 1;
        while (! d1.uiPlaying.load() && blocks < 120) { rms (proc, 1); ++blocks; }
        check (sawWait && d1.uiPlaying.load() && blocks <= 60, "launch grid 1/4: PLAY waits for the next beat, then starts (" + juce::String (blocks) + " blocks)");
        setParam (proc, "pauseToStart", 1.f);
        rms (proc, 20);
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
        rms (proc, 4);
        const double sp = d1.startPos();
        check (! d1.uiPlaying.load() && std::abs (d1.uiPos.load() - sp) < 2.0, "pause returns to START exactly (" + juce::String (d1.uiPos.load(), 0) + " vs " + juce::String (sp, 0) + ")");
        // master: one press stops all, the next starts all loaded decks together
        if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        rms (proc, 60);
        proc.sendCommand (MeltdeckProcessor::CmdType::MasterToggle, 0);
        rms (proc, 4);
        bool anyOn = false;
        for (int i = 0; i < Params::numDecks; ++i) anyOn |= proc.getDeck (i).uiPlaying.load();
        proc.sendCommand (MeltdeckProcessor::CmdType::MasterToggle, 0);
        rms (proc, 60);
        check (! anyOn && proc.getDeck (0).uiPlaying.load() && d1.uiPlaying.load(), "master play / pause: all stop, then the loaded decks start together");
        setParam (proc, "launchQ", 0.f);
        setParam (proc, "pauseToStart", 0.f);
    }
    // ---- pickwhip duck: deck 2 cabled into deck 1 is pressed under it, band by band ----
    {
        setParam (proc, Params::d (1, "route"), 1.f);   // deck 2 -> deck 1
        setParam (proc, Params::d (1, "duck"), 1.f);
        float most = 0.f;
        for (int b = 0; b < 120; ++b) { rms (proc, 1); most = juce::jmin (most, proc.uiDuckDb[1].load()); }
        setParam (proc, Params::d (1, "duck"), 0.f);
        rms (proc, 4);
        check (most < -1.f && proc.uiDuckDb[1].load() == 0.f, "pickwhip duck: the routed deck is compressed under its target (" + juce::String (most, 1) + " dB), off = 0 dB");
        setParam (proc, Params::d (1, "route"), 0.f);
    }
    // ---- live scope: the deck's sound is written in chunks for the KIT ON waveform ----
    {
        const auto& lv = proc.getDeck (0).live;
        const int w0 = lv.write.load();
        rms (proc, 20);
        float peak = 0.f;
        for (int k = 0; k < LiveScope::size; ++k) peak = juce::jmax (peak, lv.mx[(size_t) k]);
        check (lv.write.load() != w0 && peak > 0.01f, "live scope: deck output scrolls into the ring (peak " + juce::String (peak, 3) + ")");
    }
    {
        // SWING is heard: a hit on the "and" of beat 1 (step 3) comes later with SW8 66% than straight; the drag-out has it too
        auto& k = proc.getKit (0);
        if (auto kb = k.getKitForGui())
        {
            int r = -1;
            for (int q = 0; q < bd::numRows && r < 0; ++q) if (! kb->rows[q].empty()) r = q;
            const int p = 3;
            std::vector<int> saved;
            for (int st = 0; st < bd::maxSteps; ++st) saved.push_back (k.pat[p][r][st].load());
            const float sw0 = k.swing.load(); const int g0 = k.swingGrid.load(); const bool rsw = k.rs[r].swing.load();
            for (int st = 0; st < bd::maxSteps; ++st) k.pat[p][r][st].store (0);
            k.pat[p][r][2].store (1);
            auto onset = [&] (bool swung)
            {
                k.rs[r].swing.store (swung); k.swingGrid.store (1); k.swing.store (0.66f);
                juce::AudioBuffer<float> b;
                k.renderSequence (1 << r, { p }, 120.0, 44100.0, false, false, false, b);
                for (int i = 0; i < b.getNumSamples(); ++i) if (std::abs (b.getSample (0, i)) > 1.0e-4f) return i;
                return -1;
            };
            const int straight = onset (false), late = onset (true);
            const int want = (int) std::round (0.32 * 2.0 * 0.25 * 0.5 * 44100.0);   // (2 x 0.66 - 1) x 2 sixteenths at 120 BPM
            check (straight >= 0 && late >= 0 && std::abs ((late - straight) - want) < 200,
                   "SWING (1/8, 66%) moves the \"and\" late by " + juce::String ((late - straight) / 44.1, 1) + " ms (want " + juce::String (want / 44.1, 1) + " ms), in the drag-out too");
            for (int st = 0; st < bd::maxSteps; ++st) k.pat[p][r][st].store (saved[(size_t) st]);
            k.swing.store (sw0); k.swingGrid.store (g0); k.rs[r].swing.store (rsw);
        }
    }
    // ---- swing + duplicate deck: art dragged from deck 1 to deck 3 copies the track and the kit ----
    {
        proc.getKit (0).rs[bd::hat].swing.store (true);
        proc.getKit (0).swing.store (0.66f);
        proc.getDeck (0).startPoint.store (44100.0 * 2.0);
        check (proc.duplicateDeck (0, 2), "duplicate deck 1 -> deck 3");
        pump (300);
        auto s2 = proc.getDeck (2).getSampleForGui();
        check (s2 != nullptr && s2->file == file && proc.getKit (2).rs[bd::hat].swing.load() && std::abs (proc.getKit (2).swing.load() - 0.66f) < 1e-4f
               && std::abs (proc.getDeck (2).startPoint.load() - 88200.0) < 1.0,
               "duplicate: same track, kit swing ranks and amount, START copied");
    }
    // ---- undo / redo ----
    {
        proc.undoTick(); pump (50); proc.undoTick();
        const float b0 = proc.apvts.getRawParameterValue ("bpm")->load();
        proc.getKit (0).rs[bd::kick].swing.store (true);
        setParam (proc, "bpm", b0 + 10.f);
        const bool u = proc.undo();
        const float b1 = proc.apvts.getRawParameterValue ("bpm")->load();
        const bool sw1 = proc.getKit (0).rs[bd::kick].swing.load();
        const bool r = proc.redo();
        const float b2 = proc.apvts.getRawParameterValue ("bpm")->load();
        check (u && r && std::abs (b1 - b0) < 0.01f && ! sw1 && std::abs (b2 - (b0 + 10.f)) < 0.01f && proc.getKit (0).rs[bd::kick].swing.load(),
               "undo puts BPM and a rank's swing back, redo does them again");
        proc.undo();
    }
    // ---- split steps (2 x 1/32), pad banks, slice len ----
    {
        auto& kit = proc.getKit (0);
        auto kd = kit.getKitForGui();
        int kr = -1;
        if (kd != nullptr) for (int r = 0; r < bd::numRows; ++r) if (bd::isDrumRow (r) && ! kd->rows[r].empty()) { kr = r; break; }
        if (kr >= 0)
        {
            auto energy = [] (const juce::AudioBuffer<float>& b, int from, int to)
            { double e = 0; for (int c = 0; c < b.getNumChannels(); ++c) for (int i = juce::jmax (0, from); i < juce::jmin (to, b.getNumSamples()); ++i) e += b.getSample (c, i) * b.getSample (c, i); return e; };
            const int D = 3;
            const double bpm = 120.0, sr = 44100.0, spStep = 0.25 * 60.0 / bpm * sr;
            kit.clearPattern (D); kit.lenIdx[D].store (0);
            const float sus0 = kit.rs[kr].sustain.load();
            kit.rs[kr].sustain.store (0.05f);   // a short stab: the first hit is gone before the half step
            kit.setStep (D, kr, 0, 1, 120);
            juce::AudioBuffer<float> one, two;
            kit.renderOffline (1 << kr, D, bpm, sr, one);
            kit.setSplit (D, kr, 0, true);
            kit.renderOffline (1 << kr, D, bpm, sr, two);
            const int h0 = (int) (spStep * 0.5) + 20, h1 = (int) spStep;
            check (energy (two, h0, h1) > energy (one, h0, h1) * 3.0 + 1e-9, "split step: a second hit plays a 1/32 later");
            kit.setStep (D, kr, 0, 0);
            check (! kit.splitAt (D, kr, 0), "clearing a step clears its split");
            // undo covers splits
            kit.setStep (D, kr, 4, 1, 100);
            proc.undoTick(); pump (50); proc.undoTick(); pump (700); proc.undoTick();
            kit.setSplit (D, kr, 4, true);
            proc.undo();
            check (! kit.splitAt (D, kr, 4), "undo removes a split");
            kit.clearPattern (D);
            kit.rs[kr].sustain.store (sus0);
        }
        else check (false, "split test: deck 1 has a kit with a drum rank");
        // banks: 4 x 9 pads, MIDI ch 10 notes 36-71; slice len and bank are copied with the deck
        check (kit.padForNote (9, 36) == 0 && kit.padForNote (9, 36 + 9 * 2 + 4) == 22 && kit.padRow[22].load() == bd::notes && kit.padHit[22].load() == 3,
               "pad banks: bank 3 pad 5 = melody slice 4 (pad 1 is NEXT), MIDI note 58");
        kit.padLen.store (5); kit.padBank.store (3); kit.bankName[1] = "Toms";
        proc.getKit (3).copySettingsFrom (kit);
        check (proc.getKit (3).padLen.load() == 5 && proc.getKit (3).padBank.load() == 3 && proc.getKit (3).bankName[1] == "Toms" && proc.getKit (3).bankName[0].isEmpty(),
               "slice len, pad bank and tab names copy with the kit");
        kit.padLen.store (0); kit.padBank.store (0); kit.bankName[1].clear();
        // melody phrase: slices in time order that join up; a NEXT pad steps through them
        if (auto kd2 = kit.getKitForGui(); kd2 != nullptr && kd2->rows[bd::notes].size() >= 3)
        {
            const auto& m = kd2->rows[bd::notes];
            bool joined = true;
            for (size_t i = 0; i + 1 < m.size(); ++i) joined &= m[i].start < m[i + 1].start && (std::abs (m[i].start + m[i].len - m[i + 1].start) < 0.051 * 44100.0 + 1.0 || m[i].len >= 1.0 * 44100.0);
            check (joined, "melody slices are one phrase: in time order, each ends where the next starts (" + juce::String ((int) m.size()) + " slices)");
            if (kd2->cutVersion >= 3 && m[0].name.startsWith ("CHOP"))
            {
                // MELODY CHOPS: one phrase cut into 16 equal parts that join exactly and never overlap
                bool exact = (int) m.size() == bd::maxHits;
                double mn = 1e18, mx = 0.0;
                for (size_t i = 0; i < m.size(); ++i)
                {
                    mn = juce::jmin (mn, m[i].len); mx = juce::jmax (mx, m[i].len);
                    if (i + 1 < m.size()) exact &= std::abs (m[i].start + m[i].len - m[i + 1].start) < 2.0;
                }
                const double secs = (m.back().start + m.back().len - m.front().start) / kd2->src->sampleRate;
                std::cout << "    MELODY CHOPS: " << m.size() << " chops over " << secs << " s, " << mn / kd2->src->sampleRate << " .. " << mx / kd2->src->sampleRate << " s each\n";
                check (exact && mx - mn < 0.05 * mx + 2.0, "MELODY CHOPS: 16 equal chops of one phrase, joined, no overlap (" + juce::String ((int) m.size()) + ")");
            }
            else check (false, "MELODY CHOPS: a new cut (v3) names the melody slices CHOP 1..16 (version " + juce::String (kd2->cutVersion) + ", " + m[0].name + ")");
            {
                // RESCAN ONE RANK: only MELODY is cut again; the other ranks, the pattern and the other slice edits stay
                const auto keepKit = std::make_shared<bd::KitData> (*kd2);
                const auto keepEdits = proc.apvts.state.getProperty (proc.sliceEditsKey (0)).toString();
                auto fake = std::make_shared<bd::KitData> (*kd2);
                fake->rows[bd::notes].resize (2);
                fake->rows[bd::notes][1].cutStart = fake->rows[bd::notes][1].start; fake->rows[bd::notes][1].start += 100.0;   // an edit on the old melody
                const bool hasKick = ! fake->rows[bd::kick].empty();
                if (hasKick) { fake->rows[bd::kick][0].cutStart = fake->rows[bd::kick][0].start; fake->rows[bd::kick][0].start += 50.0; }   // an edit elsewhere
                kit.setKit (fake, true);
                proc.saveSliceEdits (0, *fake);
                const int pat = kit.editPat.load();
                std::vector<int> stepsBefore;
                for (int r = 0; r < bd::numRows; ++r) for (int st = 0; st < 16; ++st) stepsBefore.push_back (kit.pat[pat][r][st].load());
                proc.rescanRank (0, bd::notes);
                for (int i = 0; i < 400 && proc.rankScanBusy.load() >= 0; ++i) pump (25);
                pump (20);
                auto after = kit.getKitForGui();
                bool othersSame = after != nullptr, melNew = false, kickEdit = false, stepsSame = true, oldKept = false;
                if (after != nullptr)
                {
                    melNew = (int) after->rows[bd::notes].size() == (int) keepKit->rows[bd::notes].size() && after->rows[bd::notes][0].name == keepKit->rows[bd::notes][0].name;
                    for (int r = 0; r < bd::numRows; ++r)
                    {
                        if (r == bd::notes) continue;
                        othersSame &= after->rows[r].size() == fake->rows[r].size();
                        for (size_t i = 0; othersSame && i < after->rows[r].size(); ++i) othersSame &= std::abs (after->rows[r][i].start - fake->rows[r][i].start) < 0.5 && std::abs (after->rows[r][i].len - fake->rows[r][i].len) < 0.5;
                    }
                    kickEdit = ! hasKick || after->rows[bd::kick][0].cutStart >= 0.0;
                    int q = 0;
                    for (int r = 0; r < bd::numRows; ++r) for (int st = 0; st < 16; ++st) stepsSame &= kit.pat[pat][r][st].load() == stepsBefore[(size_t) q++];
                    const auto ev = proc.apvts.state.getProperty (proc.sliceEditsKey (0)).toString();
                    oldKept = ev.contains (";" + juce::String (bd::notes) + ":1:") || ev.contains ("|" + juce::String (bd::notes) + ":1:");
                }
                check (othersSame && melNew && kickEdit && stepsSame && oldKept, juce::String ("RESCAN ONE RANK: MELODY cut again ") + (melNew ? "ok" : "NO") + ", other ranks same " + (othersSame ? "ok" : "NO")
                       + ", their edits stay " + (kickEdit ? "ok" : "NO") + ", pattern same " + (stepsSame ? "ok" : "NO") + ", old melody edit kept in the session " + (oldKept ? "ok" : "NO"));
                kit.setKit (keepKit, true);
                proc.apvts.state.setProperty (proc.sliceEditsKey (0), keepEdits, nullptr);
                proc.applySliceEdits (0, *keepKit);
            }
            const int slot = 2 * bd::numPads;   // bank 3 pad 1 = NEXT
            check (kit.padHit[slot].load() == bd::KitPlayer::padNextHit, "bank 3 pad 1 is a NEXT pad");
            setParam (proc, Params::d (0, "kit"), 1.f);
            kit.padNext[slot].store (0);
            for (int hitN = 0; hitN < 3; ++hitN) { proc.sendCommand (MeltdeckProcessor::CmdType::KitPad, 0, slot * 256 + 100); rms (proc, 2); proc.sendCommand (MeltdeckProcessor::CmdType::KitPadUp, 0, slot); rms (proc, 1); }
            check (kit.padNext[slot].load() == 3 % (int) m.size(), "NEXT pad: three hits = slices 1, 2, 3 (next is " + juce::String (kit.padNext[slot].load() + 1) + ")");
        }
        else check (false, "melody phrase test: deck 1's kit has 3+ melody slices");
    }
    // ---- CLICK (metronome) and time signature ----
    {
        for (int i = 0; i < Params::numDecks; ++i) if (proc.getDeck (i).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, i);
        rms (proc, 200);
        const double quiet = rms (proc, 100);
        setParam (proc, "metro", 1.f);
        const double click = rms (proc, 100);   // ~1.2 s at 120 BPM: two or three clicks
        setParam (proc, "metro", 0.f);
        check (click > quiet + 0.003, "CLICK: the metronome clicks on the master tempo (" + juce::String (click, 4) + " vs " + juce::String (quiet, 4) + ")");
        setParam (proc, "timeSig", 1.f);   // 3/4
        rms (proc, 1);
        auto& k0 = proc.getKit (0);
        const int li = k0.lenIdx[0].load();
        k0.lenIdx[0].store (0);
        check (k0.barSteps.load() == 12 && k0.patSteps (0) == 12, "3/4: a kit bar is 12 steps");
        setParam (proc, "timeSig", 4.f);   // 6/8
        rms (proc, 1);
        check (k0.barSteps.load() == 12, "6/8: a bar is six eighths (12 steps)");
        setParam (proc, "timeSig", 0.f);
        rms (proc, 1);
        k0.lenIdx[0].store (li);
        check (k0.barSteps.load() == 16, "back to 4/4: 16 steps a bar");
    }
    {
        // LOOP on / off (last, so its time does not move the timing tests): one click silences the loop, LOOP VOL stays
        // (measured on deck 1's own level: the master may still carry other tails here)
        setParam (proc, Params::d (0, "kit"), 0.f);
        setParam (proc, Params::d (0, "loopVol"), 1.f);
        if (! proc.getDeck (0).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 0);
        auto level = [&] { rms (proc, 20); float m = 0.f; for (int b = 0; b < 100; ++b) { rms (proc, 1); m = juce::jmax (m, proc.getDeck (0).uiPeak.load()); } return m; };
        const float on = level();
        setParam (proc, Params::d (0, "loopAud"), 0.f);
        const float off = level();
        setParam (proc, Params::d (0, "loopAud"), 1.f);
        const float back = level();
        setParam (proc, Params::d (0, "loopVol"), 0.f);   // what is left with the loop at 0 (decks routed in, effect tails)
        const float zero = level();
        setParam (proc, Params::d (0, "loopVol"), 1.f);
        check (on > 0.01f && off < on * 0.5f && off <= zero * 1.3f + 0.01f && std::abs (back - on) < on * 0.25f,
               "LOOP off silences the loop (peak " + juce::String (off, 4) + ", the same as LOOP VOL 0: " + juce::String (zero, 4) + "; on "
               + juce::String (on, 4) + "), on brings it back (" + juce::String (back, 4) + ")");
    }
    {
        // PITCH keeps the tempo, also with KEY off (last, so its time does not move the timing tests): a 440 Hz tone at
        // track 100 / master 125 with KEY off sounds 550 Hz; PITCH +12 = 1100 Hz, and the track runs exactly as fast
        for (int dd = 0; dd < 4; ++dd) if (proc.getDeck (dd).uiPlaying.load()) proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, dd);
        auto tone = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("meltdeck_tone440b.wav");
        {
            juce::AudioBuffer<float> b (2, 44100 * 8);
            for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 44100.0); b.setSample (0, i, v); b.setSample (1, i, v); }
            tone.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (tone), 44100.0, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        check (proc.loadFile (1, tone), "load test tone (PITCH)");
        // every setting back to its default (earlier tests leave effects on), the other decks silent
        for (auto* prm : proc.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm)) rp->setValueNotifyingHost (rp->getDefaultValue());
        for (int dd = 0; dd < 4; ++dd) if (dd != 1) setParam (proc, Params::d (dd, "gain"), 0.f);
        rms (proc, 60);   // the other decks' tails die away
        setParam (proc, Params::d (1, "sbpm"), 100.f);
        setParam (proc, Params::d (1, "sync"), 1.f);
        setParam (proc, Params::d (1, "wrap"), 1.f);
        setParam (proc, Params::d (1, "keylock"), 0.f);
        setParam (proc, Params::d (1, "kit"), 0.f);
        setParam (proc, "hostSync", 0.f);
        setParam (proc, "bpm", 125.f);
        auto freqOf = [&]
        {
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
            int crossings = 0; float prev = 0.f; long n = 0;
            for (int b = 0; b < 120; ++b)
            {
                buf.clear(); proc.processBlock (buf, midi);
                for (int i = 0; i < 512; ++i, ++n) { const float v = buf.getSample (0, i); if (prev <= 0.f && v > 0.f) ++crossings; prev = v; }
            }
            return crossings / (n / 44100.0);
        };
        auto adv = [&] (double& f)
        {
            // (a window that crosses the loop's wrap point is measured again)
            double d = -1.0;
            for (int tries = 0; tries < 4 && d < 0.0; ++tries)
            {
                const double a = proc.getDeck (1).uiPos.load();
                f = freqOf();
                d = proc.getDeck (1).uiPos.load() - a;
            }
            return d;
        };
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
        rms (proc, 150);   // the deck settles on the master tempo
        double f0 = 0.0, f12 = 0.0;
        const double d0 = adv (f0);
        setParam (proc, Params::d (1, "pitch"), 12.f);
        rms (proc, 20);
        const double d12 = adv (f12);
        setParam (proc, Params::d (1, "pitch"), 0.f);
        check (std::abs (f0 - 550.0) < 8.0 && std::abs (f12 - 1100.0) < 20.0 && std::abs (d12 / juce::jmax (1.0, d0) - 1.0) < 0.03,
               "PITCH +12 with KEY off: " + juce::String (f0, 0) + " -> " + juce::String (f12, 0) + " Hz, the tempo stays (" + juce::String (d12 / juce::jmax (1.0, d0), 3) + "x)");
        proc.sendCommand (MeltdeckProcessor::CmdType::PlayToggle, 1);
        setParam (proc, Params::d (1, "keylock"), 1.f);
        setParam (proc, "bpm", 120.f);
        proc.unloadDeck (1);
        tone.deleteFile();
    }
    // (last: it reloads the session, so the decks start over)
    {
        // SQUASH moved into the FX RACK as OTT: an old session with SQUASH (or a FX row unit) on gets the same as rack devices
        {
            setParam (proc, "mb_on", 1.f); setParam (proc, "mb_amt", 0.8f);
            setParam (proc, "rv_on", 1.f); setParam (proc, Params::targetID (6, 0), 0.f); setParam (proc, Params::targetID (6, 2), 1.f);   // REVERB cabled to deck 2
            juce::MemoryBlock mb; proc.getStateInformation (mb);
            proc.setStateInformation (mb.getData(), (int) mb.getSize());
            int ottAt = -1, revAt = -1;
            for (int q = 0; q < rk::numSlots; ++q) { if (proc.rack.typeAt (0, q) == rk::ott) ottAt = q; if (proc.rack.typeAt (2, q) == rk::reverb) revAt = q; }
            check (ottAt >= 0 && revAt >= 0 && std::abs (proc.rackParam (0, ottAt, "k1") - 0.8f) < 0.01f
                   && proc.apvts.getRawParameterValue ("mb_on")->load() < 0.5f && proc.apvts.getRawParameterValue ("rv_on")->load() < 0.5f,
                   "an old session: SQUASH becomes an OTT on MAIN (depth = its amount), a REVERB unit cabled to deck 2 joins DECK 2's chain");
            setParam (proc, Params::targetID (6, 0), 1.f); setParam (proc, Params::targetID (6, 2), 0.f);
            for (int b = 0; b < rk::numBuses; ++b) proc.rackClear (b);
        }
    }
    std::cout << (failures == 0 ? "ALL PASSED\n" : "FAILURES: " + juce::String (failures).toStdString() + "\n");
    return failures;
}
