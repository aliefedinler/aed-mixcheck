#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "MixCheckEngine.h"

class MixCheckProcessor : public juce::AudioProcessor
{
public:
    MixCheckProcessor();
    ~MixCheckProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Read by the editor (message thread)
    mixcheck::LoudnessMeter& getMeter() noexcept { return engine.getInputMeter(); }
    float getLimiterGainReductionDb() const noexcept { return engine.getLimiter().getGainReductionDb(); }
    bool isActiveRecently() const noexcept { return juce::Time::getMillisecondCounter() - lastProcessMs.load() < 500u; }
    bool isBypassedRecently() const noexcept { return juce::Time::getMillisecondCounter() - lastBypassMs.load() < 500u; }

private:
    void pushParameters() noexcept;

    mixcheck::MixCheckEngine engine;
    std::atomic<float>* pProfile = nullptr;
    std::atomic<float>* pLevelMatch = nullptr;
    std::atomic<float>* pHD25 = nullptr;
    std::atomic<float>* pDriverSeat = nullptr;
    std::atomic<float>* pRoadNoise = nullptr;
    std::atomic<float>* pRoadNoiseLevel = nullptr;

    // Latency-matched bypass delay
    juce::AudioBuffer<float> bypassDelay;
    int bypassPos = 0;

    std::atomic<juce::uint32> lastProcessMs { 0 }, lastBypassMs { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckProcessor)
};
