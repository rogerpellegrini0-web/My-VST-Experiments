#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "Engine.h"
#include "OutputScope.h"
#include "Presets.h"

class FilamentProcessor final : public juce::AudioProcessor,
                                public juce::VST3ClientExtensions,
                                private juce::AudioProcessorValueTreeState::Listener,
                                private juce::AsyncUpdater
{
public:
    FilamentProcessor();
    ~FilamentProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    // The audio input is a side-chain (another track as the exciter), not a main input: this is
    // what makes Cubase show its Side-Chain button on the instrument.
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    bool getPluginHasMainInput() const override { return false; }
    bool sideChainConnected() const { auto* bus = getBus (true, 0); return bus != nullptr && bus->isEnabled(); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }   // sympathetic strings ring on

    // The factory presets are published as programs, so MIDI Program Change (which Cubase
    // turns into "select program N" for VST3 instruments) picks presets.
    int getNumPrograms() override { return (int) presets.size(); }
    int getCurrentProgram() override { return currentPreset.load(); }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static juce::StringArray exciterNames();
    static juce::StringArray resonatorNames();
    static juce::StringArray voiceModeNames();
    static juce::StringArray exSampleNames();
    static int voiceModeIndex (filament::VoiceMode mode, int polyVoices);

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;   // on-screen keyboard

    // Factory presets (message thread only)
    const std::vector<filament::Preset>& getPresets() const noexcept { return presets; }
    void applyPreset (int index);
    int  getPresetIndex() const;
    bool isPresetModified() const noexcept { return presetModified.load(); }

    // User sample for the sampled exciter (message thread). WAV / AIFF / FLAC, mixed to mono,
    // leading silence trimmed, normalised, at most kMaxUserSeconds. Saved inside the project.
    static constexpr double kMaxUserSeconds = 4.0;
    bool loadUserSample (const juce::File& file, juce::String& error);
    juce::String getUserSampleName() const;

    // For the editor's displays (message thread)
    struct DisplaySample { std::vector<float> data; double sampleRate = 44100.0; };
    std::shared_ptr<const DisplaySample> getDisplaySample() const;   // a copy the audio thread never touches
    filament::Params readParams() const;
    filament::OutputScope scope;                // the finished output, for the live display
    filament::OutputScope liveScope;            // the side-chain input
    std::atomic<int>   lastNote { 57 };         // the last note played (A2 in Cubase) ...
    std::atomic<float> lastVelocity { 0.8f };   // ... and how hard

private:
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void setParam (const char* id, float value);

    std::vector<filament::Preset> presets = filament::factoryPresets();
    std::atomic<bool> presetModified { false };
    std::atomic<int>  currentPreset { 0 };      // readable from any thread
    std::atomic<int>  pendingProgram { -1 };    // program change waiting for the message thread
    void handleAsyncUpdate() override;
    bool applyingPreset = false;

    void handleMidi (const juce::MidiMessage& m);
    static void migrateFromV1 (juce::XmlElement& xml);

    struct UserSample
    {
        juce::String name;
        double sourceRate = 44100.0;
        std::vector<float> source;      // as loaded (mono, normalised)
        std::vector<float> resampled;   // at the engine's sample rate
        double resampledRate = 0.0;
        void resampleTo (double rate);
    };
    bool installUserSample (std::unique_ptr<UserSample> fresh);
    std::unique_ptr<UserSample> user;   // guarded by userLock (the audio thread only try-locks)
    mutable juce::SpinLock userLock;
    std::shared_ptr<const DisplaySample> displaySample;   // guarded by displayLock
    mutable juce::CriticalSection displayLock;
    std::atomic<double> engineRate { 48000.0 };

    filament::Engine engine;
    juce::AudioBuffer<float> scratch;   // second channel when the host gives us mono out
    juce::AudioBuffer<float> liveIn;    // the side-chain, mixed to mono

    struct Raw
    {
        std::atomic<float>* exciter {};
        std::atomic<float>* resonator {};
        std::atomic<float>* tone {};
        std::atomic<float>* shape {};
        std::atomic<float>* position {};
        std::atomic<float>* pressure {};
        std::atomic<float>* noise {};
        std::atomic<float>* attack {};
        std::atomic<float>* bite {};
        std::atomic<float>* exSample {};
        std::atomic<float>* exSmpLevel {};
        std::atomic<float>* exSmpPitch {};
        std::atomic<float>* exSmpLength {};
        std::atomic<float>* liveGain {};
        std::atomic<float>* liveOpen {};
        std::atomic<float>* decay {};
        std::atomic<float>* damping {};
        std::atomic<float>* stiffness {};
        std::atomic<float>* release {};
        std::atomic<float>* vibRate {};
        std::atomic<float>* vibDepth {};
        std::atomic<float>* drift {};
        std::atomic<float>* driftRate {};
        std::atomic<float>* bendRange {};
        std::atomic<float>* velSens {};
        std::atomic<float>* voiceMode {};
        std::atomic<float>* velBite {};
        std::atomic<float>* glide {};
        std::atomic<float>* atBreath {};
        std::atomic<float>* wheelBreath {};
        std::atomic<float>* wheelVib {};
        std::atomic<float>* exprCurve {};
        std::atomic<float>* growl {};
        std::atomic<float>* atStrange {};
        std::atomic<float>* strange {};
        std::atomic<float>* buzz {};
        std::atomic<float>* symMix {};
        std::atomic<float>* symDecay {};
        std::atomic<float>* symKey {};
        std::atomic<float>* symTuning {};
        std::atomic<float>* bodyMix {};
        std::atomic<float>* bodySize {};
        std::atomic<float>* level {};
    } raw;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FilamentProcessor)
};
