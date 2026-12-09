#pragma once
#include "PluginProcessor.h"
#include "Skin.h"

// AUDIO: every audio setting in one window.
//   1 SPEAKERS + INPUT  the app's own device: out, in, sample rate, buffer (in a DAW the host sets these)
//   2 RECORDING         source, format, gain, monitor, bar sync
//   3 VIRTUAL OUT       a second device: the master to another app (BlackHole), and an extra input
class DevicePicker : public juce::Component, private juce::ChangeListener
{
public:
    std::function<void()> onChanged;
    DevicePicker (juce::AudioDeviceManager& m, bool rateAndBuffer) : dm (m), withRate (rateAndBuffer)
    {
        const char* names[] { "Output", "Input", "Sample rate", "Buffer" };
        for (int i = 0; i < (withRate ? 4 : 2); ++i)
        {
            addAndMakeVisible (box[i]); addAndMakeVisible (lab[i]);
            lab[i].setText (names[i], juce::dontSendNotification);
            box[i].setTitle (names[i]);
            box[i].onChange = [this, i] { pick (i); };
        }
        addAndMakeVisible (note);
        note.setColour (juce::Label::textColourId, juce::Colour (0xffff9a5c));
        note.setMinimumHorizontalScale (0.8f);
        dm.addChangeListener (this);
        refresh();
    }
    ~DevicePicker() override { dm.removeChangeListener (this); }

    void refresh()
    {
        const juce::ScopedValueSetter<bool> guard (filling, true);
        auto* type = dm.getCurrentDeviceTypeObject();
        if (type == nullptr) { dm.getAvailableDeviceTypes(); type = dm.getCurrentDeviceTypeObject(); }
        const auto s = dm.getAudioDeviceSetup();
        juce::String missing;
        for (int i = 0; i < 2; ++i)
        {
            box[i].clear (juce::dontSendNotification);
            box[i].addItem ("None", 1);
            const auto list = type != nullptr ? type->getDeviceNames (i == 1) : juce::StringArray();
            for (int k = 0; k < list.size(); ++k) box[i].addItem (list[k], k + 2);
            const auto now = i == 0 ? s.outputDeviceName : s.inputDeviceName;
            const int at = list.indexOf (now);
            box[i].setSelectedId (at >= 0 ? at + 2 : 1, juce::dontSendNotification);
            if (now.isNotEmpty() && at < 0) missing = now;
        }
        auto* dev = dm.getCurrentAudioDevice();
        if (withRate)
        {
            rates.clear(); sizes.clear();
            box[2].clear (juce::dontSendNotification); box[3].clear (juce::dontSendNotification);
            if (dev != nullptr)
            {
                const double sr = dev->getCurrentSampleRate();
                for (double r : dev->getAvailableSampleRates())
                {
                    rates.add (r);
                    box[2].addItem (juce::String (r / 1000.0, std::fmod (r, 1000.0) == 0.0 ? 0 : 1) + " kHz", rates.size());
                    if (std::abs (r - sr) < 1.0) box[2].setSelectedId (rates.size(), juce::dontSendNotification);
                }
                for (int b : dev->getAvailableBufferSizes())
                {
                    sizes.add (b);
                    box[3].addItem (juce::String (b) + " samples (" + juce::String (b * 1000.0 / juce::jmax (1.0, sr), 1) + " ms)", sizes.size());
                    if (b == dev->getCurrentBufferSizeSamples()) box[3].setSelectedId (sizes.size(), juce::dontSendNotification);
                }
            }
            box[2].setEnabled (dev != nullptr); box[3].setEnabled (dev != nullptr);
        }
        note.setText (missing.isNotEmpty() ? "\"" + missing + "\" is not connected. Pick another device."
                      : error.isNotEmpty() ? error : dev == nullptr ? juce::String ("No device is open.") : juce::String(), juce::dontSendNotification);
    }
    void resized() override
    {
        auto a = getLocalBounds();
        for (int i = 0; i < (withRate ? 4 : 2); ++i)
        {
            auto r = a.removeFromTop (30);
            lab[i].setBounds (r.removeFromLeft (110));
            box[i].setBounds (r.reduced (0, 2));
        }
        note.setBounds (a.removeFromTop (20));
    }
    static int heightFor (bool rate) { return (rate ? 4 : 2) * 30 + 20; }
    juce::ComboBox box[4];

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void pick (int i)
    {
        if (filling) return;
        auto s = dm.getAudioDeviceSetup();
        const int id = box[i].getSelectedId();
        const auto name = id > 1 ? box[i].getText() : juce::String();
        if (i == 0) s.outputDeviceName = name;
        if (i == 1) { s.inputDeviceName = name; s.useDefaultInputChannels = true; }
        if (i == 0) s.useDefaultOutputChannels = true;
        if (i == 2 && id > 0) s.sampleRate = rates[id - 1];
        if (i == 3 && id > 0) s.bufferSize = sizes[id - 1];
        error = dm.setAudioDeviceSetup (s, true);
        refresh();
        if (onChanged) onChanged();
    }
    juce::AudioDeviceManager& dm;
    bool withRate, filling = false;
    juce::Array<double> rates; juce::Array<int> sizes;
    juce::Label lab[4], note;
    juce::String error;
};

