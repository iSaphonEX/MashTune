#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

MashTuneAudioProcessor::MashTuneAudioProcessor()
    : AudioProcessor(BusesProperties()
        .withInput ("Input",     juce::AudioChannelSet::stereo(), true)
        .withOutput("Output",    juce::AudioChannelSet::stereo(), true)
        .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout MashTuneAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "amount", 1 }, "Transfer",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::round(v))) + "%"; })));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "speed", 1 }, "Speed",
        juce::NormalisableRange<float>(5.0f, 250.0f, 1.0f, 0.45f), 45.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::round(v))) + " ms"; })));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "formant", 1 }, "Formant Shift",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                return (v > 0.05f ? "+" : "") + juce::String(v, 1) + " st";
            })));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "preserveFormants", 1 }, "Preserve Formants", true));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "gate", 1 }, "Gate",
        juce::NormalisableRange<float>(-60.0f, -12.0f, 0.5f), -42.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::round(v))) + " dB"; })));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "mix", 1 }, "Dry / Wet",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::round(v))) + "%"; })));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "octave", 1 }, "Octave Mode",
        juce::StringArray { "Auto (Smart)", "-1 Octave", "Exact Match", "+1 Octave" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "scale", 1 }, "Scale Snap",
        juce::StringArray { "Off (Exact Ref)", "Chromatic", "Major", "Natural Minor", "Harmonic Minor", "Pentatonic Maj", "Pentatonic Min" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "root", 1 }, "Scale Key",
        juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));

    return { params.begin(), params.end() };
}

bool MashTuneAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto mainIn  = layouts.getMainInputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;
    if (mainIn != mainOut)
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto scIn = layouts.inputBuses[1];
        if (!scIn.isDisabled()
            && scIn != juce::AudioChannelSet::mono()
            && scIn != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void MashTuneAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/)
{
    currentSampleRate = sampleRate;
    configuredChannels = juce::jlimit(1, 2, getMainBusNumOutputChannels());

    mainDetector.prepare(sampleRate, 2048, 256);
    refDetector.prepare(sampleRate, 2048, 256);

    stretch.presetDefault(configuredChannels, static_cast<float>(sampleRate));
    stretch.reset();

    totalLatency = stretch.inputLatency() + stretch.outputLatency();
    setLatencySamples(totalLatency);

    scratchIn.setSize(configuredChannels, kSubBlockSize, false, true, true);
    scratchOut.setSize(configuredChannels, kSubBlockSize, false, true, true);

    if (totalLatency > 0)
        dryDelayBuffer.setSize(configuredChannels, totalLatency, false, true, true);
    else
        dryDelayBuffer.setSize(configuredChannels, 1, false, true, true);

    dryDelayBuffer.clear();
    dryDelayPos = 0;

    smoothedSemitones = 0.0f;
    targetSemitones = 0.0f;
    holdCounter = 0;
}

static float freqToMidi(float freq)
{
    return (freq > 20.0f) ? (69.0f + 12.0f * std::log2(freq / 440.0f)) : 0.0f;
}

void MashTuneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto mainBus = getBusBuffer(buffer, true, 0);
    const int numSamples = mainBus.getNumSamples();
    const int numMainCh  = std::min(mainBus.getNumChannels(), configuredChannels);

    const bool hasSidechain = (getBusCount(true) > 1) && getBus(true, 1)->isEnabled();
    auto scBus = hasSidechain ? getBusBuffer(buffer, true, 1) : juce::AudioBuffer<float>();
    const int numScCh = hasSidechain ? scBus.getNumChannels() : 0;

    const float amount          = apvts.getRawParameterValue("amount")->load() * 0.01f;
    const float speedMs         = apvts.getRawParameterValue("speed")->load();
    const float formantShift    = apvts.getRawParameterValue("formant")->load();
    const bool  preserveFormant = apvts.getRawParameterValue("preserveFormants")->load() > 0.5f;
    const float gateDb          = apvts.getRawParameterValue("gate")->load();
    const float mix             = apvts.getRawParameterValue("mix")->load() * 0.01f;
    const int   octaveMode      = static_cast<int>(apvts.getRawParameterValue("octave")->load());
    const int   scaleMode       = static_cast<int>(apvts.getRawParameterValue("scale")->load());
    const int   rootNote        = static_cast<int>(apvts.getRawParameterValue("root")->load());

    const float gateLinear      = juce::Decibels::decibelsToGain(gateDb);
    const float sampleCoeff     = std::exp(-1.0f / (static_cast<float>(currentSampleRate) * (speedMs * 0.001f)));
    const int   maxHoldSamples  = static_cast<int>(currentSampleRate * 0.35); // 350 мс удержания через согласные
    const float tonalityLimit   = 8000.0f / static_cast<float>(currentSampleRate);

    float scPeak = 0.0f;

    for (int offset = 0; offset < numSamples; offset += kSubBlockSize)
    {
        const int slice = std::min(kSubBlockSize, numSamples - offset);

        for (int s = 0; s < slice; ++s)
        {
            const int idx = offset + s;

            float mainMono = mainBus.getSample(0, idx);
            if (numMainCh > 1)
                mainMono = 0.5f * (mainMono + mainBus.getSample(1, idx));

            float scMono = 0.0f;
            if (numScCh > 0)
            {
                scMono = scBus.getSample(0, idx);
                if (numScCh > 1)
                    scMono = 0.5f * (scMono + scBus.getSample(1, idx));
                scPeak = std::max(scPeak, std::abs(scMono));
            }

            const bool mainUpdated = mainDetector.pushSample(mainMono, gateLinear);
            const bool refUpdated  = refDetector.pushSample(scMono, gateLinear);

            if (mainUpdated || refUpdated)
            {
                const float fMain = mainDetector.getFrequency();
                const float fRef  = refDetector.getFrequency();
                const bool mainVoiced = (fMain > 75.0f && mainDetector.getConfidence() > 0.78f);
                const bool refVoiced  = (fRef  > 75.0f && refDetector.getConfidence()  > 0.78f);

                if (mainVoiced && refVoiced)
                {
                    const float mainMidi = freqToMidi(fMain);
                    const float refMidi  = ScaleQuantizer::snap(freqToMidi(fRef), scaleMode, rootNote);
                    float diff = refMidi - mainMidi;

                    if (octaveMode == 0) // Auto (Smart) с гистерезисом
                    {
                        float baseDiff = diff;
                        while (baseDiff > 6.0f)  baseDiff -= 12.0f;
                        while (baseDiff < -6.0f) baseDiff += 12.0f;

                        if (holdCounter > 0)
                        {
                            float bestDiff = baseDiff;
                            float bestDist = std::abs(baseDiff - smoothedSemitones);

                            const float candidates[2] = { baseDiff - 12.0f, baseDiff + 12.0f };
                            for (float cand : candidates)
                            {
                                if (cand >= -9.5f && cand <= 9.5f)
                                {
                                    const float dist = std::abs(cand - smoothedSemitones);
                                    if (dist < bestDist)
                                    {
                                        bestDist = dist;
                                        bestDiff = cand;
                                    }
                                }
                            }
                            diff = bestDiff;
                        }
                        else
                        {
                            diff = baseDiff;
                        }
                    }
                    else if (octaveMode == 1)
                    {
                        diff -= 12.0f;
                    }
                    else if (octaveMode == 3)
                    {
                        diff += 12.0f;
                    }

                    const float nextTarget = std::clamp(diff, -18.0f, 18.0f) * amount;

                    // Защита от резкого однокадрового срыва на октаву
                    if (holdCounter > 0 && std::abs(nextTarget - targetSemitones) > 8.5f)
                        targetSemitones += std::clamp(nextTarget - targetSemitones, -3.5f, 3.5f);
                    else
                        targetSemitones = nextTarget;

                    holdCounter = maxHoldSamples;

                    uiMainMidiNote.store(mainMidi);
                    uiRefMidiNote.store(refMidi);
                    uiPitchLocked.store(true);
                }
                else
                {
                    // На согласных и коротких паузах сохраняем текущий сдвиг без провала в 0
                    uiMainMidiNote.store(mainVoiced ? freqToMidi(fMain) : 0.0f);
                    uiRefMidiNote.store(refVoiced ? ScaleQuantizer::snap(freqToMidi(fRef), scaleMode, rootNote) : 0.0f);

                    if (holdCounter <= 0)
                    {
                        targetSemitones = 0.0f;
                        uiPitchLocked.store(false);
                    }
                }
            }

            if (holdCounter > 0) --holdCounter;

            for (int ch = 0; ch < numMainCh; ++ch)
            {
                const float rawDry = mainBus.getSample(ch, idx);
                scratchIn.setSample(ch, s, rawDry);

                if (totalLatency > 0)
                {
                    const float delayedDry = dryDelayBuffer.getSample(ch, dryDelayPos);
                    dryDelayBuffer.setSample(ch, dryDelayPos, rawDry);
                    mainBus.setSample(ch, idx, delayedDry);
                }
            }

            if (totalLatency > 0)
                dryDelayPos = (dryDelayPos + 1) % totalLatency;
        }

        const float sliceCoeff = std::pow(sampleCoeff, static_cast<float>(slice));
        smoothedSemitones = sliceCoeff * smoothedSemitones + (1.0f - sliceCoeff) * targetSemitones;

        stretch.setTransposeSemitones(smoothedSemitones, tonalityLimit);
        stretch.setFormantSemitones(formantShift, preserveFormant);

        stretch.process(scratchIn.getArrayOfWritePointers(), slice,
                        scratchOut.getArrayOfWritePointers(), slice);

        for (int ch = 0; ch < numMainCh; ++ch)
        {
            auto* dst = mainBus.getWritePointer(ch, offset);
            const auto* wet = scratchOut.getReadPointer(ch);
            for (int s = 0; s < slice; ++s)
                dst[s] = dst[s] * (1.0f - mix) + wet[s] * mix;
        }
    }

    uiSidechainActive.store(scPeak > gateLinear * 0.5f);
    uiShiftSemitones.store(smoothedSemitones);

    const float mainNote = uiMainMidiNote.load();
    uiTunedMidiNote.store(mainNote > 0.0f ? (mainNote + smoothedSemitones) : 0.0f);
}

void MashTuneAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void MashTuneAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessorEditor* MashTuneAudioProcessor::createEditor()
{
    return new MashTuneAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MashTuneAudioProcessor();
}
