// The displays at the top of the editor: what goes into the resonator, what the resonator
// does with it, and what comes out. See dsp/ModelView.h for where the data comes from.
#pragma once

#include "PluginProcessor.h"
#include "ModelView.h"
#include "OutputScope.h"

class ExciterDisplay final : public juce::Component
{
public:
    void update (const filament::ModelViewData& data, const juce::String& description, float fullScale, juce::Colour accent);
    void paint (juce::Graphics&) override;

private:
    struct Column { float lo = 0.0f, hi = 0.0f; };
    static std::vector<Column> columns (const std::vector<float>& x, double start, double length, int count, float scale);
    void drawWave (juce::Graphics&, juce::Rectangle<float> area, const std::vector<float>& x, double start, double length, float scale) const;

    std::vector<float> wave;
    double sampleRate = 48000.0;
    float  window = 0.01f, scale = 1.0f, steadyScale = 1.0f;
    int    steadyStart = 0, steadyLength = 0;
    juce::String title;
    juce::Colour colour { juce::Colours::orange };
};

class ResonatorDisplay final : public juce::Component
{
public:
    void update (const filament::ModelViewData& data, const juce::String& noteName, juce::Colour accent);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent& e) override { hover = e.position; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = { -1.0f, -1.0f }; repaint(); }

private:
    juce::Rectangle<float> plot() const;
    float xFor (float ratio) const;

    std::vector<filament::Partial> partials;
    std::vector<float> spectrum;
    float noteHz = 220.0f;
    juce::String note;
    juce::Point<float> hover { -1.0f, -1.0f };
    juce::Colour colour { juce::Colours::orange };
};

// What comes out of the plugin right now: waveform, spectrum and peak level.
class OutputDisplay final : public juce::Component, private juce::Timer
{
public:
    explicit OutputDisplay (FilamentProcessor&);
    ~OutputDisplay() override;
    void paint (juce::Graphics&) override;
    void setAccent (juce::Colour c) { if (c != colour) { colour = c; repaint(); } }

private:
    void timerCallback() override;
    FilamentProcessor& processor;
    filament::ScopeReader reader;
    filament::ScopeReader::Frame frame;
    float zoom = 1.0f;
    juce::Colour colour { juce::Colours::orange };
};

// The side-chain as it arrives, in place of the exciter display while the sample is Live Input.
class LiveInputDisplay final : public juce::Component, private juce::Timer
{
public:
    explicit LiveInputDisplay (FilamentProcessor&);
    ~LiveInputDisplay() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    void setAccent (juce::Colour c) { if (c != colour) { colour = c; repaint(); } }

private:
    void timerCallback() override;
    FilamentProcessor& processor;
    filament::ScopeReader reader;
    filament::ScopeReader::Frame frame;
    float zoom = 1.0f;
    bool watching = false;
    juce::Colour colour { juce::Colours::orange };
};

// Owns the displays and redraws the first two when a control, the last played note or the user
// sample has changed.
class ModelDisplays final : public juce::Component
{
public:
    explicit ModelDisplays (FilamentProcessor&);
    void refresh (juce::Colour accent);   // call regularly from the editor's timer
    void resized() override;

private:
    FilamentProcessor& processor;
    filament::ModelView view { 48000.0 };
    ExciterDisplay exciter;
    LiveInputDisplay liveInput;
    ResonatorDisplay resonator;
    OutputDisplay output;
    std::vector<float> shown;   // the settings the picture was made with
    std::shared_ptr<const FilamentProcessor::DisplaySample> shownSample;
};
