// Renders the plugin editor to a PNG (headless layout check).
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    MixCheckProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    if (argc > 2) proc.apvts.getParameter ("profile")->setValueNotifyingHost (proc.apvts.getParameter ("profile")->convertTo0to1 ((float) juce::String (argv[2]).getIntValue()));

    // feed a little audio so the meter shows values
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    juce::Random rng (1);
    for (int b = 0; b < 400; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buf.setSample (ch, i, 0.1f * std::sin ((float) (b * 512 + i) * 0.13f) + 0.02f * (rng.nextFloat() - 0.5f));
        proc.processBlock (buf, midi);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    ed->setSize (900, 420);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    juce::File out (argc > 1 ? argv[1] : "ui_snapshot.png");
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    return 0;
}
