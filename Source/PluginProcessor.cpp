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

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "mode", 1 }, "Source Mode",
        juce::StringArray { "Sidechain", "MIDI Editor", "MIDI In" }, 0));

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
        juce::NormalisableRange<float>(-60.0f, -12.0f, 0.5f), -40.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::round(v))) + " dB"; })));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "mix", 1 }, "Dry / Wet",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::round(v))) + "%"; })));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "octave", 1 }, "Octave Mode",
        juce::StringArray { "Auto Register", "-2 Octaves", "-1 Octave", "Exact Match", "+1 Octave", "+2 Octaves" }, 0));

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

    // Вокальный движок Rubber Band R3 LiveShifter с сохранением формант и связным стерео
    const RubberBand::RubberBandLiveShifter::Options rbOpts =
        RubberBand::RubberBandLiveShifter::OptionWindowShort
        | RubberBand::RubberBandLiveShifter::OptionFormantPreserved
        | RubberBand::RubberBandLiveShifter::OptionChannelsTogether;

    liveShifter = std::make_unique<RubberBand::RubberBandLiveShifter>(
        static_cast<size_t>(std::round(sampleRate)),
        static_cast<size_t>(configuredChannels),
        rbOpts);

    liveShifter->setPitchScale(1.0);
    liveShifter->setFormantScale(0.0);

    rbBlockSize = std::max(64, static_cast<int>(liveShifter->getBlockSize()));
    const int rbDelay = static_cast<int>(liveShifter->getStartDelay());
    totalLatency = rbBlockSize + rbDelay;
    setLatencySamples(totalLatency);

    rbInFifo.setSize(configuredChannels, rbBlockSize, false, true, true);
    rbOutFifo.setSize(configuredChannels, rbBlockSize, false, true, true);
    rbInFifo.clear();
    rbOutFifo.clear();
    rbFifoPos = 0;

    dryDelayBuffer.setSize(configuredChannels, std::max(1, totalLatency), false, true, true);
    dryDelayBuffer.clear();
    voicedDelayBuf.assign(static_cast<size_t>(std::max(1, totalLatency)), 0.0f);
    dryDelayPos = 0;

    activeMidiNotes.clear();
    activeMidiNotes.reserve(32);

    smoothedSemitones = 0.0f;
    targetSemitones = 0.0f;
    smoothedMainMidi = 0.0f;
    mainUnvoicedFrames = 0;
    holdCounter = 0;
    pitchLockedLocal = false;

    avgMainMidi = 0.0f;
    avgTargetMidi = 0.0f;
    autoOctaveOffset = 0.0f;

    // 1-полюсный ФВЧ на 2400 Гц для детекции шипящих/согласных
    constexpr float twoPi = 6.28318530718f;
    const float rc = 1.0f / (twoPi * 2400.0f);
    const float dt = 1.0f / static_cast<float>(sampleRate);
    sibHpAlpha = rc / (rc + dt);
    sibHpPrevIn = 0.0f;
    sibHpPrevOut = 0.0f;
    sibLowEnv = 0.0f;
    sibHighEnv = 0.0f;
    sibEnvCoeff = std::exp(-1.0f / (static_cast<float>(sampleRate) * 0.006f));
    voicedBlend = 0.0f;
    voicedBlendCoeff = std::exp(-1.0f / (static_cast<float>(sampleRate) * 0.010f));
}

static float freqToMidi(float freq)
{
    return (freq > 20.0f) ? (69.0f + 12.0f * std::log2(freq / 440.0f)) : 0.0f;
}

static float softLimit(float x)
{
    constexpr float threshold = 0.92f;
    constexpr float knee = 0.075f;
    const float ax = std::abs(x);
    if (ax <= threshold)
        return x;
    return std::copysign(threshold + knee * std::tanh((ax - threshold) / knee), x);
}

void MashTuneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    if (!liveShifter)
        return;

    // 1. Входящий MIDI (режим MIDI In)
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            const int noteNum = msg.getNoteNumber();
            activeMidiNotes.erase(std::remove(activeMidiNotes.begin(), activeMidiNotes.end(), noteNum),
                                  activeMidiNotes.end());
            if (activeMidiNotes.size() < 32)
                activeMidiNotes.push_back(noteNum);
        }
        else if (msg.isNoteOff())
        {
            const int noteNum = msg.getNoteNumber();
            activeMidiNotes.erase(std::remove(activeMidiNotes.begin(), activeMidiNotes.end(), noteNum),
                                  activeMidiNotes.end());
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            activeMidiNotes.clear();
        }
    }

    const int liveMidiNote = activeMidiNotes.empty() ? -1 : activeMidiNotes.back();
    uiLiveMidiNote.store(liveMidiNote);

    // 2. Синхронизация с таймлайном DAW (режим MIDI Editor)
    double blockStartPpq = uiPlayheadPpq.load();
    double bpm = 120.0;
    bool isPlaying = false;

    if (auto* playHead = getPlayHead())
    {
        if (auto pos = playHead->getPosition())
        {
            isPlaying = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition())
                blockStartPpq = *ppq;
            if (auto b = pos->getBpm())
                bpm = std::max(20.0, *b);
        }
    }

    uiPlayheadPpq.store(blockStartPpq);
    uiIsPlaying.store(isPlaying);

    const double ppqPerSample = bpm / (60.0 * currentSampleRate);

    auto mainBus = getBusBuffer(buffer, true, 0);
    const int numSamples = mainBus.getNumSamples();
    const int numMainCh  = std::min(mainBus.getNumChannels(), configuredChannels);

    const bool hasSidechain = (getBusCount(true) > 1) && getBus(true, 1)->isEnabled();
    auto scBus = hasSidechain ? getBusBuffer(buffer, true, 1) : juce::AudioBuffer<float>();
    const int numScCh = hasSidechain ? scBus.getNumChannels() : 0;

    const int   sourceMode      = static_cast<int>(apvts.getRawParameterValue("mode")->load());
    const float amount          = apvts.getRawParameterValue("amount")->load() * 0.01f;
    const float speedMs         = apvts.getRawParameterValue("speed")->load();
    const float formantShift    = apvts.getRawParameterValue("formant")->load();
    const bool  preserveFormant = apvts.getRawParameterValue("preserveFormants")->load() > 0.5f;
    const float gateDb          = apvts.getRawParameterValue("gate")->load();
    const float mix             = apvts.getRawParameterValue("mix")->load() * 0.01f;
    const int   octaveMode      = static_cast<int>(apvts.getRawParameterValue("octave")->load());
    const int   scaleMode       = static_cast<int>(apvts.getRawParameterValue("scale")->load());
    const int   rootNote        = static_cast<int>(apvts.getRawParameterValue("root")->load());

    const float gateLinear     = juce::Decibels::decibelsToGain(gateDb);
    const float sampleCoeff    = std::exp(-1.0f / (static_cast<float>(currentSampleRate) * (speedMs * 0.001f)));
    const int   maxHoldSamples = static_cast<int>(currentSampleRate * 0.25);

    constexpr float kHeadroomIn  = 0.70710678f; // -3 dB перед вокодером против перегруза
    constexpr float kHeadroomOut = 1.41421356f; // +3 dB после вокодера

    float scPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float mainMono = mainBus.getSample(0, i);
        if (numMainCh > 1)
            mainMono = 0.5f * (mainMono + mainBus.getSample(1, i));

        float scMono = 0.0f;
        if (numScCh > 0)
        {
            scMono = scBus.getSample(0, i);
            if (numScCh > 1)
                scMono = 0.5f * (scMono + scBus.getSample(1, i));
            scPeak = std::max(scPeak, std::abs(scMono));
        }

        // Быстрый детектор глухих согласных и шипящих (с/ш/т/к/вдохи)
        const float highPart = sibHpAlpha * (sibHpPrevOut + mainMono - sibHpPrevIn);
        sibHpPrevIn = mainMono;
        sibHpPrevOut = highPart;
        const float lowPart = mainMono - highPart;

        sibHighEnv = sibEnvCoeff * sibHighEnv + (1.0f - sibEnvCoeff) * std::abs(highPart);
        sibLowEnv  = sibEnvCoeff * sibLowEnv  + (1.0f - sibEnvCoeff) * std::abs(lowPart);
        const bool isSibilant = (sibHighEnv > sibLowEnv * 1.15f) && (sibHighEnv > gateLinear * 0.4f);

        const bool mainUpdated = mainDetector.pushSample(mainMono, gateLinear);
        const bool refUpdated  = refDetector.pushSample(scMono, gateLinear);

        if (mainUpdated || refUpdated)
        {
            const float fMain = mainDetector.getFrequency();
            const float fRef  = refDetector.getFrequency();
            const bool mainVoiced = (fMain > 75.0f && mainDetector.getConfidence() > 0.76f);
            const bool refVoiced  = (fRef  > 75.0f && refDetector.getConfidence()  > 0.76f);

            const float snappedRefMidi = refVoiced
                ? ScaleQuantizer::snap(freqToMidi(fRef), scaleMode, rootNote)
                : 0.0f;
            uiRefMidiNote.store(snappedRefMidi);

            // Адаптивное сглаживание входного вокала: гасит мелкое вибрато, но быстро ловит смену ноты
            if (mainVoiced)
            {
                const float rawMain = freqToMidi(fMain);
                if (smoothedMainMidi < 20.0f || mainUnvoicedFrames > 16)
                {
                    smoothedMainMidi = rawMain;
                }
                else
                {
                    const float jump = rawMain - smoothedMainMidi;
                    const float absJump = std::abs(jump);
                    if (absJump < 1.3f)
                        smoothedMainMidi = 0.84f * smoothedMainMidi + 0.16f * rawMain;
                    else if (absJump < 8.5f)
                        smoothedMainMidi = 0.45f * smoothedMainMidi + 0.55f * rawMain;
                    else
                        smoothedMainMidi += std::clamp(jump, -3.5f, 3.5f);
                }
                mainUnvoicedFrames = 0;
                uiMainMidiNote.store(smoothedMainMidi);
            }
            else
            {
                ++mainUnvoicedFrames;
                if (mainUnvoicedFrames > 16)
                    uiMainMidiNote.store(0.0f);
            }

            // Определяем целевую ноту для текущего режима
            float rawTargetMidi = 0.0f;
            if (sourceMode == 0)
            {
                rawTargetMidi = snappedRefMidi;
            }
            else if (sourceMode == 1)
            {
                const double samplePpq = blockStartPpq + (isPlaying ? (static_cast<double>(i) * ppqPerSample) : 0.0);
                const int edNote = noteTrack.getNoteAtPpq(samplePpq);
                if (edNote >= 24)
                    rawTargetMidi = static_cast<float>(edNote);
            }
            else
            {
                if (liveMidiNote >= 24)
                    rawTargetMidi = static_cast<float>(liveMidiNote);
            }

            if (mainVoiced && rawTargetMidi >= 24.0f)
            {
                // Обновляем средний регистр обоих голосов для Auto Register (без перебросов внутри фразы)
                if (avgMainMidi < 20.0f)   avgMainMidi   = smoothedMainMidi;
                else                       avgMainMidi   = 0.985f * avgMainMidi   + 0.015f * smoothedMainMidi;

                if (avgTargetMidi < 20.0f) avgTargetMidi = rawTargetMidi;
                else                       avgTargetMidi = 0.985f * avgTargetMidi + 0.015f * rawTargetMidi;

                const float meanDiff = avgMainMidi - avgTargetMidi;
                const float desiredOct = std::clamp(std::round(meanDiff / 12.0f) * 12.0f, -24.0f, 24.0f);
                if (std::abs(meanDiff - autoOctaveOffset) > 7.5f)
                    autoOctaveOffset = desiredOct;

                float octOffset = 0.0f;
                switch (octaveMode)
                {
                    case 0: octOffset = autoOctaveOffset; break; // Auto Register
                    case 1: octOffset = -24.0f;           break; // -2 Octaves
                    case 2: octOffset = -12.0f;           break; // -1 Octave
                    case 3: octOffset =   0.0f;           break; // Exact Match
                    case 4: octOffset =  12.0f;           break; // +1 Octave
                    case 5: octOffset =  24.0f;           break; // +2 Octaves
                    default: break;
                }

                const float effectiveTarget = rawTargetMidi + octOffset;
                const float diff = effectiveTarget - smoothedMainMidi;

                targetSemitones = std::clamp(diff, -14.0f, 14.0f) * amount;
                holdCounter = maxHoldSamples;
                pitchLockedLocal = true;

                uiTargetMidiNote.store(effectiveTarget);
                uiPitchLocked.store(true);
            }
            else
            {
                uiTargetMidiNote.store(rawTargetMidi >= 24.0f ? (rawTargetMidi + (octaveMode == 0 ? autoOctaveOffset : 0.0f)) : 0.0f);

                if (sourceMode != 0 && rawTargetMidi < 24.0f)
                {
                    targetSemitones = 0.0f;
                    pitchLockedLocal = false;
                    uiPitchLocked.store(false);
                }
                else if (holdCounter <= 0)
                {
                    targetSemitones = 0.0f;
                    pitchLockedLocal = false;
                    uiPitchLocked.store(false);
                }
            }
        }

        if (holdCounter > 0) --holdCounter;

        // Сглаживаем целевой сдвиг и огибающую обхода согласных
        smoothedSemitones = sampleCoeff * smoothedSemitones + (1.0f - sampleCoeff) * targetSemitones;

        const bool wantShifted = pitchLockedLocal && !isSibilant && (std::abs(smoothedSemitones) > 0.04f);
        const float blendTarget = wantShifted ? 1.0f : 0.0f;
        voicedBlend = voicedBlendCoeff * voicedBlend + (1.0f - voicedBlendCoeff) * blendTarget;

        // Синхронная задержка флага Consonant Bypass ровно на totalLatency
        const float delayedVoicedBlend = voicedDelayBuf[static_cast<size_t>(dryDelayPos)];
        voicedDelayBuf[static_cast<size_t>(dryDelayPos)] = voicedBlend;

        // Потоковая обработка через FIFO-буфер RubberBandLiveShifter
        for (int ch = 0; ch < numMainCh; ++ch)
        {
            const float rawDry = mainBus.getSample(ch, i);
            const float wet    = rbOutFifo.getSample(ch, rbFifoPos) * kHeadroomOut;
            rbInFifo.setSample(ch, rbFifoPos, rawDry * kHeadroomIn);

            const float delayedDry = dryDelayBuffer.getSample(ch, dryDelayPos);
            dryDelayBuffer.setSample(ch, dryDelayPos, rawDry);

            // Чистый микс: гласные из Rubber Band R3 + нетронутые шипящие/согласные из Dry
            const float cleanTuned = delayedDry * (1.0f - delayedVoicedBlend) + wet * delayedVoicedBlend;
            const float outSample  = delayedDry * (1.0f - mix) + cleanTuned * mix;
            mainBus.setSample(ch, i, softLimit(outSample));
        }

        dryDelayPos = (dryDelayPos + 1) % std::max(1, totalLatency);
        ++rbFifoPos;

        if (rbFifoPos >= rbBlockSize)
        {
            const double pitchScale = std::pow(2.0, static_cast<double>(smoothedSemitones) / 12.0);
            liveShifter->setPitchScale(pitchScale);

            if (preserveFormant)
            {
                liveShifter->setFormantOption(RubberBand::RubberBandLiveShifter::OptionFormantPreserved);
                if (std::abs(formantShift) < 0.05f)
                    liveShifter->setFormantScale(0.0);
                else
                    liveShifter->setFormantScale(std::pow(2.0, static_cast<double>(formantShift) / 12.0));
            }
            else
            {
                liveShifter->setFormantOption(RubberBand::RubberBandLiveShifter::OptionFormantShifted);
                if (std::abs(formantShift) < 0.05f)
                    liveShifter->setFormantScale(0.0);
                else
                    liveShifter->setFormantScale(pitchScale * std::pow(2.0, static_cast<double>(formantShift) / 12.0));
            }

            liveShifter->shift(rbInFifo.getArrayOfReadPointers(), rbOutFifo.getArrayOfWritePointers());
            rbFifoPos = 0;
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
    if (xml != nullptr)
    {
        xml->addChildElement(noteTrack.toXml().release());
        copyXmlToBinary(*xml, destData);
    }
}

void MashTuneAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
    {
        if (auto* notesXml = xmlState->getChildByName("EditorNotes"))
        {
            noteTrack.fromXml(*notesXml);
            xmlState->removeChildElement(notesXml, true);
        }
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
    }
}

juce::AudioProcessorEditor* MashTuneAudioProcessor::createEditor()
{
    return new MashTuneAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MashTuneAudioProcessor();
}
