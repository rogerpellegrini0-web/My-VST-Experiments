#include "VeloJumpProcessor.h"
#include "VeloJumpEditor.h"

using namespace velojump;

juce::String VeloJumpProcessor::signedText (int v)  { return (v > 0 ? "+" : "") + juce::String (v); }
int VeloJumpProcessor::parseSigned (const juce::String& s) { return s.trim().trimCharactersAtStart ("+").getIntValue(); }

juce::String VeloJumpProcessor::ccText (int v)
{
    return v < 0 ? juce::String ("Off") : "CC " + juce::String (v);
}

int VeloJumpProcessor::parseCc (const juce::String& s)
{
    const auto digits = s.retainCharacters ("0123456789");
    return digits.isEmpty() ? kCcOff : juce::jlimit (0, kMaxCc, digits.getIntValue());
}

juce::String VeloJumpProcessor::channelText (int v)
{
    return v == kSameChannel ? juce::String ("Same") : "Ch " + juce::String (v);
}

int VeloJumpProcessor::parseChannel (const juce::String& s)
{
    const auto digits = s.retainCharacters ("0123456789");
    return digits.isEmpty() ? kSameChannel : juce::jlimit (1, kNumChannels, digits.getIntValue());
}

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

        group->addChild (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { paramId (i, "Keep"), 1 }, n + "Keep Original", d.keepOriginal));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "VelOfs"), 1 }, n + "Velocity Offset", -kMaxVelocityOffset, kMaxVelocityOffset,
            d.velocityOffset, juce::AudioParameterIntAttributes()
                .withStringFromValueFunction ([] (int v, int) { return signedText (v); })
                .withValueFromStringFunction ([] (const juce::String& s) { return parseSigned (s); })));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "CC"), 1 }, n + "CC Number", kCcOff, kMaxCc, d.cc,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction ([] (int v, int) { return ccText (v); })
                .withValueFromStringFunction ([] (const juce::String& s) { return parseCc (s); })));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "CCVal"), 1 }, n + "CC Value", 0, 127, d.ccValue));
        group->addChild (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { paramId (i, "Chan"), 1 }, n + "Output Channel", kSameChannel, kNumChannels, d.channel,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction ([] (int v, int) { return channelText (v); })
                .withValueFromStringFunction ([] (const juce::String& s) { return parseChannel (s); })));

        l.add (std::move (group));
    }
    return l;
}

VeloJumpProcessor::VeloJumpProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VeloJump", createLayout())
{
    events.reserve (4096);
    for (int i = 0; i < kNumWindows; ++i)
    {
        auto& r = raw[(size_t) i];
        r.on      = apvts.getRawParameterValue (paramId (i, "On"));
        r.trigger = apvts.getRawParameterValue (paramId (i, "Vel"));
        r.range   = apvts.getRawParameterValue (paramId (i, "Range"));
        r.jump    = apvts.getRawParameterValue (paramId (i, "Jump"));
        r.velOfs  = apvts.getRawParameterValue (paramId (i, "VelOfs"));
        r.keep    = apvts.getRawParameterValue (paramId (i, "Keep"));
        r.cc      = apvts.getRawParameterValue (paramId (i, "CC"));
        r.ccValue = apvts.getRawParameterValue (paramId (i, "CCVal"));
        r.channel = apvts.getRawParameterValue (paramId (i, "Chan"));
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
    events.reserve (4096);   // the most an All Notes Off can produce: no allocation while playing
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
    w.velocityOffset = juce::roundToInt (r.velOfs->load());
    w.keepOriginal = r.keep->load() >= 0.5f;
    w.cc      = juce::roundToInt (r.cc->load());
    w.ccValue = juce::roundToInt (r.ccValue->load());
    w.channel = juce::roundToInt (r.channel->load());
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

        events.clear();

        if (m.isNoteOn())
        {
            const int window = core.noteOn (ch - 1, m.getNoteNumber(), m.getVelocity(), events);

            activity.lastVelocity.store (m.getVelocity());
            activity.lastWindow.store (window);
            activity.noteCount.fetch_add (1);
            if (window >= 0)
                activity.triggers[(size_t) window].fetch_add (1);
        }
        else if (m.isNoteOff())   // includes note-on with velocity 0
        {
            core.noteOff (ch - 1, m.getNoteNumber(), m.getVelocity(), events);
        }
        else if (m.isAftertouch())   // polyphonic key pressure follows the note it belongs to
        {
            const auto o = core.outputFor (ch - 1, m.getNoteNumber());
            out.addEvent (juce::MidiMessage::aftertouchChange (o.channel + 1, o.note, m.getAfterTouchValue()), pos);
            if (o.alsoOriginal && (o.channel != ch - 1 || o.note != m.getNoteNumber()))
                out.addEvent (m, pos);
        }
        else
        {
            // All Notes Off / All Sound Off: end every note held from this channel, including
            // harmonic notes on other channels (which wouldn't see this message), then pass it on.
            if (m.isAllNotesOff() || m.isAllSoundOff())
                core.resetChannel (ch - 1, events);
            addEvents (pos);
            out.addEvent (m, pos);   // controllers, pitch bend, channel pressure... pass straight through
            continue;
        }

        addEvents (pos);
    }

    midi.swapWith (out);
    publishActivity();
}

void VeloJumpProcessor::addEvents (int pos)
{
    for (const auto& e : events)
    {
        const int ch = e.channel + 1;
        switch (e.type)
        {
            case Event::Type::noteOn:     out.addEvent (juce::MidiMessage::noteOn (ch, e.data1, (juce::uint8) e.data2), pos); break;
            case Event::Type::noteOff:    out.addEvent (juce::MidiMessage::noteOff (ch, e.data1, (juce::uint8) e.data2), pos); break;
            case Event::Type::controller: out.addEvent (juce::MidiMessage::controllerEvent (ch, e.data1, e.data2), pos); break;
        }
    }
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
