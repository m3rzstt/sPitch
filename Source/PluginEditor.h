#pragma once
#include "PluginProcessor.h"
#include "Components.h"
#include "Panels.h"

class SPitchEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SPitchEditor (SPitchProcessor&);
    ~SPitchEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setGraphOpen (bool open);
    void showPanel (juce::Component* which);
    void showPresetMenu();
    void applyAspect();
    float designHeight() const { return graphOpen ? 740.f : 560.f; }

    SPitchProcessor& proc;
    sp::theme::SPLookAndFeel laf;

    sp::KnobComponent pitchKnob { "Pitch Correction" }, retuneKnob { "Retune Speed" }, humKnob { "Humanize" };
    juce::AudioProcessorValueTreeState::SliderAttachment pitchAtt, retuneAtt, humAtt;

    sp::PresetButton presetBtn;
    sp::IconButton prevBtn { sp::IconButton::Prev }, nextBtn { sp::IconButton::Next }, powerBtn { sp::IconButton::Power },
                   vizBtn { sp::IconButton::Bars, true }, menuBtn { sp::IconButton::Menu, true };
    juce::TextButton keyBtn { "Key & Scale" };
    juce::ParameterAttachment powerAtt;

    sp::PianoComponent piano;
    sp::PitchGraph graph;
    sp::KeyScalePanel keyPanel;
    sp::AdvancedPanel advPanel;

    juce::ComponentBoundsConstrainer constrainer;
    std::unique_ptr<juce::FileChooser> chooser;
    bool graphOpen = false;
    int idleTicks = 0;
    sp::VizFrame last;
    juce::Rectangle<int> topBar, knobArea, graphArea, pianoArea, overlayArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SPitchEditor)
};
