// Renders the plugin editor to a PNG without a DAW (for checking the panel artwork):
//   sixteen_screenshot out.png [scale]
#include <juce_audio_utils/juce_audio_utils.h>
#include "SixteenProcessor.h"
#include <cstdio>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());

    if (juce::String (argv[1]) == "--process")
    {
        // Smoke test of the bus handling: carrier on the main input, a 1 kHz "voice" on the side-chain.
        for (int sc : { 2, 1, 0 })
        {
            auto layout = proc->getBusesLayout();
            layout.inputBuses.getReference (1) = sc == 2 ? juce::AudioChannelSet::stereo()
                                               : sc == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::disabled();
            const bool ok = proc->setBusesLayout (layout);
            proc->prepareToPlay (48000, 512);
            juce::AudioBuffer<float> buf (proc->getTotalNumInputChannels(), 512);
            juce::MidiBuffer midi;
            double peak = 0;
            for (int blk = 0; blk < 100; ++blk)
            {
                for (int n = 0; n < 512; ++n)
                {
                    const double t = (blk * 512 + n) / 48000.0;
                    const float car = (float) (0.3 * (2 * std::fmod (t * 110, 1.0) - 1));
                    const float voice = (float) (0.5 * std::sin (2 * 3.14159265 * 1000 * t));
                    for (int c = 0; c < buf.getNumChannels(); ++c)
                        buf.setSample (c, n, c < 2 ? car : voice);
                }
                proc->processBlock (buf, midi);
                peak = std::max (peak, (double) buf.getMagnitude (0, 0, 512));
            }
            std::printf ("side-chain channels %d (layout ok %d): input channels %d, output peak %.3f\n", sc, ok ? 1 : 0,
                         proc->getTotalNumInputChannels(), peak);
        }
        return 0;
    }

    auto* sixteen = dynamic_cast<SixteenProcessor*> (proc.get());
    if (argc > 3 && sixteen != nullptr)   // demo state: a patch preset loaded
    {
        sixteen->applyPatchPreset (vocoder::patchPresets()[(size_t) juce::String (argv[3]).getIntValue()]);
        sixteen->apvts.getParameter ("externalPatch")->setValueNotifyingHost (1.0f);
        sixteen->lamps.buzz = 1.0f;
        sixteen->lamps.programPeak = 1.2f;
        sixteen->lamps.carrierPeak = 0.3f;
        sixteen->lamps.sideChainConnected = true;
    }
    // optional 4th argument: robot frame 0..N (simulated singing, for previews)
    const int frame = argc > 4 ? juce::String (argv[4]).getIntValue() : -1;
    auto feedRobot = [&] (int f)
    {
        if (sixteen == nullptr || f < 0) return;
        for (int b = 0; b < vocoder::kNumChannels; ++b)
        {
            const double formant = 0.5 + 0.5 * std::sin (0.9 * b - 0.55 * f) * std::sin (0.37 * b + 0.21 * f);
            sixteen->lamps.bands[(size_t) b] = (float) (0.75 * formant * formant);
        }
        sixteen->lamps.programInput = (float) (0.02 + 0.2 * (0.5 + 0.5 * std::sin (0.8 * f)));
        sixteen->lamps.carrierInput = 0.2f;
        sixteen->lamps.buzz = (f / 6) % 2 == 0 ? 1.0f : 0.0f;
        sixteen->lamps.sideChainConnected = true;
    };

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    const float scale = argc > 2 ? juce::String (argv[2]).getFloatValue() : 1.0f;
    if (auto* t = dynamic_cast<juce::Timer*> (ed.get())) t->stopTimer();
    // let the lamps pick up the demo values once
    if (auto* t = dynamic_cast<juce::Timer*> (ed.get()))
    {
        if (frame >= 0)
            for (int f = 0; f <= frame; ++f) { feedRobot (f); t->timerCallback(); }   // let the smoothing settle like the live UI
        else
            t->timerCallback();
    }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, scale);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    return 0;
}
