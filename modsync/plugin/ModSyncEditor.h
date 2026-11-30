#pragma once

#include "ModSyncProcessor.h"

// Plot of the Q960 steps from the last calibration: the pitch of the VCO on Return B left,
// in cents from each step's new pitch, against time after the clock reaches the modular,
// with the tolerance bands and where the pitch settles and the gate opens.
class CvSettleGraph final : public juce::Component
{
public:
    void setResult (const modsync::CalibrationResult* r);   // nullptr = nothing to show
    void paint (juce::Graphics&) override;

private:
    std::vector<std::vector<float>> curves;
    double stepMs = 0.25, refMs = 0.0;
    double startMs = 0.0, coarseMs = 0.0, fineMs = 0.0, gateMs = 0.0;
    double coarseCents = 20.0, fineCents = 5.0, errorAtGate = -1.0;
    bool   hasGate = false, valid = false;
};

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

    juce::TextButton presetButton { "Moon 568 preset" };
    juce::TextButton calibrateButton { "Calibrate" }, applyButton { "Apply" }, midiButton { "Measure MIDI" };
    void refreshMidi();
    bool showingMidi = false;
    int shownMidiState = -1, shownMidiCount = -1;
    juce::String midiError;
    juce::TextEditor resultText;
    CvSettleGraph cvGraph;
    juce::Label statusLabel;
    int shownState = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModSyncEditor)
};
