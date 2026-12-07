#include "ModSyncProcessor.h"
#include "ModSyncEditor.h"
#include "RhythmLibrary.h"

using namespace modsync;

const char* ModSyncProcessor::outputNames[kNumOutputs] = {
    "Clock", "Reset", "Run", "Bar", "Lane 1", "Lane 2", "Lane 3", "Lane 4", "Rhythm"
};

juce::StringArray ModSyncProcessor::rhythmChoices()
{
    juce::StringArray names { "Off (copy of clock)" };
    for (const auto& p : rhythmLibrary())
        names.add (juce::String (p.name));
    return names;
}

juce::StringArray ModSyncProcessor::grooveChoices()
{
    juce::StringArray names { "None" };
    for (const auto& g : grooveLibrary())
        names.add (juce::String (g.name));
    return names;
}

namespace
{
    using APF = juce::AudioParameterFloat;

    juce::AudioParameterFloatAttributes msAttr (int decimals = 2)
    {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [decimals] (float v, int) { return juce::String (v, decimals) + " ms"; });
    }

    juce::AudioParameterFloatAttributes percent()
    {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    }

    // Step resolutions and their steps per beat
    const juce::StringArray resolutionNames { "1/4", "1/8", "1/16", "1/32", "1/8 T", "1/16 T" };
    const int resolutionSteps[] { 1, 2, 4, 8, 3, 6 };

}

juce::AudioProcessor::BusesProperties ModSyncProcessor::makeBuses()
{
    BusesProperties b;
    // Bus 0 is the VST3 "main" input. Cubase routes side-chains to the aux buses, so
    // the return signals go on buses 1 and 2 and the main input stays off.
    b = b.withInput ("Unused", juce::AudioChannelSet::mono(), false)
         .withInput ("Return A (Ref | Voice)", juce::AudioChannelSet::stereo(), true)
         .withInput ("Return B (VCO Pitch | Gate)", juce::AudioChannelSet::stereo(), true);
    for (int i = 0; i < kNumOutputs; ++i)
        b = b.withOutput (ModSyncProcessor::outputNames[i], juce::AudioChannelSet::mono(), true);
    return b;
}

