#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace mixcheck;

MixCheckProcessor::MixCheckProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "AEDMixCheck", createLayout())
{
    pProfile        = apvts.getRawParameterValue ("profile");
    pLevelMatch     = apvts.getRawParameterValue ("levelMatch");
    pHD25           = apvts.getRawParameterValue ("hd25");
    pDriverSeat     = apvts.getRawParameterValue ("driverSeat");
    pRoadNoise      = apvts.getRawParameterValue ("roadNoise");
    pRoadNoiseLevel = apvts.getRawParameterValue ("roadNoiseLevel");
}

juce::AudioProcessorValueTreeState::ParameterLayout MixCheckProcessor::createLayout()
{
    juce::StringArray names;
    for (const auto& p : kProfiles)
        names.add (p.name);

    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "profile", 1 }, "Profile", names, kOff));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "levelMatch", 1 }, "Level Match", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "hd25", 1 }, "HD-25 Correction", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "driverSeat", 1 }, "Car: Driver Seat", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "roadNoise", 1 }, "Car: Road Noise", false));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "roadNoiseLevel", 1 }, "Car: Road Noise Level",
                                                       NormalisableRange<float> ((float) kRoadNoiseMinDb, (float) kRoadNoiseMaxDb, 0.5f),
                                                       (float) kRoadNoiseDefaultDb,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    return layout;
}

bool MixCheckProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MixCheckProcessor::pushParameters() noexcept
{
    engine.setProfile ((int) pProfile->load());
    engine.setLevelMatch (pLevelMatch->load() > 0.5f);
    engine.setHD25 (pHD25->load() > 0.5f);
    engine.setDriverSeat (pDriverSeat->load() > 0.5f);
    engine.setRoadNoise (pRoadNoise->load() > 0.5f, pRoadNoiseLevel->load());
}

void MixCheckProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    pushParameters();
    engine.snapParameters();
    setLatencySamples (engine.getLatencySamples());

    bypassDelay.setSize (2, juce::jmax (1, engine.getLatencySamples()));
    bypassDelay.clear();
    bypassPos = 0;
}

void MixCheckProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    lastProcessMs = juce::Time::getMillisecondCounter();

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
        return;

    pushParameters();
    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
}

// Host bypass: pass audio through, delayed by the same latency so the host's
// delay compensation stays correct when toggling bypass.
void MixCheckProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    lastBypassMs = juce::Time::getMillisecondCounter();
    const int len = bypassDelay.getNumSamples();
    if (getLatencySamples() <= 0 || buffer.getNumChannels() < 2)
        return;
    const int n = buffer.getNumSamples();
    int pos = bypassPos;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* d = bypassDelay.getWritePointer (ch);
        auto* x = buffer.getWritePointer (ch);
        pos = bypassPos;
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            x[i] = d[pos];
            d[pos] = in;
            pos = (pos + 1) % len;
        }
    }
    bypassPos = pos; // ring of `latency` slots, read-before-write = `latency` samples delay
}

void MixCheckProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void MixCheckProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* MixCheckProcessor::createEditor()
{
    return new MixCheckEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MixCheckProcessor();
}
