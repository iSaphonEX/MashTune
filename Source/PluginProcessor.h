#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "signalsmith-stretch.h"
#include <atomic>
#include "YinPitchDetector.h"
#include "ScaleQuantizer.h"

class MashTuneAudioProcessor : public juce::AudioProcessor
{
public:
    MashTuneAudioProcessor();
    ~MashTuneAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MashTune"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Потокобезопасные данные для UI
    std::atomic<float> uiMainMidiNote   { 0.0f };
    std::atomic<float> uiRefMidiNote    { 0.0f };
    std::atomic<float> uiTunedMidiNote  { 0.0f };
    std::atomic<float> uiShiftSemitones { 0.0f };
    std::atomic<bool>  uiSidechainActive { false };
    std::atomic<bool>  uiPitchLocked    { false };

private:
    static constexpr int kSubBlockSize = 64;

    YinPitchDetector mainDetector;
    YinPitchDetector refDetector;
    signalsmith::stretch::SignalsmithStretch<float> stretch;

    juce::AudioBuffer<float> scratchIn;
    juce::AudioBuffer<float> scratchOut;
    juce::AudioBuffer<float> dryDelayBuffer;

    int configuredChannels = 2;
    int totalLatency = 0;
    int dryDelayPos = 0;

    double currentSampleRate = 44100.0;
    float smoothedSemitones = 0.0f;
    float targetSemitones = 0.0f;
    int holdCounter = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MashTuneAudioProcessor)
};