juce::AudioProcessorValueTreeState::ParameterLayout ModSyncProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto id = [] (const char* s) { return juce::ParameterID { s, 1 }; };
    auto range = [] (float lo, float hi, float step) { return juce::NormalisableRange<float> (lo, hi, step); };

    // Timing
    l.add (std::make_unique<APF> (id ("advance"),     "Advance",        range (-20.0f, 100.0f, 0.01f), 0.0f, msAttr()));
    l.add (std::make_unique<APF> (id ("laneAdvance"), "Lane Advance",   range (-20.0f, 100.0f, 0.01f), 0.0f, msAttr()));
    l.add (std::make_unique<APF> (id ("latency"),     "Latency Budget", range (20.0f, 250.0f, 1.0f), 100.0f, msAttr (0)));

    // Sequencer
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("resolution"), "Clock Resolution", resolutionNames, 2));
    l.add (std::make_unique<juce::AudioParameterInt>    (id ("patternSteps"), "Pattern Length", 1, 128, 16));
    l.add (std::make_unique<juce::AudioParameterInt>    (id ("patternBars"), "Pattern Bars", 0, 16, 0,
           juce::AudioParameterIntAttributes().withStringFromValueFunction (
               [] (int v, int) { return v == 0 ? juce::String ("use steps") : juce::String (v) + (v == 1 ? " bar" : " bars"); })));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("startMode"), "Start Behaviour",
           juce::StringArray { "Reset, then clock plays step 1", "Reset plays step 1", "Reset, one silent clock, then step 1" }, 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("chase"), "Mid-pattern Start",
           juce::StringArray { "Wait for pattern start", "Chase (fast clocks)" }, 1));
    l.add (std::make_unique<APF> (id ("resetLead"),     "Reset Lead",     range (0.5f, 30.0f, 0.1f), 10.0f, msAttr (1)));
    l.add (std::make_unique<APF> (id ("chaseInterval"), "Chase Interval", range (0.5f, 30.0f, 0.1f), 10.0f, msAttr (1)));
    l.add (std::make_unique<APF> (id ("swing"), "Swing", range (50.0f, 75.0f, 0.1f), 50.0f,
           juce::AudioParameterFloatAttributes().withStringFromValueFunction (
               [] (float v, int) { return v <= 50.05f ? juce::String ("straight") : juce::String (v, 1) + " %"; })));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("swingOn"), "Swing On", juce::StringArray { "1/16", "1/8" }, 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("groove"), "Groove", grooveChoices(), 0));
    l.add (std::make_unique<APF> (id ("grooveAmount"), "Groove Amount", range (0.0f, 150.0f, 1.0f), 100.0f,
           juce::AudioParameterFloatAttributes().withStringFromValueFunction (
               [] (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; })));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("rhythm"), "Rhythm", rhythmChoices(), 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("rhythmPhase"), "Rhythm Phase",
           juce::StringArray { "Restart each pattern", "Free-running" }, 0));
    l.add (std::make_unique<juce::AudioParameterBool>   (id ("resync"),      "Reset Every Pattern", false));
    l.add (std::make_unique<juce::AudioParameterBool>   (id ("resetOnStop"), "Reset On Stop", false));

    // Outputs
    l.add (std::make_unique<APF> (id ("pulseWidth"), "Pulse Width", range (0.5f, 20.0f, 0.1f), 5.0f, msAttr (1)));
    l.add (std::make_unique<APF> (id ("level"),      "Output Level", range (0.0f, 1.0f, 0.01f), 1.0f, percent()));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("outCoupling"), "Interface Outputs",
           juce::StringArray { "AC-coupled (pulses only)", "DC-coupled (gates OK)" }, 0));
    for (int i = 1; i <= kNumLanes; ++i)
    {
        const auto pid = "lane" + juce::String (i) + "Mode";
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { pid, 1 }, "Lane " + juce::String (i) + " Mode",
               juce::StringArray { "Gate", "Trigger" }, 0));
        l.add (std::make_unique<APF> (juce::ParameterID { "lane" + juce::String (i) + "Trim", 1 }, "Lane " + juce::String (i) + " Trim",
               range (-20.0f, 20.0f, 0.01f), 0.0f, msAttr()));
    }
    l.add (std::make_unique<APF> (id ("retrigGap"), "Retrigger Gap", range (0.0f, 10.0f, 0.1f), 1.0f, msAttr (1)));

    // Calibration
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("calPulse"), "Calibrate Through",
           juce::StringArray { "Clock (568 path)", "Lane 1 (direct gate)" }, 0));
    l.add (std::make_unique<APF> (id ("calReported"), "Host Round Trip", range (0.0f, 200.0f, 0.01f), 0.0f,
           juce::AudioParameterFloatAttributes().withStringFromValueFunction (
               [] (float v, int) { return v <= 0.0f ? juce::String ("unknown") : juce::String (v, 2) + " ms"; })));
    l.add (std::make_unique<juce::AudioParameterChoice> (id ("midiInput"), "MIDI Gate Input",
           juce::StringArray { "Return B right (Gate)", "Return B left (Pitch)", "Return A right (Voice)", "Return A left (Loopback)" }, 0));
    l.add (std::make_unique<juce::AudioParameterInt> (id ("midiNotes"), "MIDI Notes To Measure", 8, 128, 32));
    l.add (std::make_unique<APF> (id ("calMargin"), "Target Pitch Margin", range (0.0f, 5.0f, 0.1f), 1.0f, msAttr (1)));
    return l;
}

ModSyncProcessor::ModSyncProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "ModSyncState", createLayout())
{
    latencyMsActive = apvts.getRawParameterValue ("latency")->load();
    startTimerHz (20);
}

ModSyncProcessor::~ModSyncProcessor()
{
    stopTimer();
}

bool ModSyncProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    for (const auto& out : layouts.outputBuses)
        if (! out.isDisabled() && out != juce::AudioChannelSet::mono())
            return false;
    if (layouts.outputBuses.isEmpty() || layouts.outputBuses[0].isDisabled())
        return false;
    for (const auto& in : layouts.inputBuses)
        if (! in.isDisabled() && in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void ModSyncProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    engine.prepare (sampleRate, samplesPerBlock);
    engine.setSettings (readSettings());
    calibrator.prepare (sampleRate);
    midiMeter.prepare (sampleRate);
    notes.clear();
    notes.reserve (1024);
    setLatencySamples (SyncEngine::latencySamplesFor (latencyMsActive.load(), sampleRate));
}

