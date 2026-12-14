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

    // 25 ms по умолчанию: 100% попадание в ноты с сохранением живого вибрато; 0 ms = жёсткий LOCK
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "speed", 1 }, "Speed",
        juce::NormalisableRange<float>(0.0f, 200.0f, 1.0f, 0.5f), 25.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                return (v < 0.5f) ? juce::String("0 ms (LOCK)") : (juce::String(static_cast<int>(std::round(v))) + " ms");
            })));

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
        juce::StringArray { "Exact Match", "Auto Register", "Auto (Closest)", "-1 Octave", "+1 Octave", "-2 Octaves", "+2 Octaves" }, 0));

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

    mainDetector.prepare(sampleRate);
    refDetector.prepare(sampleRate);

    stretch.presetDefault(configuredChannels, static_cast<float>(sampleRate));
    stretch.reset();

    totalLatency = stretch.inputLatency() + stretch.outputLatency();
    setLatencySamples(totalLatency);

    // Синхронизация управляющего питча с центром FFT-окна Signalsmith Stretch
    const int yinLatency = mainDetector.getLookaheadSamples();
    shiftDelaySamples = std::max(0, stretch.inputLatency() - yinLatency);
    shiftDelayBuf.assign(static_cast<size_t>(std::max(1, shiftDelaySamples)), 0.0f);
    shiftDelayPos = 0;

    scratchIn.setSize(configuredChannels, kSubBlockSize, false, true, true);
    scratchOut.setSize(configuredChannels, kSubBlockSize, false, true, true);

    dryDelayBuffer.setSize(configuredChannels, std::max(1, totalLatency), false, true, true);
    dryDelayBuffer.clear();
    voicedDelayBuf.assign(static_cast<size_t>(std::max(1, totalLatency)), 0.0f);
    sliceVoicedBlend.fill(0.0f);
    dryDelayPos = 0;

    activeMidiNotes.clear();
    activeMidiNotes.reserve(32);

    currentMainMidi   = 0.0f;
    stableMainMidi    = 0.0f;
    glidedTargetMidi  = 0.0f;
    lastValidTarget   = 0.0f;
    desiredShift      = 0.0f;
    controlSemitones  = 0.0f;
    isMainVoicedLocal = false;
    refHoldCounter    = 0;
    mainHoldCounter   = 0;

    avgMainMidi       = 0.0f;
    avgTargetMidi     = 0.0f;
    autoOctaveOffset  = 0.0f;

    // 1-полюсный ФВЧ 2800 Гц для мягкого обхода шипящих/согласных (с, ш, т, к)
    constexpr float twoPi = 6.28318530718f;
    const float rc = 1.0f / (twoPi * 2800.0f);
    const float dt = 1.0f / static_cast<float>(sampleRate);
    sibHpAlpha       = rc / (rc + dt);
    sibHpPrevIn      = 0.0f;
    sibHpPrevOut     = 0.0f;
    sibLowEnv        = 0.0f;
    sibHighEnv       = 0.0f;
    sibEnvCoeff      = std::exp(-1.0f / (static_cast<float>(sampleRate) * 0.005f));
    voicedBlend      = 0.0f;
    voicedBlendCoeff = std::exp(-1.0f / (static_cast<float>(sampleRate) * 0.008f));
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

    // 1. Входящий MIDI из DAW (режим MIDI In)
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

    const float gateLinear      = juce::Decibels::decibelsToGain(gateDb);

    // При SPEED = 0 ms — жёсткий LOCK; при 20–45 ms — естественный живой голос с сохранением вибрато
    const float vibratoPreserve = std::clamp(speedMs / 35.0f, 0.0f, 1.0f);
    const float targetGlideMs   = speedMs * 0.55f;
    const float glideCoeff      = (targetGlideMs < 0.5f)
        ? 0.0f
        : std::exp(-1.0f / (static_cast<float>(currentSampleRate) * (targetGlideMs * 0.001f)));

    const float shiftSmoothMs   = 6.0f + speedMs * 0.45f;
    const float shiftCoeff      = std::exp(-1.0f / (static_cast<float>(currentSampleRate) * (shiftSmoothMs * 0.001f)));
    const float releaseCoeff    = std::exp(-1.0f / (static_cast<float>(currentSampleRate) * 0.045f));

    const int   maxRefHold      = static_cast<int>(currentSampleRate * 0.20);
    const int   maxMainHold     = static_cast<int>(currentSampleRate * 0.09);
    // 6.5 кГц сохраняет естественный «воздух» голоса без металлического звона
    const float tonalityLimit   = 6500.0f / static_cast<float>(currentSampleRate);

    constexpr float kHeadroomIn  = 0.79432823f; // -2 dB запаса против клиппинга
    constexpr float kHeadroomOut = 1.25892541f; // +2 dB возврат громкости

    float scPeak = 0.0f;

    for (int offset = 0; offset < numSamples; offset += kSubBlockSize)
    {
        const int slice = std::min(kSubBlockSize, numSamples - offset);
        float alignedSemitonesForBlock = controlSemitones;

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

            // Быстрый детектор шипящих и глухих согласных (пропускаем их чистыми)
            const float highPart = sibHpAlpha * (sibHpPrevOut + mainMono - sibHpPrevIn);
            sibHpPrevIn = mainMono;
            sibHpPrevOut = highPart;
            const float lowPart = mainMono - highPart;

            sibHighEnv = sibEnvCoeff * sibHighEnv + (1.0f - sibEnvCoeff) * std::abs(highPart);
            sibLowEnv  = sibEnvCoeff * sibLowEnv  + (1.0f - sibEnvCoeff) * std::abs(lowPart);
            const bool isSibilant = (sibHighEnv > sibLowEnv * 1.45f) && (sibHighEnv > gateLinear * 0.5f);

            const bool mainUpdated = mainDetector.pushSample(mainMono, gateLinear);
            const bool refUpdated  = refDetector.pushSample(scMono, gateLinear);

            if (mainUpdated || refUpdated)
            {
                const float fMain = mainDetector.getFrequency();
                const float fRef  = refDetector.getFrequency();
                const bool mainVoiced = (fMain > 70.0f && mainDetector.getConfidence() > 0.72f);
                const bool refVoiced  = (fRef  > 70.0f && refDetector.getConfidence()  > 0.72f);

                const float snappedRefMidi = refVoiced
                    ? ScaleQuantizer::snap(freqToMidi(fRef), scaleMode, rootNote)
                    : 0.0f;
                uiRefMidiNote.store(snappedRefMidi);

                if (mainVoiced)
                {
                    const float rawMain = freqToMidi(fMain);

                    // Мёртвая зона 0.10 st гасит мелкое дрожание YIN (убирает металлический звон)
                    if (currentMainMidi < 20.0f || mainHoldCounter <= 0)
                    {
                        currentMainMidi = rawMain;
                        stableMainMidi  = rawMain;
                    }
                    else
                    {
                        const float microDelta = rawMain - currentMainMidi;
                        if (std::abs(microDelta) > 0.10f)
                        {
                            if (std::abs(microDelta) < 0.45f)
                                currentMainMidi = 0.45f * currentMainMidi + 0.55f * rawMain;
                            else
                                currentMainMidi = rawMain;
                        }

                        // Отслеживание центра ноты без сплющивания живого вибрато
                        const float noteDelta = rawMain - stableMainMidi;
                        if (std::abs(noteDelta) > 1.15f)
                            stableMainMidi = 0.35f * stableMainMidi + 0.65f * rawMain;
                        else
                            stableMainMidi = 0.88f * stableMainMidi + 0.12f * rawMain;
                    }

                    isMainVoicedLocal = true;
                    mainHoldCounter = maxMainHold;
                    uiMainMidiNote.store(currentMainMidi);
                }
                else
                {
                    isMainVoicedLocal = false;
                    if (mainHoldCounter <= 0)
                        uiMainMidiNote.store(0.0f);
                }

                // Определяем сырую целевую ноту
                float rawTargetMidi = 0.0f;
                if (sourceMode == 0)
                {
                    rawTargetMidi = snappedRefMidi;
                }
                else if (sourceMode == 1)
                {
                    const double samplePpq = blockStartPpq + (isPlaying ? (static_cast<double>(idx) * ppqPerSample) : 0.0);
                    const int edNote = noteTrack.getNoteAtPpq(samplePpq);
                    if (edNote >= 24)
                        rawTargetMidi = static_cast<float>(edNote);
                }
                else
                {
                    if (liveMidiNote >= 24)
                        rawTargetMidi = static_cast<float>(liveMidiNote);
                }

                // Применяем режим октавы
                float effectiveTarget = 0.0f;
                if (rawTargetMidi >= 24.0f)
                {
                    if (isMainVoicedLocal)
                    {
                        if (avgMainMidi < 20.0f)   avgMainMidi   = stableMainMidi;
                        else                       avgMainMidi   = 0.985f * avgMainMidi   + 0.015f * stableMainMidi;

                        if (avgTargetMidi < 20.0f) avgTargetMidi = rawTargetMidi;
                        else                       avgTargetMidi = 0.985f * avgTargetMidi + 0.015f * rawTargetMidi;

                        const float meanDiff = avgMainMidi - avgTargetMidi;
                        const float desiredOct = std::clamp(std::round(meanDiff / 12.0f) * 12.0f, -24.0f, 24.0f);
                        if (std::abs(meanDiff - autoOctaveOffset) > 7.5f)
                            autoOctaveOffset = desiredOct;
                    }

                    switch (octaveMode)
                    {
                        case 0: effectiveTarget = rawTargetMidi; break;
                        case 1: effectiveTarget = rawTargetMidi + autoOctaveOffset; break;
                        case 2:
                        {
                            effectiveTarget = rawTargetMidi;
                            if (stableMainMidi >= 24.0f)
                            {
                                while (effectiveTarget - stableMainMidi >  6.0f) effectiveTarget -= 12.0f;
                                while (effectiveTarget - stableMainMidi < -6.0f) effectiveTarget += 12.0f;
                            }
                            break;
                        }
                        case 3: effectiveTarget = rawTargetMidi - 12.0f; break;
                        case 4: effectiveTarget = rawTargetMidi + 12.0f; break;
                        case 5: effectiveTarget = rawTargetMidi - 24.0f; break;
                        case 6: effectiveTarget = rawTargetMidi + 24.0f; break;
                        default: effectiveTarget = rawTargetMidi; break;
                    }

                    lastValidTarget = effectiveTarget;
                    refHoldCounter = maxRefHold;
                    uiTargetMidiNote.store(effectiveTarget);
                }
                else
                {
                    if (sourceMode != 0)
                    {
                        refHoldCounter = 0;
                        lastValidTarget = 0.0f;
                        uiTargetMidiNote.store(0.0f);
                    }
                    else if (refHoldCounter <= 0)
                    {
                        lastValidTarget = 0.0f;
                        uiTargetMidiNote.store(0.0f);
                    }
                }
            }

            if (refHoldCounter  > 0) --refHoldCounter;
            if (mainHoldCounter > 0) --mainHoldCounter;

            const bool haveTarget = (lastValidTarget >= 24.0f) && (refHoldCounter > 0);
            if (isMainVoicedLocal && haveTarget)
            {
                if (glidedTargetMidi < 24.0f || glideCoeff <= 0.0f)
                    glidedTargetMidi = lastValidTarget;
                else
                    glidedTargetMidi = glideCoeff * glidedTargetMidi + (1.0f - glideCoeff) * lastValidTarget;

                // Смешиваем мгновенную ноту (для 0 ms LOCK) и центр ноты (для живого вибрато)
                const float effectiveMainMidi = currentMainMidi * (1.0f - vibratoPreserve)
                                              + stableMainMidi  * vibratoPreserve;

                desiredShift = std::clamp(glidedTargetMidi - effectiveMainMidi, -24.0f, 24.0f) * amount;
                controlSemitones = shiftCoeff * controlSemitones + (1.0f - shiftCoeff) * desiredShift;
                uiPitchLocked.store(true);
            }
            else if (mainHoldCounter <= 0 || !haveTarget)
            {
                if (!haveTarget)
                    glidedTargetMidi = 0.0f;

                desiredShift = 0.0f;
                controlSemitones = releaseCoeff * controlSemitones;
                uiPitchLocked.store(false);
            }

            // Огибающая обхода согласных и шипящих (выровненная ровно по totalLatency)
            const bool wantShifted = (isMainVoicedLocal || mainHoldCounter > 0)
                                  && haveTarget
                                  && !isSibilant
                                  && (std::abs(controlSemitones) > 0.04f);
            voicedBlend = voicedBlendCoeff * voicedBlend + (1.0f - voicedBlendCoeff) * (wantShifted ? 1.0f : 0.0f);

            if (totalLatency > 0)
            {
                sliceVoicedBlend[static_cast<size_t>(s)] = voicedDelayBuf[static_cast<size_t>(dryDelayPos)];
                voicedDelayBuf[static_cast<size_t>(dryDelayPos)] = voicedBlend;
            }
            else
            {
                sliceVoicedBlend[static_cast<size_t>(s)] = voicedBlend;
            }

            // Синхронизация управляющего сдвига с FFT-окном
            if (shiftDelaySamples > 0)
            {
                alignedSemitonesForBlock = shiftDelayBuf[static_cast<size_t>(shiftDelayPos)];
                shiftDelayBuf[static_cast<size_t>(shiftDelayPos)] = controlSemitones;
                shiftDelayPos = (shiftDelayPos + 1) % shiftDelaySamples;
            }
            else
            {
                alignedSemitonesForBlock = controlSemitones;
            }

            // Буферизация входа в Stretch и выровненного Dry
            for (int ch = 0; ch < numMainCh; ++ch)
            {
                const float rawDry = mainBus.getSample(ch, idx);
                scratchIn.setSample(ch, s, rawDry * kHeadroomIn);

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

        stretch.setTransposeSemitones(alignedSemitonesForBlock, tonalityLimit);
        stretch.setFormantSemitones(formantShift, preserveFormant);

        stretch.process(scratchIn.getArrayOfWritePointers(), slice,
                        scratchOut.getArrayOfWritePointers(), slice);

        for (int ch = 0; ch < numMainCh; ++ch)
        {
            auto* dst = mainBus.getWritePointer(ch, offset);
            const auto* wet = scratchOut.getReadPointer(ch);
            for (int s = 0; s < slice; ++s)
            {
                const float vb = sliceVoicedBlend[static_cast<size_t>(s)];
                const float cleanTuned = dst[s] * (1.0f - vb) + (wet[s] * kHeadroomOut) * vb;
                dst[s] = softLimit(dst[s] * (1.0f - mix) + cleanTuned * mix);
            }
        }
    }

    uiSidechainActive.store(scPeak > gateLinear * 0.5f);
    uiShiftSemitones.store(controlSemitones);

    const float mainNote = uiMainMidiNote.load();
    uiTunedMidiNote.store(mainNote > 0.0f ? (mainNote + controlSemitones) : 0.0f);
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
