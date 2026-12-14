#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "signalsmith-stretch.h"
#include <array>
#include <atomic>
#include <vector>
#include "YinPitchDetector.h"
#include "ScaleQuantizer.h"
#include "MidiNoteData.h"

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
    bool acceptsMidi() const override { return true; }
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

    MidiNoteTrack& getNoteTrack() { return noteTrack; }

    // Потокобезопасные данные для UI и Piano Roll
    std::atomic<float>  uiMainMidiNote    { 0.0f };
    std::atomic<float>  uiRefMidiNote     { 0.0f };
    std::atomic<float>  uiTargetMidiNote  { 0.0f };
    std::atomic<float>  uiTunedMidiNote   { 0.0f };
    std::atomic<float>  uiShiftSemitones  { 0.0f };
    std::atomic<bool>   uiSidechainActive { false };
    std::atomic<bool>   uiPitchLocked     { false };
    std::atomic<double> uiPlayheadPpq     { 0.0 };
    std::atomic<bool>   uiIsPlaying       { false };
    std::atomic<int>    uiLiveMidiNote    { -1 };

private:
    static constexpr int kSubBlockSize = 128;

    YinPitchDetector mainDetector;
    YinPitchDetector refDetector;
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    MidiNoteTrack noteTrack;

    juce::AudioBuffer<float> scratchIn;
    juce::AudioBuffer<float> scratchOut;
    juce::AudioBuffer<float> dryDelayBuffer;

    // Буферы синхронизации сдвига и обхода согласных (Consonant Bypass)
    std::vector<float> shiftDelayBuf;
    std::vector<float> voicedDelayBuf;
    std::array<float, kSubBlockSize> sliceVoicedBlend {};
    int shiftDelaySamples = 0;
    int shiftDelayPos = 0;

    std::vector<int> activeMidiNotes;

    int configuredChannels = 2;
    int totalLatency = 0;
    int dryDelayPos = 0;

    double currentSampleRate = 44100.0;

    // Отслеживание основной ноты + сохранение естественного вибрато
    float currentMainMidi   = 0.0f;
    float stableMainMidi    = 0.0f;
    float glidedTargetMidi  = 0.0f;
    float lastValidTarget   = 0.0f;
    float desiredShift      = 0.0f;
    float controlSemitones  = 0.0f;
    bool  isMainVoicedLocal = false;
    int   refHoldCounter    = 0;
    int   mainHoldCounter   = 0;

    // Средние регистры для режима Auto Register
    float avgMainMidi       = 0.0f;
    float avgTargetMidi     = 0.0f;
    float autoOctaveOffset  = 0.0f;

    // Лёгкий детектор шипящих/согласных (Consonant Bypass)
    float sibHpAlpha        = 0.7f;
    float sibHpPrevIn       = 0.0f;
    float sibHpPrevOut      = 0.0f;
    float sibLowEnv         = 0.0f;
    float sibHighEnv        = 0.0f;
    float sibEnvCoeff       = 0.99f;
    float voicedBlend       = 0.0f;
    float voicedBlendCoeff  = 0.995f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MashTuneAudioProcessor)
};
