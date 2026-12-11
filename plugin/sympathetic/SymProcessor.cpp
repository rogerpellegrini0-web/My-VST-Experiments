#include "SymProcessor.h"
#include "SymEditor.h"

namespace
{
    using APF = juce::AudioParameterFloat;

    juce::AudioParameterFloatAttributes percent()
    {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    }
    juce::AudioParameterFloatAttributes withSuffix (const char* suffix, int decimals)
    {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [suffix, decimals] (float v, int) { return juce::String (v, decimals) + suffix; });
    }
    juce::NormalisableRange<float> skewed (float lo, float hi, float centre)
    {
        juce::NormalisableRange<float> r (lo, hi);
        r.setSkewForCentre (centre);
        return r;
    }
}

juce::StringArray SymProcessor::keyNames()        { return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; }
juce::StringArray SymProcessor::tuningNames()     { return { "Chromatic", "Drone", "Major", "Minor", "Pentatonic", "Harmonic Series" }; }
juce::StringArray SymProcessor::lowOctaveNames()  { return { "C1", "C2", "C3", "C4", "C5" }; }
juce::StringArray SymProcessor::layoutNames()     { return { juce::String::fromUTF8 ("Lo \xe2\x86\x92 Hi"), "Alternate" }; }
juce::StringArray SymProcessor::sourceNames()     { return { "Key / Scale", "MIDI Notes" }; }
juce::StringArray SymProcessor::stackNames()      { return { "Unison", "+ Octave", "+ Oct + 5th", juce::String::fromUTF8 ("\xc2\xb1 Octave") }; }
juce::StringArray SymProcessor::octaveCountNames(){ return { "1 Octave", "2 Octaves", "3 Octaves", "4 Octaves" }; }

juce::AudioProcessorValueTreeState::ParameterLayout SymProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto id = [] (const char* s) { return juce::ParameterID { s, 1 }; };
    using Choice = juce::AudioParameterChoice;

    l.add (std::make_unique<Choice> (id ("source"),    "Source",     sourceNames(), 0));
    l.add (std::make_unique<Choice> (id ("stack"),     "Strings per Note", stackNames(), 1));
    l.add (std::make_unique<APF> (id ("release"),  "Release", skewed (0.05f, 5.0f, 0.5f), 0.4f,
                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + " s"; })));
    l.add (std::make_unique<Choice> (id ("key"),       "Key",        keyNames(), 0));
    l.add (std::make_unique<Choice> (id ("tuning"),    "Tuning",     tuningNames(), 1));
    l.add (std::make_unique<Choice> (id ("lowOctave"), "Low Octave", lowOctaveNames(), 2));
    l.add (std::make_unique<Choice> (id ("octaves"),   "Octaves",    octaveCountNames(), 1));
    l.add (std::make_unique<APF> (id ("decay"),    "Decay",   skewed (0.3f, 30.0f, 5.0f), 6.0f,
                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 10 ? 2 : 1) + " s"; })));
    l.add (std::make_unique<APF> (id ("damping"),  "Damping", juce::NormalisableRange<float> (0, 1), 0.5f, percent()));
    l.add (std::make_unique<APF> (id ("clang"),    "Clang",   juce::NormalisableRange<float> (0, 1), 0.0f, percent()));
    l.add (std::make_unique<APF> (id ("detune"),   "Shimmer", juce::NormalisableRange<float> (0, 30), 0.0f, withSuffix (" ct", 1)));
    l.add (std::make_unique<APF> (id ("excite"),   "Excite",  juce::NormalisableRange<float> (-24, 18), 0.0f, withSuffix (" dB", 1)));
    l.add (std::make_unique<Choice> (id ("layout"), "Layout", layoutNames(), 0));
    l.add (std::make_unique<APF> (id ("width"),    "Width",   juce::NormalisableRange<float> (0, 1), 1.0f, percent()));
    l.add (std::make_unique<APF> (id ("bodyMix"),  "Body Mix",  juce::NormalisableRange<float> (0, 1), 0.3f, percent()));
    l.add (std::make_unique<APF> (id ("bodySize"), "Body Size", juce::NormalisableRange<float> (0, 1), 0.5f, percent()));
    l.add (std::make_unique<APF> (id ("mix"),      "Mix",     juce::NormalisableRange<float> (0, 1), 0.35f, percent()));
    l.add (std::make_unique<APF> (id ("output"),   "Output",  juce::NormalisableRange<float> (-24, 6), 0.0f, withSuffix (" dB", 1)));
    return l;
}

SymProcessor::SymProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FilamentSympatheticState", createLayout())
{
}

bool SymProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
}

filament::SymFxParams SymProcessor::readParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    filament::SymFxParams p;
    p.source   = (int) v ("source") == 1 ? filament::SymSource::Midi : filament::SymSource::KeyScale;
    p.stack    = (filament::SymNoteStack) juce::jlimit (0, 3, (int) v ("stack"));
    p.release  = v ("release");
    p.key      = juce::jlimit (0, 11, (int) v ("key"));
    p.tuning   = (filament::SymTuning) juce::jlimit (0, 5, (int) v ("tuning"));
    p.lowMidi  = 24 + 12 * juce::jlimit (0, 4, (int) v ("lowOctave"));
    p.octaves  = 1 + juce::jlimit (0, 3, (int) v ("octaves"));
    p.decay    = v ("decay");
    p.damping  = v ("damping");
    p.clang    = v ("clang");
    p.detune   = v ("detune");
    p.exciteDb = v ("excite");
    p.width    = v ("width");
    p.panByPitch = (int) v ("layout") == 0;
    p.bodyMix  = v ("bodyMix");
    p.bodySize = v ("bodySize");
    p.mix      = v ("mix");
    p.outputDb = v ("output");
    return p;
}

void SymProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    effect.setParams (readParams());
    effect.prepare (sampleRate, samplesPerBlock);
}

void SymProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    effect.setParams (readParams());
    const int n = buffer.getNumSamples();
    if (n == 0) return;
    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    // split the block at each MIDI event so notes start where they were played
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (pos, n, meta.samplePosition);
        if (at > pos) { effect.process (left + pos, right + pos, at - pos); pos = at; }
        handleMidi (meta.getMessage());
    }
    if (pos < n) effect.process (left + pos, right + pos, n - pos);
    heldStrings.store (effect.heldStringCount(), std::memory_order_relaxed);
    midi.clear();   // an effect: nothing goes on down the MIDI chain
}

void SymProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                     effect.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())               effect.noteOff (m.getNoteNumber());
    else if (m.isSustainPedalOn())        effect.setSustain (true);
    else if (m.isSustainPedalOff())       effect.setSustain (false);
    else if (m.isPitchWheel())            effect.setPitchBend (2.0f * (float) (m.getPitchWheelValue() - 8192) / 8192.0f);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) effect.allNotesOff();
}

juce::AudioProcessorEditor* SymProcessor::createEditor() { return new SymEditor (*this); }

void SymProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SymProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SymProcessor();
}