Settings ModSyncProcessor::readSettings() const
{
    auto v = [this] (const char* pid) { return apvts.getRawParameterValue (pid)->load(); };
    Settings s;
    s.latencyBudgetMs   = latencyMsActive.load();
    s.advanceMs         = v ("advance");
    s.laneAdvanceMs     = v ("laneAdvance");
    s.stepsPerBeat      = resolutionSteps[juce::jlimit (0, 5, (int) v ("resolution"))];
    s.patternSteps      = (int) v ("patternSteps");
    {
        // Pattern Bars > 0: the pattern is that many bars of the host's time signature.
        const int bars = (int) v ("patternBars");
        const int num = tsNum.load(), den = tsDen.load();
        if (bars > 0 && num > 0 && den > 0)
        {
            const double steps = bars * num * (4.0 / den) * s.stepsPerBeat;
            if (steps >= 1.0 && std::abs (steps - std::round (steps)) < 1e-6)
                s.patternSteps = juce::jlimit (1, 1024, (int) std::round (steps));
        }
    }
    s.groove            = juce::jlimit (0, (int) grooveLibrary().size(), (int) v ("groove"));
    s.grooveAmount      = v ("grooveAmount") / 100.0;
    s.rhythm            = juce::jlimit (0, (int) rhythmLibrary().size(), (int) v ("rhythm"));
    s.rhythmPhase       = (int) v ("rhythmPhase") == 0 ? RhythmPhase::RestartEachPattern : RhythmPhase::Free;
    {
        const int sm = (int) v ("startMode");
        s.startMode = sm == 1 ? StartMode::ResetIsFirstStep : sm == 2 ? StartMode::ResetThenExtraClock : StartMode::ResetThenClock;
    }
    s.chase             = (int) v ("chase") == 0 ? ChaseMode::WaitForPattern : ChaseMode::Burst;
    s.resetLeadMs       = v ("resetLead");
    s.chaseIntervalMs   = v ("chaseInterval");
    s.resyncEachPattern = v ("resync") > 0.5f;
    s.resetOnStop       = v ("resetOnStop") > 0.5f;
    s.swingPercent      = v ("swing");
    s.swingOn           = (int) v ("swingOn") == 0 ? SwingUnit::Sixteenth : SwingUnit::Eighth;
    s.pulseMs           = v ("pulseWidth");
    s.level             = v ("level");
    for (int i = 0; i < kNumLanes; ++i)
        s.laneMode[(size_t) i] = (int) apvts.getRawParameterValue ("lane" + juce::String (i + 1) + "Mode")->load() == 0
                                     ? LaneMode::Gate : LaneMode::Trigger;
    for (int i = 0; i < kNumLanes; ++i)
        s.trimMs[(size_t) (kLane1 + i)] = apvts.getRawParameterValue ("lane" + juce::String (i + 1) + "Trim")->load();
    s.retriggerGapMs    = v ("retrigGap");
    s.acCoupledOutputs  = (int) v ("outCoupling") == 0;
    return s;
}

void ModSyncProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    Transport t;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            t.playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition()) t.ppq = *p;
            if (auto b = pos->getBpm())         t.bpm = *b;
            t.looping = pos->getIsLooping();
            if (auto ts = pos->getTimeSignature())
            {
                tsNum = ts->numerator;
                tsDen = ts->denominator;
            }
            if (auto lp = pos->getLoopPoints())
            {
                t.loopStartPpq = lp->ppqStart;
                t.loopEndPpq   = lp->ppqEnd;
            }
        }
    playingNow = t.playing;

    notes.clear();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int lane = m.getChannel() - 1;
        if (lane < 0 || lane >= kNumLanes || notes.size() >= notes.capacity())
            continue;
        if (m.isNoteOn())
            notes.push_back ({ meta.samplePosition, lane, true });
        else if (m.isNoteOff())
            notes.push_back ({ meta.samplePosition, lane, false });
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            notes.push_back ({ meta.samplePosition, lane, false, true });
    }
    midi.clear();

    engine.setSettings (readSettings());

    // Inputs first: in JUCE the input and output channels share memory.
    const float* ins[kNumInputs] {};
    auto a = getBusBuffer (buffer, true, 1);
    auto b = getBusBuffer (buffer, true, 2);
    if (a.getNumChannels() > 0) ins[kInRef]   = a.getReadPointer (0);
    if (a.getNumChannels() > 1) ins[kInVoice] = a.getReadPointer (1);
    if (b.getNumChannels() > 0) ins[kInPitch] = b.getReadPointer (0);
    if (b.getNumChannels() > 1) ins[kInGate]  = b.getReadPointer (1);
    calibrator.processBlock (engine, ins, kNumInputs, n, t.playing);
    {
        static constexpr int inputFor[] { kInGate, kInPitch, kInVoice, kInRef };
        const int sel = juce::jlimit (0, 3, (int) apvts.getRawParameterValue ("midiInput")->load());
        midiMeter.process (ins[inputFor[sel]], n, engine.outputTime(), t, engine.latencySamples());
    }

    float* outs[kNumOutputs] {};
    for (int i = 0; i < kNumOutputs && i < getBusCount (false); ++i)
    {
        auto bus = getBusBuffer (buffer, false, i);
        if (bus.getNumChannels() > 0)
            outs[i] = bus.getWritePointer (0);
    }
    // Channels that belong to no enabled output still carry input audio: silence them.
    const int outChannels = getTotalNumOutputChannels();
    for (int ch = outChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, n);

    engine.process (t, notes.data(), (int) notes.size(), outs, kNumOutputs, n);
    waiting = engine.isWaitingForPattern();
    for (int i = 0; i < kNumOutputs; ++i)
        outputActivity[(size_t) i].store (engine.outputActivity (i), std::memory_order_relaxed);
    patternStep = engine.currentPatternStep();
    patternLength = engine.settings().patternSteps;
    rhythmCell = engine.currentRhythmCell();
    {
        const auto si = engine.lastStart();
        if (si.count != startCount.load())
        {
            startMsAfterStep = si.msAfterStep;
            startStepIndex = (int) si.step;
            startChase = si.chaseClocks;
            startWaited = si.waiting;
            startCount = si.count;
        }
    }
}

