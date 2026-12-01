#pragma once
#include "PluginProcessor.h"
#include "Components.h"

namespace sp
{
inline void setParamPlain (juce::AudioProcessorValueTreeState& a, const juce::String& id, float v)
{
    if (auto* p = a.getParameter (id)) { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (v)); p->endChangeGesture(); }
}

/** Modal text prompt with one or more text fields. */
inline void askText (juce::Component* parent, const juce::String& title, const juce::StringArray& labels, const juce::StringArray& defaults,
                     std::function<void (juce::StringArray)> cb)
{
    auto* w = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon, parent);
    const int n = labels.size();
    for (int i = 0; i < n; ++i) w->addTextEditor ("f" + juce::String (i), defaults[i], labels[i]);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, cb, n] (int r)
    {
        if (r != 1) return;
        juce::StringArray v;  for (int i = 0; i < n; ++i) v.add (w->getTextEditorContents ("f" + juce::String (i)));
        cb (v);
    }), true);
}

//==============================================================================
/** Key & Scale: key, scale, per-note enable/disable, custom scales (save/load), Auto Key, MIDI control. */
class KeyScalePanel : public juce::Component, private juce::Timer
{
public:
    explicit KeyScalePanel (SPitchProcessor& p) : proc (p), apvts (p.apvts),
        autoAtt (apvts, ids::autoKey, autoBtn), midiAtt (apvts, ids::midiControl, midiBtn)
    {
        for (int i = 0; i < 12; ++i)
        {
            keyBtn[i].setButtonText (kKeyNames[i]);
            keyBtn[i].onClick = [this, i] { setParamPlain (apvts, ids::key, (float) i); if (juce::roundToInt (proc.apvts.getRawParameterValue (ids::scale)->load()) == kScaleCustom) setParamPlain (apvts, ids::scale, 0.f); };
            addAndMakeVisible (keyBtn[i]);
            noteBtn[i].setButtonText (kKeyNames[i]);
            noteBtn[i].onClick = [this, i] { toggleNote (i); };
            addAndMakeVisible (noteBtn[i]);
        }
        scaleBox.addItemList (juce::StringArray (kScaleNames, kNumScales), 1);
        scaleAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, ids::scale, scaleBox);   // after items exist
        autoBtn.setButtonText ("Auto Key");  midiBtn.setButtonText ("MIDI Control");
        applyBtn.setButtonText ("Apply detected key");
        applyBtn.onClick = [this]
        {
            if (! proc.engine.autoKeyValid()) return;
            setParamPlain (apvts, ids::key, (float) proc.engine.autoKeyRoot());
            setParamPlain (apvts, ids::scale, proc.engine.autoKeyMinor() ? 1.f : 0.f);
            setParamPlain (apvts, ids::autoKey, 0.f);
        };
        saveBtn.setButtonText ("Save custom scale…");  loadBtn.setButtonText ("Load scale");  delBtn.setButtonText ("Delete scale");
        saveBtn.onClick = [this] { askText (this, "Save scale", { "Name" }, { "My Scale" }, [this] (juce::StringArray v) { saveScale (v[0]); }); };
        loadBtn.onClick = [this] { showLibrary (false); };
        delBtn.onClick  = [this] { showLibrary (true); };
        for (auto* c : std::initializer_list<juce::Component*> { &scaleBox, &autoBtn, &midiBtn, &applyBtn, &saveBtn, &loadBtn, &delBtn, &detected }) addAndMakeVisible (c);
        detected.setColour (juce::Label::textColourId, theme::silver);
        startTimerHz (15);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::bg1.withAlpha (0.98f));
        g.setColour (theme::dim);  g.setFont (theme::font (row * 0.28f));
        g.drawText ("KEY", 24, (int) keyY, 80, (int) row, juce::Justification::centredLeft);
        g.drawText ("SCALE", 24, (int) scaleY, 80, (int) row, juce::Justification::centredLeft);
        g.drawText ("NOTES  (click to enable / disable – creates a custom scale)", 24, (int) noteY - (int) row, getWidth() - 48, (int) row, juce::Justification::centredLeft);
        g.drawText ("LIBRARY", 24, (int) libY, 80, (int) row, juce::Justification::centredLeft);
    }

    void resized() override
    {
        const float s = (float) getWidth() / 1000.f;
        row = 40.f * s;  keyY = 22.f * s;  scaleY = keyY + row * 1.5f;  noteY = scaleY + row * 3.1f;  libY = noteY + row * 1.9f;
        const int x0 = (int) (110 * s), bw = (int) ((getWidth() - x0 - 24 * s) / 12.f);
        for (int i = 0; i < 12; ++i)
        {
            keyBtn[i].setBounds (x0 + i * bw, (int) keyY, bw - 4, (int) row);
            noteBtn[i].setBounds (24 + (int) ((getWidth() - 48) / 12.f) * i, (int) noteY, (int) ((getWidth() - 48) / 12.f) - 4, (int) row);
        }
        scaleBox.setBounds (x0, (int) scaleY, (int) (230 * s), (int) row);
        autoBtn.setBounds (x0 + (int) (250 * s), (int) scaleY, (int) (130 * s), (int) row);
        midiBtn.setBounds (x0 + (int) (390 * s), (int) scaleY, (int) (160 * s), (int) row);
        detected.setBounds (x0, (int) (scaleY + row * 1.1f), (int) (330 * s), (int) row);  detected.setFont (theme::font (row * 0.4f));
        applyBtn.setBounds (x0 + (int) (340 * s), (int) (scaleY + row * 1.1f), (int) (200 * s), (int) row);
        saveBtn.setBounds (x0, (int) libY, (int) (200 * s), (int) row);
        loadBtn.setBounds (x0 + (int) (210 * s), (int) libY, (int) (140 * s), (int) row);
        delBtn.setBounds (x0 + (int) (360 * s), (int) libY, (int) (140 * s), (int) row);
    }

