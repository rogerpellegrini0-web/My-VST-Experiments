#pragma once

#include "SymProcessor.h"
#include "../common/FilamentLookAndFeel.h"

class SymEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SymEditor (SymProcessor&);
    ~SymEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SymEditor)
};
