#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
#endif
#include "rubberband/RubberBandLiveShifter.h"
#include <atomic>
#include <memory>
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
    YinPitchDetector mainDetector;
    YinPitchDetector refDetector;
    std::unique_ptr<RubberBand::RubberBandLiveShifter> liveShifter;
    MidiNoteTrack noteTrack;

    // Буферы потоковой подачи в RubberBandLiveShifter и выравнивания Dry/Consonant Bypass
    juce::AudioBuffer<float> rbInFifo;
    juce::AudioBuffer<float> rbOutFifo;
    juce::AudioBuffer<float> dryDelayBuffer;
    std::vector<float>       voicedDelayBuf;

    std::vector<int> activeMidiNotes;

    int configuredChannels = 2;
    int rbBlockSize = 512;
    int rbFifoPos = 0;
    int totalLatency = 0;
    int dryDelayPos = 0;

    double currentSampleRate = 44100.0;
    float smoothedSemitones = 0.0f;
    float targetSemitones = 0.0f;
    float smoothedMainMidi = 0.0f;
    int   mainUnvoicedFrames = 0;
    int   holdCounter = 0;
    bool  pitchLockedLocal = false;

    // Умное выравнивание регистра (Auto Register)
    float avgMainMidi = 0.0f;
    float avgTargetMidi = 0.0f;
    float autoOctaveOffset = 0.0f;

    // Быстрый детектор шипящих/согласных (Consonant Bypass)
    float sibHpAlpha = 0.7f;
    float sibHpPrevIn = 0.0f;
    float sibHpPrevOut = 0.0f;
    float sibLowEnv = 0.0f;
    float sibHighEnv = 0.0f;
    float sibEnvCoeff = 0.99f;
    float voicedBlend = 0.0f;
    float voicedBlendCoeff = 0.995f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MashTuneAudioProcessor)
};
