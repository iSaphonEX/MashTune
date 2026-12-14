#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "PluginProcessor.h"
#include "MidiRollComponent.h"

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
    void setSourceMode(int modeIdx);
    void updateSidechainCapture(double ppq, bool playing, float refMidi);
    void commitCapturedNote();
    static juce::String midiToNoteName(float midiNote);

    MashTuneAudioProcessor& processor;
    MashTuneLookAndFeel lookAndFeel;

    // Кнопки переключения режимов
    juce::TextButton modeSidechainBtn { "SIDECHAIN" };
    juce::TextButton modeEditorBtn    { "MIDI EDITOR" };
    juce::TextButton modeMidiInBtn    { "MIDI IN" };

    // Панель инструментов MIDI-редактора
    juce::TextButton recRefBtn   { "REC REF" };
    juce::ComboBox   gridBox;
    juce::TextButton followBtn   { "FOLLOW" };
    juce::TextButton scrollLBtn  { "<" };
    juce::TextButton scrollRBtn  { ">" };
    juce::TextButton zoomOutBtn  { "-" };
    juce::TextButton zoomInBtn   { "+" };
    juce::TextButton clearBtn    { "CLEAR" };

    MidiRollComponent midiRoll;

    // Основные контролы (объявлены ДО attachments)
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

    // История для живого графика (режимы Sidechain и MIDI In)
    static constexpr int historySize = 220;
    std::array<float, historySize> origHistory   {};
    std::array<float, historySize> targetHistory {};
    std::array<float, historySize> tunedHistory  {};
    int historyIndex = 0;

    // Состояние автозахвата нот из Sidechain (REC REF)
    bool   isCapturingNote  = false;
    int    capturePitch     = -1;
    double captureStartPpq  = 0.0;
    double captureLastPpq   = 0.0;
    int    captureGapTicks  = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MashTuneAudioProcessorEditor)
};
