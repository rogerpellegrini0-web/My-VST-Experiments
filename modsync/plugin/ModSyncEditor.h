#pragma once

#include "ModSyncProcessor.h"

class ModSyncEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ModSyncEditor (ModSyncProcessor&);
    ~ModSyncEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row
    {
        juce::Label label;
        std::unique_ptr<juce::Component> control;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAttachment;
    };
    struct Group
    {
        juce::String title;
        std::vector<std::unique_ptr<Row>> rows;
        juce::Rectangle<int> bounds;
    };

    void addGroup (const juce::String& title, std::initializer_list<const char*> ids);
    void addGroup (const juce::String& title, const juce::StringArray& ids);
    void layoutGroup (Group& g, juce::Rectangle<int> area);
    void timerCallback() override;
    void refreshCalibration();

    ModSyncProcessor& proc;
    std::vector<Group> groups;
    Group calGroup;

    juce::TextButton calibrateButton { "Calibrate" }, applyButton { "Apply" }, midiButton { "Measure MIDI" };
    void refreshMidi();
    bool showingMidi = false;
    int shownMidiState = -1, shownMidiCount = -1;
    juce::String midiError;
    juce::TextEditor resultText;
    juce::Label statusLabel;
    int shownState = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModSyncEditor)
};
