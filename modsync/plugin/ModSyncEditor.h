#pragma once

#include "ModSyncProcessor.h"

// Look and feel shared with Filament's style: dark panels, arc knobs, lit toggle buttons.
class ModSyncLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ModSyncLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
};

// An indicator light: flashes when its counter moves, or stays lit while "on".
class Led final : public juce::Component
{
public:
    Led (const juce::String& name, juce::Colour c) : label (name), colour (c) {}
    void flash() { level = 1.0f; repaint(); }
    void setOn (bool on) { if (on != steady) { steady = on; repaint(); } }
    void decay() { if (level > 0.0f) { level = level < 0.05f ? 0.0f : level * 0.72f; repaint(); } }
    void paint (juce::Graphics&) override;

private:
    juce::String label;
    juce::Colour colour;
    float level = 0.0f;
    bool  steady = false;
};

// The current step of the pattern, as a row of cells.
class StepStrip final : public juce::Component
{
public:
    void set (int step, int length) { if (step != current || length != len) { current = step; len = length; repaint(); } }
    void paint (juce::Graphics&) override;

private:
    int current = -1, len = 16;
};

// The selected rhythm pattern as a row of cells (hits lit, ratchets marked), with the cell
// being played highlighted, and its tradition / meter / grid.
class RhythmStrip final : public juce::Component
{
public:
    void set (int rhythm, int cell);
    void paint (juce::Graphics&) override;

private:
    int rhythm = -1, current = -2;
};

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

// Controls bound to parameters: knobs, choice boxes and lit toggles, each with a caption.
struct ParamControl
{
    juce::Label caption;
    std::unique_ptr<juce::Component> control;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>   sliderAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>   buttonAttachment;
    bool isKnob = false, isToggle = false;
};

class ModSyncEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ModSyncEditor (ModSyncProcessor&);
    ~ModSyncEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Panel
    {
        juce::String title;
        juce::Rectangle<int> bounds;
    };

    ParamControl& add (const char* paramId, const juce::String& caption = {});
    ParamControl& control (const char* paramId);
    void placeKnob (const char* id, juce::Rectangle<int> r);
    void placeBox (const char* id, juce::Rectangle<int> r);
    void placeToggle (const char* id, juce::Rectangle<int> r);
    void timerCallback() override;
    void refreshCalibration();
    void refreshMidi();
    void openLanes();

    ModSyncProcessor& proc;
    ModSyncLookAndFeel lnf;
    std::map<juce::String, std::unique_ptr<ParamControl>> controls;
    Panel timingPanel { "TIMING", {} }, groovePanel { "GROOVE & RHYTHM   (Rhythm output -> 568 SHIFT IN 3)", {} }, seqPanel { "SEQUENCER", {} },
          outPanel { "OUTPUTS", {} }, graphPanel { "Q960 STEP: PITCH vs. TIME", {} }, calPanel { "CALIBRATION", {} };

    Led clockLed { "CLOCK", juce::Colour (0xfff0a04b) }, resetLed { "RESET", juce::Colour (0xffef6b75) },
        runLed { "RUN", juce::Colour (0xff5fcf8a) }, barLed { "BAR", juce::Colour (0xff6ea4f5) },
        chaseLed { "CHASE", juce::Colour (0xffb98af0) }, waitLed { "WAIT", juce::Colour (0xffe6c25a) },
        rhythmLed { "RHYTHM", juce::Colour (0xfff07bd0) };
    std::array<uint32_t, modsync::kNumOutputs> lastActivity {};
    int lastStartCount = -1;
    StepStrip stepStrip;
    RhythmStrip rhythmStrip;

    juce::TextButton presetButton { "Moon 568 preset" }, lanesButton { "MIDI lanes..." };
    juce::TextButton calibrateButton { "Calibrate" }, applyButton { "Apply" }, midiButton { "Measure MIDI" };
    bool showingMidi = false;
    int shownMidiState = -1, shownMidiCount = -1;
    juce::String midiError;
    juce::TextEditor resultText;
    CvSettleGraph cvGraph;
    juce::Label statusLabel;
    int shownState = -1;
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModSyncEditor)
};
