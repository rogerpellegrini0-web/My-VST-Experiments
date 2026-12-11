#pragma once

#include "SymProcessor.h"
#include "../common/FilamentLookAndFeel.h"

class SymEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SymEditor (SymProcessor&);
    ~SymEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateEnabled();

private:
    struct Control                      // a knob or a drop-down, with its label
    {
        juce::Label label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
    };
    struct Section { juce::String title; std::vector<Control*> controls; juce::Rectangle<int> bounds; };

    Control* knob (const char* id, const char* name);
    Control* menu (const char* id, const char* name, const juce::StringArray& items);

    SymProcessor& processor;
    FilamentLookAndFeel lnf;
    std::vector<std::unique_ptr<Control>> controls;
    std::vector<Section> sections;
    std::vector<Control*> keyOnly, midiOnly;   // controls that apply to one source only
    int lastSource = -1, lastHeld = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SymEditor)
};
