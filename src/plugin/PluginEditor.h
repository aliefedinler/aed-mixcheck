#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class MixCheckLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MixCheckLookAndFeel();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};

class MixCheckEditor : public juce::AudioProcessorEditor,
                       private juce::Timer
{
public:
    explicit MixCheckEditor (MixCheckProcessor&);
    ~MixCheckEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void selectProfile (int index);
    void refreshProfileButtons();

    MixCheckProcessor& proc;
    MixCheckLookAndFeel lnf;

    juce::OwnedArray<juce::TextButton> profileButtons;
    juce::TextButton levelMatchBtn { "Level Match" }, hd25Btn { "HD-25 Correction" },
                     driverSeatBtn { "Driver Seat" }, roadNoiseBtn { "Road Noise" },
                     resetBtn { "Reset" };
    juce::Slider roadNoiseSlider;
    juce::Label profileInfo;

    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAttachment> lmAtt, hdAtt, dsAtt, rnAtt;
    std::unique_ptr<SliderAttachment> rnLevelAtt;

    // meter values for painting
    float mMomentary = -200, mShort = -200, mIntegrated = -200, mTruePeak = -200, mLimiterGr = 0;
    int currentProfile = 0;

    juce::Rectangle<int> bannerArea, meterArea, controlsArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckEditor)
};
