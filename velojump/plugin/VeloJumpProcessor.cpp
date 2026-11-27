#include "VeloJumpProcessor.h"
#include "VeloJumpEditor.h"

using namespace velojump;

juce::String VeloJumpProcessor::paramId (int window, const char* name)
{
    return "w" + juce::String (window + 1) + name;
}

juce::AudioProcessorValueTreeState::ParameterLayout VeloJumpProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    const auto defaults = defaultWindows();

    auto jumpText = [] (int v, int)
    {
        return (v > 0 ? "+" : "") + juce::String (v) + " " + juce::String (intervalName (v));
    };
    auto jumpParse = [] (const juce::String& s)
    {
        return s.trim().trimCharactersAtStart ("+").getIntValue();
    };

    for (int i = 0; i < kNumWindows; ++i)
    {
        const auto& d = defaults[(size_t) i];
        const auto n = "Window " + juce::String (i + 1) + " ";
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> (
            "window" + juce::String (i + 1), n.trim(), " | ");

        group->addChild (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { paramId (i, "On"), 1 }, n + "On", d.enabled));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "Vel"), 1 }, n + "Trigger Velocity", 1, 127, d.trigger));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "Range"), 1 }, n + "Window +/-", 0, kMaxRange, d.range,
            juce::AudioParameterIntAttributes().withStringFromValueFunction (
                [] (int v, int) { return juce::String::fromUTF8 ("\xc2\xb1") + juce::String (v); })
              .withValueFromStringFunction (
                [] (const juce::String& s) { return s.retainCharacters ("0123456789").getIntValue(); })));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "Jump"), 1 }, n + "Jump", kMinJump, kMaxJump, d.jump,
            juce::AudioParameterIntAttributes().withLabel ("st")
                .withStringFromValueFunction (jumpText)
                .withValueFromStringFunction (jumpParse)));

        l.add (std::move (group));
    }
    return l;
}

VeloJumpProcessor::VeloJumpProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VeloJump", createLayout())
{
    for (int i = 0; i < kNumWindows; ++i)
    {
        auto& r = raw[(size_t) i];
        r.on      = apvts.getRawParameterValue (paramId (i, "On"));
        r.trigger = apvts.getRawParameterValue (paramId (i, "Vel"));
        r.range   = apvts.getRawParameterValue (paramId (i, "Range"));
        r.jump    = apvts.getRawParameterValue (paramId (i, "Jump"));
    }
}

bool VeloJumpProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto o = layouts.getMainOutputChannelSet();
    return layouts.getMainInputChannelSet().isDisabled()
        && (o == juce::AudioChannelSet::stereo() || o == juce::AudioChannelSet::mono() || o.isDisabled());
}

void VeloJumpProcessor::prepareToPlay (double, int samplesPerBlock)
{
    core.reset();
    out.ensureSize ((size_t) samplesPerBlock * 3 * 4);
    publishActivity();
}

Window VeloJumpProcessor::readWindow (int i) const noexcept
{
    const auto& r = raw[(size_t) i];
    Window w;
    w.enabled = r.on->load() >= 0.5f;
    w.trigger = juce::roundToInt (r.trigger->load());
    w.range   = juce::roundToInt (r.range->load());
    w.jump    = juce::roundToInt (r.jump->load());
    return w;
}

void VeloJumpProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    audio.clear();

    for (int i = 0; i < kNumWindows; ++i)
        core.setWindow (i, readWindow (i));

    out.clear();

    for (const auto meta : midi)
    {
        const auto m   = meta.getMessage();
        const int  pos = meta.samplePosition;
        const int  ch  = m.getChannel();   // 1..16, 0 for non-channel messages

        if (m.isNoteOn())
        {
            const auto r = core.noteOn (ch - 1, m.getNoteNumber(), m.getVelocity());
            if (r.releaseNote >= 0)
                out.addEvent (juce::MidiMessage::noteOff (ch, r.releaseNote), pos);
            out.addEvent (juce::MidiMessage::noteOn (ch, r.outNote, m.getVelocity()), pos);

            activity.lastVelocity.store (m.getVelocity());
            activity.lastWindow.store (r.window);
            activity.noteCount.fetch_add (1);
            if (r.window >= 0)
                activity.triggers[(size_t) r.window].fetch_add (1);
        }
        else if (m.isNoteOff())   // includes note-on with velocity 0
        {
            const auto r = core.noteOff (ch - 1, m.getNoteNumber());
            if (r.send)
                out.addEvent (juce::MidiMessage::noteOff (ch, r.outNote, m.getVelocity()), pos);
        }
        else if (m.isAftertouch())   // polyphonic key pressure follows the note it belongs to
        {
            out.addEvent (juce::MidiMessage::aftertouchChange (
                              ch, core.outputNoteFor (ch - 1, m.getNoteNumber()), m.getAfterTouchValue()), pos);
        }
        else
        {
            if (m.isAllNotesOff() || m.isAllSoundOff())
                core.resetChannel (ch - 1);
            out.addEvent (m, pos);   // controllers, pitch bend, channel pressure... pass straight through
        }
    }

    midi.swapWith (out);
    publishActivity();
}

void VeloJumpProcessor::publishActivity()
{
    for (int i = 0; i < kNumWindows; ++i)
        activity.held[(size_t) i].store (core.heldInWindow (i));
}

juce::AudioProcessorEditor* VeloJumpProcessor::createEditor()
{
    return new VeloJumpEditor (*this);
}

void VeloJumpProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void VeloJumpProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VeloJumpProcessor();
}
