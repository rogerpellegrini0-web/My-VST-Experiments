#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "VeloJumpCore.h"

// A MIDI processor that Cubase loads as an instrument with a MIDI output (Cubase's MIDI
// insert slots only host Steinberg's own MIDI plug-ins). It produces silence on its audio
// output; its transposed MIDI goes to whatever track takes "VeloJump" as its MIDI input.
class VeloJumpProcessor final : public juce::AudioProcessor
{
public:
    VeloJumpProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static juce::String paramId (int window, const char* name);   // "w1On", "w3Jump"...

    // Current settings of one window, read from the parameters (any thread).
    velojump::Window readWindow (int window) const noexcept;

    juce::AudioProcessorValueTreeState apvts;

    // Read by the editor's timer.
    struct Activity
    {
        std::array<std::atomic<int>, velojump::kNumWindows>      held {};       // notes held per window
        std::array<std::atomic<uint32_t>, velojump::kNumWindows> triggers {};   // bumps on every trigger
        std::atomic<int>      lastVelocity { -1 };   // last note-on velocity, -1 = none yet
        std::atomic<int>      lastWindow   { -1 };   // window it fired, -1 = none
        std::atomic<uint32_t> noteCount    { 0 };    // bumps on every note-on
    } activity;

private:
    void publishActivity();

    velojump::Core core;
    juce::MidiBuffer out;

    struct WindowParams
    {
        std::atomic<float>* on {};
        std::atomic<float>* trigger {};
        std::atomic<float>* range {};
        std::atomic<float>* jump {};
    };
    std::array<WindowParams, velojump::kNumWindows> raw;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VeloJumpProcessor)
};
