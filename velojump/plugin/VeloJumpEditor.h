#pragma once

#include "VeloJumpProcessor.h"

class VeloJumpLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    VeloJumpLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
};

// Velocity axis 1..127 with one lane per window and a marker at the last played velocity.
class VelocityMap final : public juce::Component
{
public:
    explicit VelocityMap (VeloJumpProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;
    void update (int lastVelocity, int lastWindow, float markerAlpha);

private:
    VeloJumpProcessor& processor;
    int velocity = -1, window = -1;
    float alpha = 0.0f;
    std::array<velojump::Window, velojump::kNumWindows> shown {};
};

class WindowPanel final : public juce::Component
{
public:
    WindowPanel (VeloJumpProcessor&, int index);
    void paint (juce::Graphics&) override;
    void resized() override;
    void paintPanel (juce::Graphics&);
    void setLit (float brightness);   // 0 = off, 1 = fully lit
    void refreshText();

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    void setupKnob (Knob&, const char* param, const char* text);

    VeloJumpProcessor& processor;
    const int index;
    juce::Colour accent;
    float lit = 0.0f;
    juce::Rectangle<float> ledBounds;

    juce::ToggleButton onButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAttachment;
    Knob trigger, range, jump;
    Knob velOfs, channel, ccNum, ccVal;   // the harmonic note
    juce::Rectangle<int> harmonicHeading;
    juce::ToggleButton keepButton;
    juce::Label keepLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keepAttachment;
    juce::Label intervalLabel, spanLabel;
    velojump::Window shown {};
};

class VeloJumpEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VeloJumpEditor (VeloJumpProcessor&);
    ~VeloJumpEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    VeloJumpProcessor& processor;
    VeloJumpLookAndFeel lnf;
    VelocityMap map;
    std::vector<std::unique_ptr<WindowPanel>> panels;

    std::array<uint32_t, velojump::kNumWindows> seenTriggers {};
    std::array<double, velojump::kNumWindows>   flashUntil {};
    uint32_t seenNotes = 0;
    double   lastNoteTime = -1.0e9;
    int      lastVelocityShown = -2;
    juce::String velocityText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VeloJumpEditor)
};
