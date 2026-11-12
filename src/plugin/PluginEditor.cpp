#include "PluginEditor.h"

using namespace mixcheck;

namespace colours
{
    const juce::Colour bg        { 0xff131417 };
    const juce::Colour panel     { 0xff1c1e23 };
    const juce::Colour panelEdge { 0xff2a2d34 };
    const juce::Colour text      { 0xffe6e7ea };
    const juce::Colour dim       { 0xff8b8f98 };
    const juce::Colour accent    { 0xff4fc3f7 };
    const juce::Colour btnOff    { 0xff262930 };
    const juce::Colour warnBg    { 0xff5a1414 };
    const juce::Colour warnText  { 0xffffc94d };
}

namespace
{
    const char* profileDescription (int p)
    {
        switch (p)
        {
            case kOff:       return "Simulation off. Level match / HD-25 / limiter still active.";
            case kPhone:     return "Phone speaker: mono, HPF 350 Hz (24 dB/oct), presence +5 dB @ 3 kHz, LPF 11 kHz, saturation + DSP limiter.";
            case kLaptop:    return "Laptop speakers: HPF 180 Hz, stereo width 40 %, mid bump @ 1 kHz, soft top end, light limiting.";
            case kEarbuds:   return "Consumer earbuds: +3 dB bass shelf, +2 dB @ 3.5 kHz, near-normal stereo.";
            case kCar:       return "Car: +7.5 dB cabin gain < 70 Hz, +3 dB @ 110 Hz, -2.5 dB @ 400 Hz, treble roll-off. Driver seat / road noise optional.";
            case kBluetooth: return "Bluetooth speaker: mono, HPF 90 Hz, port bump +5 dB @ 115 Hz, saturation + limiter.";
            case kMono:      return "Mono check: (L + R) / 2 on both channels.";
            default:         return "";
        }
    }

    juce::String lufsText (float v) { return v <= -199.0f ? juce::String ("--.-") : juce::String (v, 1); }
}

// =============================================================================
MixCheckLookAndFeel::MixCheckLookAndFeel()
{
    setColour (juce::TextButton::buttonColourId, colours::btnOff);
    setColour (juce::TextButton::buttonOnColourId, colours::accent);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0c0e));
    setColour (juce::Slider::thumbColourId, colours::accent);
    setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.6f));
    setColour (juce::Slider::backgroundColourId, colours::btnOff);
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, colours::text);
}

void MixCheckLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.5f);
    auto c = b.getToggleState() ? findColour (juce::TextButton::buttonOnColourId) : findColour (juce::TextButton::buttonColourId);
    if (! b.isEnabled()) c = c.withMultipliedAlpha (0.4f);
    else if (down) c = c.darker (0.2f);
    else if (over) c = c.brighter (0.12f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (colours::panelEdge.brighter (b.getToggleState() ? 0.6f : 0.1f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void MixCheckLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (juce::FontOptions (juce::jlimit (12.0f, 17.0f, (float) b.getHeight() * 0.36f), juce::Font::bold));
    auto c = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    g.setColour (b.isEnabled() ? c : c.withMultipliedAlpha (0.4f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 1);
}

// =============================================================================
MixCheckEditor::MixCheckEditor (MixCheckProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    for (int i = 0; i < kNumProfiles; ++i)
    {
        auto* b = profileButtons.add (new juce::TextButton (kProfiles[i].name));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { selectProfile (i); };
        addAndMakeVisible (b);
    }

    for (auto* b : { &levelMatchBtn, &hd25Btn, &driverSeatBtn, &roadNoiseBtn })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (b);
    }
    lmAtt = std::make_unique<ButtonAttachment> (proc.apvts, "levelMatch", levelMatchBtn);
    hdAtt = std::make_unique<ButtonAttachment> (proc.apvts, "hd25", hd25Btn);
    dsAtt = std::make_unique<ButtonAttachment> (proc.apvts, "driverSeat", driverSeatBtn);
    rnAtt = std::make_unique<ButtonAttachment> (proc.apvts, "roadNoise", roadNoiseBtn);

    levelMatchBtn.setTooltip ("Loudness-neutral switching between profiles (offsets measured with pink noise)");
    hd25Btn.setTooltip ("Sennheiser HD 25 (stock pads) correction to the Harman over-ear target (AutoEq)");

    roadNoiseSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    roadNoiseSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
    roadNoiseSlider.setTextValueSuffix (" dB");
    addAndMakeVisible (roadNoiseSlider);
    rnLevelAtt = std::make_unique<SliderAttachment> (proc.apvts, "roadNoiseLevel", roadNoiseSlider);

    resetBtn.onClick = [this] { proc.getMeter().requestReset(); };
    addAndMakeVisible (resetBtn);

    profileInfo.setColour (juce::Label::textColourId, colours::dim);
    profileInfo.setFont (juce::FontOptions (14.0f));
    profileInfo.setJustificationType (juce::Justification::topLeft);
    profileInfo.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (profileInfo);

    setResizable (true, true);
    setResizeLimits (780, 380, 1600, 800);
    setSize (900, 420);

    refreshProfileButtons();
    startTimerHz (20);
}

MixCheckEditor::~MixCheckEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void MixCheckEditor::selectProfile (int index)
{
    if (auto* param = proc.apvts.getParameter ("profile"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
        param->endChangeGesture();
    }
    refreshProfileButtons();
}

void MixCheckEditor::refreshProfileButtons()
{
    currentProfile = (int) proc.apvts.getRawParameterValue ("profile")->load();
    for (int i = 0; i < profileButtons.size(); ++i)
        profileButtons[i]->setToggleState (i == currentProfile, juce::dontSendNotification);
    const bool car = currentProfile == kCar;
    driverSeatBtn.setEnabled (car);
    roadNoiseBtn.setEnabled (car);
    roadNoiseSlider.setEnabled (car);
    profileInfo.setText (profileDescription (currentProfile), juce::dontSendNotification);
}

void MixCheckEditor::timerCallback()
{
    if ((int) proc.apvts.getRawParameterValue ("profile")->load() != currentProfile)
        refreshProfileButtons();

    auto& m = proc.getMeter();
    mMomentary = m.getMomentary();
    mShort = m.getShortTerm();
    mIntegrated = m.getIntegrated();
    mTruePeak = m.getTruePeakDb();
    mLimiterGr = proc.getLimiterGainReductionDb();
    repaint (meterArea);
    repaint (bannerArea);
}

void MixCheckEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);

    // ---- Warning banner (always shown while the plugin is loaded/active)
    {
        auto r = bannerArea.toFloat();
        const bool bypassed = proc.isBypassedRecently() && ! proc.isActiveRecently();
        g.setColour (bypassed ? colours::panel : colours::warnBg);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (bypassed ? colours::dim : colours::warnText);
        g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f);
        g.setFont (juce::FontOptions (juce::jlimit (18.0f, 34.0f, r.getHeight() * 0.5f), juce::Font::bold));
        g.drawFittedText (bypassed ? juce::String ("BYPASSED - safe to export")
                                   : juce::String (juce::CharPointer_UTF8 ("MONITOR ONLY \xe2\x80\x94 bypass before export")),
                          bannerArea.reduced (10, 2), juce::Justification::centred, 1);
    }

    // ---- Panels
    g.setColour (colours::panel);
    g.fillRoundedRectangle (controlsArea.toFloat(), 8.0f);
    g.fillRoundedRectangle (meterArea.toFloat(), 8.0f);

    // Section captions
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("DEVICE", controlsArea.getX() + 14, controlsArea.getY() + 8, 200, 16, juce::Justification::left);
    g.drawText ("AED MixCheck v" JucePlugin_VersionString, controlsArea.getRight() - 214, controlsArea.getY() + 8, 200, 16, juce::Justification::right);
    if (! hd25Btn.getBounds().isEmpty())
        g.drawText ("OPTIONS", controlsArea.getX() + 14, hd25Btn.getY() - 22, 200, 16, juce::Justification::left);

    // ---- Meter (input = the real mix)
    auto m = meterArea.reduced (16, 12);
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("INPUT LOUDNESS (pre-sim)", m.removeFromTop (16), juce::Justification::left);
    m.removeFromTop (6);

    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Integrated", m.removeFromTop (16), juce::Justification::left);
    g.setColour (colours::text);
    g.setFont (juce::FontOptions (44.0f, juce::Font::bold));
    auto intRow = m.removeFromTop (48);
    g.drawText (lufsText (mIntegrated), intRow, juce::Justification::left);
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("LUFS", intRow, juce::Justification::right);
    m.removeFromTop (8);

    auto drawRow = [&] (const char* label, const juce::String& value, const char* unit)
    {
        auto row = m.removeFromTop (26);
        g.setColour (colours::dim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (label, row, juce::Justification::left);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        g.drawText (value + " " + unit, row, juce::Justification::right);
    };
    drawRow ("Short-term", lufsText (mShort), "LUFS");
    drawRow ("Momentary", lufsText (mMomentary), "LUFS");
    drawRow ("True peak (max)", lufsText (mTruePeak), "dBTP");

    // Short-term bar, -36 .. 0 LUFS
    m.removeFromTop (10);
    auto bar = m.removeFromTop (12).toFloat();
    g.setColour (colours::btnOff);
    g.fillRoundedRectangle (bar, 4.0f);
    if (mShort > -36.0f)
    {
        const float frac = juce::jlimit (0.0f, 1.0f, (mShort + 36.0f) / 36.0f);
        g.setColour (mShort > -8.0f ? juce::Colour (0xffff7043) : colours::accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 4.0f);
    }
    m.removeFromTop (6);
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (mLimiterGr < -0.05f ? "Safety limiter: " + juce::String (mLimiterGr, 1) + " dB" : juce::String ("Safety limiter: idle (-0.3 dBFS)"),
                m.removeFromTop (16), juce::Justification::left);
}

void MixCheckEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    bannerArea = r.removeFromTop (juce::jlimit (44, 70, getHeight() / 8));
    r.removeFromTop (10);
    meterArea = r.removeFromRight (juce::jlimit (250, 360, getWidth() / 3));
    r.removeFromRight (10);
    controlsArea = r;

    auto c = controlsArea.reduced (14, 0);
    c.removeFromTop (30);
    auto row = c.removeFromTop (juce::jlimit (44, 64, getHeight() / 8));
    const int w = row.getWidth() / profileButtons.size();
    for (auto* b : profileButtons)
        b->setBounds (row.removeFromLeft (w).reduced (2, 0));

    c.removeFromTop (8);
    profileInfo.setBounds (c.removeFromTop (40));

    c.removeFromTop (28);
    auto t1 = c.removeFromTop (40);
    const int tw = t1.getWidth() / 2;
    levelMatchBtn.setBounds (t1.removeFromLeft (tw).reduced (2, 0));
    hd25Btn.setBounds (t1.reduced (2, 0));

    c.removeFromTop (10);
    auto t2 = c.removeFromTop (40);
    driverSeatBtn.setBounds (t2.removeFromLeft (tw / 2).reduced (2, 0));
    roadNoiseBtn.setBounds (t2.removeFromLeft (tw / 2).reduced (2, 0));
    roadNoiseSlider.setBounds (t2.reduced (6, 6));

    auto mr = meterArea.reduced (16, 12);
    resetBtn.setBounds (mr.getRight() - 80, mr.getBottom() - 30, 80, 28);
}