private:
    void timerCallback() override
    {
        const int key = juce::roundToInt (apvts.getRawParameterValue (ids::key)->load());
        const uint16_t base = proc.getBaseMask();
        for (int i = 0; i < 12; ++i) { keyBtn[i].setToggleState (i == key, juce::dontSendNotification); noteBtn[i].setToggleState (base & (1u << i), juce::dontSendNotification); }
        detected.setText (proc.engine.autoKeyValid()
            ? "Detected: " + juce::String (kKeyNames[proc.engine.autoKeyRoot()]) + (proc.engine.autoKeyMinor() ? " minor" : " major")
              + "  (" + juce::String (proc.engine.autoKeyScore(), 2) + ")"
            : "Detected: listening…", juce::dontSendNotification);
    }

    void toggleNote (int pc)
    {
        const uint16_t m = (uint16_t) (proc.getBaseMask() ^ (1u << pc));
        for (int i = 0; i < 12; ++i) setParamPlain (apvts, ids::custom (i), (m & (1u << i)) ? 1.f : 0.f);
        setParamPlain (apvts, ids::scale, (float) kScaleCustom);
    }

    static juce::File libFile() { auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("sPitch"); d.createDirectory(); return d.getChildFile ("scales.xml"); }
    void saveScale (const juce::String& name)
    {
        if (name.trim().isEmpty()) return;
        auto xml = juce::XmlDocument::parse (libFile());
        if (! xml) xml = std::make_unique<juce::XmlElement> ("Scales");
        for (auto* e : xml->getChildWithTagNameIterator ("Scale")) if (e->getStringAttribute ("name") == name.trim()) { xml->removeChildElement (e, true); break; }
        auto* e = xml->createNewChildElement ("Scale");
        e->setAttribute ("name", name.trim());  e->setAttribute ("mask", (int) proc.getBaseMask());
        xml->writeTo (libFile());
    }
    void showLibrary (bool deleting)
    {
        auto xml = juce::XmlDocument::parse (libFile());
        juce::PopupMenu menu;  juce::StringArray names;  std::vector<int> masks;
        if (xml) for (auto* e : xml->getChildWithTagNameIterator ("Scale")) { names.add (e->getStringAttribute ("name")); masks.push_back (e->getIntAttribute ("mask")); }
        if (names.isEmpty()) menu.addItem (1000, "(no saved scales)", false);
        for (int i = 0; i < names.size(); ++i) menu.addItem (i + 1, names[i]);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (deleting ? &delBtn : &loadBtn), [this, names, masks, deleting] (int r)
        {
            if (r <= 0 || r > names.size()) return;
            if (deleting)
            {
                if (auto x = juce::XmlDocument::parse (libFile()))
                {
                    for (auto* e : x->getChildWithTagNameIterator ("Scale")) if (e->getStringAttribute ("name") == names[r - 1]) { x->removeChildElement (e, true); break; }
                    x->writeTo (libFile());
                }
                return;
            }
            const auto m = (uint16_t) masks[(size_t) r - 1];
            for (int i = 0; i < 12; ++i) setParamPlain (apvts, ids::custom (i), (m & (1u << i)) ? 1.f : 0.f);
            setParamPlain (apvts, ids::scale, (float) kScaleCustom);
        });
    }

    SPitchProcessor& proc;  juce::AudioProcessorValueTreeState& apvts;
    juce::TextButton keyBtn[12], noteBtn[12], applyBtn, saveBtn, loadBtn, delBtn;
    juce::ComboBox scaleBox;  juce::ToggleButton autoBtn, midiBtn;  juce::Label detected;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scaleAtt;
    juce::AudioProcessorValueTreeState::ButtonAttachment autoAtt, midiAtt;
    float row = 40, keyY = 0, scaleY = 0, noteY = 0, libY = 0;
};

