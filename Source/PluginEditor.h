#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "PluginProcessor.h"

class MashTuneLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MashTuneLookAndFeel();

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider&) override;

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};

class MashTuneAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    explicit MashTuneAudioProcessorEditor(MashTuneAudioProcessor&);
    ~MashTuneAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    static juce::String midiToNoteName(float midiNote);

    MashTuneAudioProcessor& processor;
    MashTuneLookAndFeel lookAndFeel;

    // UI-элементы (всегда объявлены ДО attachments)
    juce::Slider amountSlider, speedSlider, formantSlider, gateSlider, mixSlider;
    juce::Label  amountLabel,  speedLabel,  formantLabel,  gateLabel,  mixLabel;

    juce::TextButton formantsButton { "FORMANT LOCK" };

    juce::ComboBox octaveBox, scaleBox, rootBox;
    juce::Label    octaveLabel, scaleLabel, rootLabel;

    using SliderAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttach  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttach> amountAttach, speedAttach, formantAttach, gateAttach, mixAttach;
    std::unique_ptr<ComboAttach>  octaveAttach, scaleAttach, rootAttach;
    std::unique_ptr<ButtonAttach> formantsAttach;

    static constexpr int historySize = 200;
    std::array<float, historySize> origHistory  {};
    std::array<float, historySize> refHistory   {};
    std::array<float, historySize> tunedHistory {};
    int historyIndex = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MashTuneAudioProcessorEditor)
};
