#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "SympatheticEffect.h"

class SymProcessor final : public juce::AudioProcessor
{
public:
    SymProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5 * (double) apvts.getRawParameterValue ("decay")->load(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static juce::StringArray keyNames();
    static juce::StringArray tuningNames();
    static juce::StringArray lowOctaveNames();
    static juce::StringArray octaveCountNames();
    static juce::StringArray layoutNames();
    static juce::StringArray sourceNames();
    static juce::StringArray stackNames();

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<int> heldStrings { 0 };   // MIDI mode: strings tuned to held notes (for the editor)

private:
    filament::SymFxParams readParams() const;
    void handleMidi (const juce::MidiMessage&);
    filament::SympatheticEffect effect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SymProcessor)
};