//==============================================================================
/** Secondary parameters + quality / latency. */
class AdvancedPanel : public juce::Component, private juce::Timer
{
public:
    explicit AdvancedPanel (SPitchProcessor& p) : proc (p),
        monitorAtt (p.apvts, ids::monitor, monitor)
    {
        const struct { const char* id; const char* name; } defs[kRows] = {
            { ids::detune, "Detune" }, { ids::inputGain, "Input Gain" }, { ids::outputGain, "Output Gain" }, { ids::mix, "Dry / Wet" },
            { ids::formant, "Formant Preservation" }, { ids::flex, "Flex Tune" }, { ids::transition, "Transition Smoothness" },
            { ids::vibrato, "Vibrato Preservation" }, { ids::refA4, "Reference A4" } };
        for (int i = 0; i < kRows; ++i)
        {
            labels[i].setText (defs[i].name, juce::dontSendNotification);
            sliders[i].setSliderStyle (juce::Slider::LinearHorizontal);
            sliders[i].setTextBoxStyle (juce::Slider::TextBoxRight, false, 84, 22);
            atts[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, defs[i].id, sliders[i]);
            sliders[i].setDoubleClickReturnValue (true, p.apvts.getParameter (defs[i].id)->convertFrom0to1 (p.apvts.getParameter (defs[i].id)->getDefaultValue()));
            addAndMakeVisible (labels[i]);  addAndMakeVisible (sliders[i]);
        }
        quality.addItemList (juce::StringArray { "Low Latency", "Standard", "High Quality" }, 1);
        qualityAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, ids::quality, quality);
        monitor.setButtonText ("Low-latency monitoring");
        qlabel.setText ("Quality", juce::dontSendNotification);
        latency.setColour (juce::Label::textColourId, theme::silver);
        for (auto* c : std::initializer_list<juce::Component*> { &quality, &monitor, &qlabel, &latency }) addAndMakeVisible (c);
        startTimerHz (4);
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::bg1.withAlpha (0.98f)); }
    void resized() override
    {
        const float s = (float) getWidth() / 1000.f;  const int rh = (int) (38 * s), colW = (getWidth() - (int) (60 * s)) / 2;
        for (int i = 0; i < kRows; ++i)
        {
            const int cx = (int) (30 * s) + (i % 2) * (colW + (int) (0 * s)), y = (int) (24 * s) + (i / 2) * (rh + (int) (10 * s));
            labels[i].setBounds (cx, y, (int) (190 * s), rh);  labels[i].setFont (theme::font (rh * 0.42f));
            sliders[i].setBounds (cx + (int) (190 * s), y, colW - (int) (210 * s), rh);
        }
        const int y = (int) (24 * s) + 5 * (rh + (int) (10 * s)) + (int) (14 * s);
        qlabel.setBounds ((int) (30 * s), y, (int) (190 * s), rh);  qlabel.setFont (theme::font (rh * 0.42f));
        quality.setBounds ((int) (220 * s), y, (int) (220 * s), rh);
        monitor.setBounds ((int) (470 * s), y, (int) (300 * s), rh);
        latency.setBounds ((int) (30 * s), y + rh + (int) (10 * s), (int) (700 * s), rh);  latency.setFont (theme::font (rh * 0.4f));
    }
private:
    void timerCallback() override
    {
        const double sr = proc.getSampleRate();
        latency.setText ("Reported latency: " + juce::String (proc.engine.latency()) + " samples  =  "
                         + juce::String (sr > 0 ? 1000.0 * proc.engine.latency() / sr : 0.0, 1) + " ms", juce::dontSendNotification);
    }
    static constexpr int kRows = 9;
    SPitchProcessor& proc;
    juce::Label labels[kRows], qlabel, latency;  juce::Slider sliders[kRows];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> atts[kRows];
    juce::ComboBox quality;  juce::ToggleButton monitor;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> qualityAtt;
    juce::AudioProcessorValueTreeState::ButtonAttachment monitorAtt;
};
} // namespace sp