// ---------------------------------------------------------------------------------------
bool ModSyncProcessor::latencyChangePending() const
{
    return std::abs (apvts.getRawParameterValue ("latency")->load() - latencyMsActive.load()) > 0.01;
}

void ModSyncProcessor::timerCallback()
{
    // The reported latency may only change while the transport is stopped, so the host
    // can re-align everything without a jump in the middle of a song.
    if (! playingNow.load() && latencyChangePending())
    {
        latencyMsActive = (double) apvts.getRawParameterValue ("latency")->load();
        setLatencySamples (SyncEngine::latencySamplesFor (latencyMsActive.load(), sr));
    }
    pollCalibration();
}

void ModSyncProcessor::pollCalibration()
{
    if (calibrator.state() == Calibrator::State::Captured)
        calibrator.analyse();
    if (midiMeter.state() == MidiLatencyMeter::State::Captured)
        midiMeter.finish();
}

juce::String ModSyncProcessor::startMidiMeasurement()
{
    // Edges are placed where Cubase records them, which needs the host's round trip:
    // the Host Round Trip setting, or else the loopback the last calibration measured.
    double roundTrip = apvts.getRawParameterValue ("calReported")->load();
    if (roundTrip <= 0.0 && calibrator.state() == Calibrator::State::Done && calibrator.result().ref.count >= 3)
        roundTrip = calibrator.result().ref.median;
    if (roundTrip <= 0.0)
        return "Enter the Host Round Trip, or run a calibration with the loopback patched first.";
    if (! midiMeter.arm ((int) apvts.getRawParameterValue ("midiNotes")->load(), roundTrip))
        return "A MIDI measurement is already running.";
    lastWasMidi = true;
    return {};
}

void ModSyncProcessor::stopMidiMeasurement()
{
    if (midiMeter.state() == MidiLatencyMeter::State::Measuring && midiMeter.notesMeasured() >= 4)
        midiMeter.finish();
    else
        midiMeter.cancel();
}

bool ModSyncProcessor::startCalibration()
{
    if (playingNow.load())
        return false;
    auto v = [this] (const char* pid) { return apvts.getRawParameterValue (pid)->load(); };
    CalibrationConfig c;
    c.pulseOutput = (int) v ("calPulse") == 0 ? kClock : kLane1;
    c.pulseMs = v ("pulseWidth");
    c.reportedRoundTripMs = v ("calReported");
    c.targetMarginMs = v ("calMargin");
    const bool ok = calibrator.start (c);
    if (ok)
        lastWasMidi = false;
    return ok;
}

void ModSyncProcessor::setParameterValue (const char* id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void ModSyncProcessor::applyMoon568Preset()
{
    setParameterValue ("resolution", 2.0f);     // 1/16
    setParameterValue ("patternSteps", 32.0f);
    setParameterValue ("patternBars", 0.0f);    // 32 steps whatever the time signature (the 568's row)
    setParameterValue ("startMode", 0.0f);      // Reset, then clock plays step 1
    setParameterValue ("chase", 1.0f);          // Chase (falls back to waiting when it can't)
    setParameterValue ("resetLead", 10.0f);
    setParameterValue ("chaseInterval", 10.0f);
    setParameterValue ("resync", 1.0f);         // Reset Every Pattern
    setParameterValue ("resetOnStop", 0.0f);
}

void ModSyncProcessor::applyCalibration()
{
    const auto& r = calibrator.result();
    if (calibrator.state() != Calibrator::State::Done || ! r.advanceValid)
        return;
    setParameterValue (calibratedLane() ? "laneAdvance" : "advance", (float) r.suggestedAdvanceMs);
}

void ModSyncProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ModSyncProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ModSyncProcessor::createEditor()
{
    return new ModSyncEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ModSyncProcessor();
}
