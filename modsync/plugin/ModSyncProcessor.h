#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Calibrator.h"
#include "MidiLatencyMeter.h"
#include "SyncEngine.h"

class ModSyncProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    ModSyncProcessor();
    ~ModSyncProcessor() override;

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
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // ---- calibration (message thread) ----
    bool startCalibration();
    void cancelCalibration() { calibrator.cancel(); }
    modsync::Calibrator::State calibrationState() const { return calibrator.state(); }
    double calibrationProgress() const { return calibrator.progress(); }
    const modsync::CalibrationResult& calibrationResult() const { return calibrator.result(); }
    bool calibratedLane() const { return calibrator.config().pulseOutput != modsync::kClock; }
    void applyCalibration();
    // ---- MIDI latency measurement (message thread) ----
    // Returns an empty string on success, or why it could not start.
    juce::String startMidiMeasurement();
    void stopMidiMeasurement();
    bool midiWasLastActivity() const { return lastWasMidi.load(); }          // finish early (keeps what was measured) or cancel
    modsync::MidiLatencyMeter::State midiState() const { return midiMeter.state(); }
    int midiNotesMeasured() const { return midiMeter.notesMeasured(); }
    int midiNotesWanted() const { return midiMeter.notesWanted(); }
    const modsync::MidiMeasureResult& midiResult() const { return midiMeter.result(); }

    void pollCalibration();      // message thread: analyse a finished capture (also run by a timer)
    void setParameterValue (const char* id, float value);

    // Known-good settings for a Moon 568 (+ Q960) rig, found on real hardware: the 568
    // needs ~10 ms after a reset and ~10 ms between clocks, and is reset every pattern
    // (its step 1 is a "home" step, music starts on 568 step 2). Timing (Advance, Latency
    // Budget) and calibration settings are left alone.
    void applyMoon568Preset();

    // ---- status (any thread) ----
    bool   isPlaying() const noexcept { return playingNow.load(); }
    bool   isWaitingForPattern() const noexcept { return waiting.load(); }

    // The last start / jump (see SyncEngine::StartInfo)
    std::atomic<int>    startCount { 0 }, startStepIndex { 0 }, startChase { 0 };
    std::atomic<double> startMsAfterStep { 0.0 };
    std::atomic<bool>   startWaited { false };

    // For the indicator lights
    std::array<std::atomic<uint32_t>, modsync::kNumOutputs> outputActivity {};
    std::atomic<int>  patternStep { -1 };       // 0-based step of the pattern last clocked, -1 = not running
    std::atomic<int>  patternLength { 16 };
    std::atomic<int>  tsNum { 4 }, tsDen { 4 };   // the host's time signature
    std::atomic<int>  rhythmCell { -1 };          // cell of the rhythm pattern last reached
    static juce::StringArray rhythmChoices();
    static juce::StringArray grooveChoices();
    double activeLatencyMs() const noexcept { return latencyMsActive.load(); }
    bool   latencyChangePending() const;

    static const char* outputNames[modsync::kNumOutputs];

private:
    static BusesProperties makeBuses();
    void timerCallback() override;
    modsync::Settings readSettings() const;

    modsync::SyncEngine engine;
    modsync::Calibrator calibrator;
    modsync::MidiLatencyMeter midiMeter;
    std::atomic<bool> lastWasMidi { false };
    double sr = 48000.0;

    std::atomic<double> latencyMsActive { 100.0 };
    std::atomic<bool>   playingNow { false };
    std::atomic<bool>   waiting { false };
    std::vector<modsync::NoteEvent> notes;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModSyncProcessor)
};