class AudioPanel : public juce::Component, private juce::Timer
{
public:
    // mainDevice: null in a plug-in. muteInput: the app's own "mute the input" switch (feedback guard)
    AudioPanel (MeltdeckProcessor& p, juce::AudioDeviceManager* mainDevice, juce::Value* muteInput, std::function<void()> save)
        : proc (p)
    {
        if (mainDevice != nullptr)
        {
            mainPick = std::make_unique<DevicePicker> (*mainDevice, true);
            mainPick->onChanged = save;
            addAndMakeVisible (*mainPick);
            addAndMakeVisible (testBtn);
            testBtn.onClick = [mainDevice] { mainDevice->playTestSound(); };
            if (muteInput != nullptr) { muteBtn.getToggleStateValue().referTo (*muteInput); addAndMakeVisible (muteBtn); }
        }
        auto combo = [this] (int i, const char* id, const char* name)
        {
            addAndMakeVisible (rec[i]); addAndMakeVisible (recLab[i]);
            recLab[i].setText (name, juce::dontSendNotification);
            rec[i].setTitle (name);
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id))) rec[i].addItemList (c->choices, 1);
            recAt[i] = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, rec[i]);
        };
        combo (0, "recSource", "Source"); combo (1, "recTarget", "Record to"); combo (2, "recFormat", "Format");
        lastSource = rec[0].getSelectedId();
        auto slide = [this] (int i, const char* id, const char* name, const char* suffix)
        {
            addAndMakeVisible (sl[i]); addAndMakeVisible (slLab[i]);
            slLab[i].setText (name, juce::dontSendNotification);
            sl[i].setTitle (name);
            sl[i].setSliderStyle (juce::Slider::LinearHorizontal);
            sl[i].setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 22);
            slAt[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, sl[i]);
            sl[i].textFromValueFunction = [i] (double v) { return i == 0 ? juce::String (v, 1) + " dB" : juce::String (juce::roundToInt (v * 100.0)) + " %"; };
            sl[i].valueFromTextFunction = [i] (const juce::String& t) { return i == 0 ? t.getDoubleValue() : t.getDoubleValue() / 100.0; };
            juce::ignoreUnused (suffix);
            sl[i].updateText();
        };
        slide (0, "inGain", "Gain", "dB"); slide (1, "inMon", "Hear the input", "%");
        addAndMakeVisible (syncBtn);
        syncAt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "recQuant", syncBtn);

        addAndMakeVisible (virtBtn);
        virtBtn.setToggleState (proc.getExternalIO().isEnabled(), juce::dontSendNotification);
        virtBtn.onClick = [this] { proc.setExternalIOEnabled (virtBtn.getToggleState()); syncVirtual(); };
        syncVirtual();
        setSize (560, (mainPick != nullptr ? DevicePicker::heightFor (true) + 34 : 40) + 30 * 6 + 110 + 3 * 34 + 30);
        startTimerHz (4);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (ui::plate2);
        for (int i = 0; i < 3; ++i)
        {
            static const char* t[] { "SPEAKERS + INPUT", "RECORDING", "VIRTUAL OUT (A SECOND DEVICE, FOR OTHER APPS)" };
            g.setColour (ui::text); g.setFont (juce::FontOptions (14.f, juce::Font::bold));
            g.drawText (t[i], 16, headY[i], getWidth() - 32, 24, juce::Justification::centredLeft);
            g.setColour (ui::text.withAlpha (0.25f)); g.fillRect (16, headY[i] + 25, getWidth() - 32, 1);
        }
        g.setFont (juce::FontOptions (13.f)); g.setColour (ui::text.withAlpha (0.85f));
        if (mainPick == nullptr)
            g.drawText ("Your DAW sets the device, the sample rate (" + juce::String (proc.getSampleRate() / 1000.0, 1) + " kHz) and the buffer.", 16, headY[0] + 32, getWidth() - 32, 24, juce::Justification::centredLeft);
        if (virtPick == nullptr)
            g.drawFittedText ("Off. Turn it on to send the master to another app (for example through BlackHole), or to record from one more input.",
                              16, headY[2] + 64, getWidth() - 32, 40, juce::Justification::topLeft, 2);
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (16, 8);
        auto head = [&] (int i) { headY[i] = a.getY(); a.removeFromTop (34); };
        head (0);
        if (mainPick != nullptr)
        {
            mainPick->setBounds (a.removeFromTop (DevicePicker::heightFor (true)));
            auto r = a.removeFromTop (30);
            r.removeFromLeft (110);
            testBtn.setBounds (r.removeFromLeft (110).reduced (0, 2)); r.removeFromLeft (12);
            muteBtn.setBounds (r);
        }
        else a.removeFromTop (34);
        head (1);
        for (int i = 0; i < 3; ++i) { auto r = a.removeFromTop (30); recLab[i].setBounds (r.removeFromLeft (110)); rec[i].setBounds (r.reduced (0, 2)); }
        for (int i = 0; i < 2; ++i) { auto r = a.removeFromTop (30); slLab[i].setBounds (r.removeFromLeft (110)); sl[i].setBounds (r); }
        { auto r = a.removeFromTop (30); r.removeFromLeft (110); syncBtn.setBounds (r); }
        head (2);
        virtBtn.setBounds (a.removeFromTop (28));
        if (virtPick != nullptr) virtPick->setBounds (a.removeFromTop (DevicePicker::heightFor (false)));
    }
    std::unique_ptr<DevicePicker> mainPick, virtPick;
    juce::ToggleButton virtBtn { "Send the master to a second device" };
    juce::ComboBox rec[3];

private:
    void syncVirtual()
    {
        const bool on = proc.getExternalIO().isEnabled();
        if (on && virtPick == nullptr) { virtPick = std::make_unique<DevicePicker> (proc.getExternalIO().getDeviceManager(), false); addAndMakeVisible (*virtPick); }
        if (! on) virtPick.reset();
        resized(); repaint();
    }
    void timerCallback() override
    {
        if (rec[0].getSelectedId() != lastSource) { lastSource = rec[0].getSelectedId(); proc.updateComputerCapture(); }
        if (proc.getExternalIO().isEnabled() != (virtPick != nullptr)) { virtBtn.setToggleState (proc.getExternalIO().isEnabled(), juce::dontSendNotification); syncVirtual(); }
    }
    MeltdeckProcessor& proc;
    int headY[3] {}, lastSource = 0;
    juce::TextButton testBtn { "TEST SOUND" };
    juce::ToggleButton muteBtn { "Mute the input (stops feedback)" }, syncBtn { "Bar sync: start and stop on the bar" };
    juce::Label recLab[3], slLab[2];
    juce::Slider sl[2];
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> recAt[3];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> slAt[2];
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAt;
};
