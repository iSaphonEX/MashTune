#include "PluginEditor.h"

namespace Palette
{
    const juce::Colour bgDark        { 0xff111319 };
    const juce::Colour panelBg       { 0xff191c25 };
    const juce::Colour panelBorder   { 0xff292f3f };
    const juce::Colour refCyan       { 0xff38bdf8 };
    const juce::Colour vocalViolet   { 0xffc084fc };
    const juce::Colour formantAmber  { 0xfff59e0b };
    const juce::Colour lockGreen     { 0xff34d399 };
    const juce::Colour recRed        { 0xffef4444 };
    const juce::Colour origGhost     { 0xff64748b };
    const juce::Colour textPrimary   { 0xfff1f5f9 };
    const juce::Colour textMuted     { 0xff94a3b8 };
}

MashTuneLookAndFeel::MashTuneLookAndFeel()
{
    setColour(juce::ComboBox::backgroundColourId, Palette::bgDark);
    setColour(juce::ComboBox::outlineColourId,    Palette::panelBorder);
    setColour(juce::ComboBox::textColourId,       Palette::textPrimary);
    setColour(juce::ComboBox::arrowColourId,      Palette::textMuted);

    setColour(juce::PopupMenu::backgroundColourId,            Palette::panelBg);
    setColour(juce::PopupMenu::textColourId,                  Palette::textPrimary);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, Palette::vocalViolet.withAlpha(0.28f));

    setColour(juce::TextButton::textColourOffId, Palette::textMuted);
    setColour(juce::TextButton::textColourOnId,  Palette::textPrimary);
}

void MashTuneLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                           juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                         static_cast<float>(width), static_cast<float>(height)).reduced(6.0f);
    const auto radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto angle  = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    juce::Path bgArc;
    bgArc.addCentredArc(centre.x, centre.y, radius - 3.0f, radius - 3.0f,
                        0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(Palette::panelBorder);
    g.strokePath(bgArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool isBipolar = (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0);
    const float midAngle = rotaryStartAngle + 0.5f * (rotaryEndAngle - rotaryStartAngle);
    const float arcStart = isBipolar ? std::min(midAngle, angle) : rotaryStartAngle;
    const float arcEnd   = isBipolar ? std::max(midAngle, angle) : angle;

    juce::Path valArc;
    valArc.addCentredArc(centre.x, centre.y, radius - 3.0f, radius - 3.0f,
                         0.0f, arcStart, arcEnd, true);
    g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
    g.strokePath(valArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour(Palette::bgDark);
    g.fillEllipse(centre.x - radius + 10.0f, centre.y - radius + 10.0f,
                  (radius - 10.0f) * 2.0f, (radius - 10.0f) * 2.0f);

    g.setColour(Palette::textPrimary);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawFittedText(slider.getTextFromValue(slider.getValue()),
                     bounds.toNearestInt(), juce::Justification::centred, 1);
}

void MashTuneLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                               const juce::Colour&, bool isHighlighted, bool)
{
    auto area = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool on = button.getToggleState();
    const auto accent = button.findColour(juce::TextButton::buttonOnColourId);

    g.setColour(on ? accent.withAlpha(0.22f) : Palette::panelBg);
    g.fillRoundedRectangle(area, 8.0f);

    g.setColour(on ? accent : (isHighlighted ? Palette::textMuted : Palette::panelBorder));
    g.drawRoundedRectangle(area, 8.0f, 1.2f);
}

MashTuneAudioProcessorEditor::MashTuneAudioProcessorEditor(MashTuneAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p), midiRoll(p.getNoteTrack())
{
    setLookAndFeel(&lookAndFeel);
    setSize(820, 590);

    // 3 кнопки режима в шапке
    auto setupModeBtn = [this](juce::TextButton& b, int idx, juce::Colour accent)
    {
        b.setColour(juce::TextButton::buttonOnColourId, accent);
        b.onClick = [this, idx] { setSourceMode(idx); };
        addAndMakeVisible(b);
    };

    setupModeBtn(modeSidechainBtn, 0, Palette::refCyan);
    setupModeBtn(modeEditorBtn,    1, Palette::vocalViolet);
    setupModeBtn(modeMidiInBtn,    2, Palette::lockGreen);

    // Панель инструментов MIDI-редактора
    recRefBtn.setClickingTogglesState(true);
    recRefBtn.setColour(juce::TextButton::buttonOnColourId, Palette::recRed);
    recRefBtn.onClick = [this]
    {
        if (!recRefBtn.getToggleState())
            commitCapturedNote();
    };
    addChildComponent(recRefBtn);

    gridBox.addItemList({ "Grid: 1/4", "Grid: 1/8", "Grid: 1/16", "Grid: Free" }, 1);
    gridBox.setSelectedItemIndex(1, juce::dontSendNotification);
    gridBox.onChange = [this]
    {
        static constexpr double steps[] = { 1.0, 0.5, 0.25, 0.0 };
        const int idx = juce::jlimit(0, 3, gridBox.getSelectedItemIndex());
        midiRoll.setGridStepPpq(steps[idx]);
    };
    addChildComponent(gridBox);

    followBtn.setClickingTogglesState(true);
    followBtn.setToggleState(true, juce::dontSendNotification);
    followBtn.setColour(juce::TextButton::buttonOnColourId, Palette::refCyan);
    followBtn.onClick = [this] { midiRoll.setFollowPlayhead(followBtn.getToggleState()); };
    addChildComponent(followBtn);

    auto setupToolBtn = [this](juce::TextButton& b, juce::Colour accent, std::function<void()> fn)
    {
        b.setColour(juce::TextButton::buttonOnColourId, accent);
        b.onClick = std::move(fn);
        addChildComponent(b);
    };

    setupToolBtn(scrollLBtn, Palette::textMuted, [this] { midiRoll.scrollBars(-2.0); });
    setupToolBtn(scrollRBtn, Palette::textMuted, [this] { midiRoll.scrollBars(2.0); });
    setupToolBtn(zoomOutBtn, Palette::textMuted, [this] { midiRoll.zoomHorizontal(0.8); });
    setupToolBtn(zoomInBtn,  Palette::textMuted, [this] { midiRoll.zoomHorizontal(1.25); });
    setupToolBtn(clearBtn,   Palette::recRed,    [this] {
        commitCapturedNote();
        processor.getNoteTrack().clear();
        midiRoll.clearTrace();
        midiRoll.repaint();
    });

    addChildComponent(midiRoll);

    // Ручки
    auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
    {
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setColour(juce::Slider::rotarySliderFillColourId, accent);
        addAndMakeVisible(s);

        l.setText(name, juce::dontSendNotification);
        l.setJustificationType(juce::Justification::centred);
        l.setColour(juce::Label::textColourId, Palette::textMuted);
        l.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        addAndMakeVisible(l);
    };

    setupKnob(amountSlider,  amountLabel,  "TRANSFER",  Palette::vocalViolet);
    setupKnob(speedSlider,   speedLabel,   "SPEED",     Palette::refCyan);
    setupKnob(formantSlider, formantLabel, "FORMANT",   Palette::formantAmber);
    setupKnob(gateSlider,    gateLabel,    "GATE",      Palette::refCyan.darker(0.25f));
    setupKnob(mixSlider,     mixLabel,     "DRY / WET", Palette::lockGreen);

    formantsButton.setClickingTogglesState(true);
    formantsButton.setColour(juce::TextButton::buttonOnColourId, Palette::formantAmber);
    addAndMakeVisible(formantsButton);

    auto setupCombo = [this](juce::ComboBox& box, juce::Label& lbl, const juce::String& title, const juce::StringArray& items)
    {
        box.addItemList(items, 1);
        addAndMakeVisible(box);

        lbl.setText(title, juce::dontSendNotification);
        lbl.setJustificationType(juce::Justification::centredLeft);
        lbl.setColour(juce::Label::textColourId, Palette::textMuted);
        lbl.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        addAndMakeVisible(lbl);
    };

    setupCombo(octaveBox, octaveLabel, "OCTAVE",
               { "Auto (Smart)", "-1 Octave", "Exact Match", "+1 Octave" });
    setupCombo(scaleBox, scaleLabel, "SCALE SNAP",
               { "Off (Exact Ref)", "Chromatic", "Major", "Natural Minor", "Harmonic Minor", "Pentatonic Maj", "Pentatonic Min" });
    setupCombo(rootBox, rootLabel, "KEY",
               { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" });

    amountAttach   = std::make_unique<SliderAttach>(processor.apvts, "amount",           amountSlider);
    speedAttach    = std::make_unique<SliderAttach>(processor.apvts, "speed",            speedSlider);
    formantAttach  = std::make_unique<SliderAttach>(processor.apvts, "formant",          formantSlider);
    gateAttach     = std::make_unique<SliderAttach>(processor.apvts, "gate",             gateSlider);
    mixAttach      = std::make_unique<SliderAttach>(processor.apvts, "mix",              mixSlider);
    formantsAttach = std::make_unique<ButtonAttach>(processor.apvts, "preserveFormants", formantsButton);
    octaveAttach   = std::make_unique<ComboAttach> (processor.apvts, "octave",           octaveBox);
    scaleAttach    = std::make_unique<ComboAttach> (processor.apvts, "scale",            scaleBox);
    rootAttach     = std::make_unique<ComboAttach> (processor.apvts, "root",             rootBox);

    startTimerHz(45);
}

MashTuneAudioProcessorEditor::~MashTuneAudioProcessorEditor()
{
    stopTimer();
    commitCapturedNote();
    setLookAndFeel(nullptr);
}

void MashTuneAudioProcessorEditor::setSourceMode(int modeIdx)
{
    if (auto* param = processor.apvts.getParameter("mode"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(modeIdx)));
        param->endChangeGesture();
    }
}

juce::String MashTuneAudioProcessorEditor::midiToNoteName(float midiNote)
{
    if (midiNote < 24.0f) return "--";
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int rounded = static_cast<int>(std::round(midiNote));
    const int noteIdx = ((rounded % 12) + 12) % 12;
    const int octave  = (rounded / 12) - 1;
    return juce::String(names[noteIdx]) + juce::String(octave);
}

void MashTuneAudioProcessorEditor::commitCapturedNote()
{
    if (isCapturingNote)
    {
        const double len = captureLastPpq - captureStartPpq;
        if (len >= 0.16 && capturePitch >= 24)
        {
            const double snappedStart = std::max(0.0, std::round(captureStartPpq * 4.0) / 4.0);
            const double snappedLen   = std::max(0.25, std::round(len * 4.0) / 4.0);
            processor.getNoteTrack().addNoteReplacingOverlap({ snappedStart, snappedLen, capturePitch });
        }
    }
    isCapturingNote = false;
    capturePitch = -1;
    captureGapTicks = 0;
    midiRoll.setLivePreviewNote(false, {});
}

void MashTuneAudioProcessorEditor::updateSidechainCapture(double ppq, bool playing, float refMidi)
{
    if (!recRefBtn.getToggleState() || !playing)
    {
        if (isCapturingNote)
            commitCapturedNote();
        return;
    }

    // Если плейхед прыгнул назад (луп) — завершаем текущую ноту
    if (isCapturingNote && ppq < captureLastPpq - 0.05)
        commitCapturedNote();

    if (refMidi >= 24.0f)
    {
        const int pitch = juce::jlimit(36, 88, static_cast<int>(std::round(refMidi)));
        captureGapTicks = 0;

        if (!isCapturingNote)
        {
            isCapturingNote = true;
            capturePitch    = pitch;
            captureStartPpq = ppq;
            captureLastPpq  = ppq + 0.05;
        }
        else if (pitch == capturePitch)
        {
            captureLastPpq = std::max(captureLastPpq, ppq);
        }
        else
        {
            commitCapturedNote();
            isCapturingNote = true;
            capturePitch    = pitch;
            captureStartPpq = ppq;
            captureLastPpq  = ppq + 0.05;
        }

        midiRoll.setLivePreviewNote(true, { captureStartPpq, std::max(0.15, captureLastPpq - captureStartPpq), capturePitch });
    }
    else if (isCapturingNote)
    {
        ++captureGapTicks;
        if (captureGapTicks > 3)
            commitCapturedNote();
    }
}

void MashTuneAudioProcessorEditor::timerCallback()
{
    const int modeIdx = static_cast<int>(processor.apvts.getRawParameterValue("mode")->load());
    modeSidechainBtn.setToggleState(modeIdx == 0, juce::dontSendNotification);
    modeEditorBtn.setToggleState   (modeIdx == 1, juce::dontSendNotification);
    modeMidiInBtn.setToggleState   (modeIdx == 2, juce::dontSendNotification);

    const bool showEditor = (modeIdx == 1);
    midiRoll.setVisible(showEditor);
    recRefBtn.setVisible(showEditor);
    gridBox.setVisible(showEditor);
    followBtn.setVisible(showEditor);
    scrollLBtn.setVisible(showEditor);
    scrollRBtn.setVisible(showEditor);
    zoomOutBtn.setVisible(showEditor);
    zoomInBtn.setVisible(showEditor);
    clearBtn.setVisible(showEditor);

    const float origMidi   = processor.uiMainMidiNote.load();
    const float refMidi    = processor.uiRefMidiNote.load();
    const float targetMidi = processor.uiTargetMidiNote.load();
    const float tunedMidi  = processor.uiTunedMidiNote.load();
    const double ppq       = processor.uiPlayheadPpq.load();
    const bool playing     = processor.uiIsPlaying.load();

    origHistory[static_cast<size_t>(historyIndex)]   = origMidi;
    targetHistory[static_cast<size_t>(historyIndex)] = targetMidi;
    tunedHistory[static_cast<size_t>(historyIndex)]  = tunedMidi;
    historyIndex = (historyIndex + 1) % historySize;

    updateSidechainCapture(ppq, playing, refMidi);

    if (showEditor)
        midiRoll.updatePlaybackState(ppq, playing, origMidi, tunedMidi);

    const int scaleIdx = scaleBox.getSelectedItemIndex();
    const bool needsKey = (scaleIdx >= 2);
    rootBox.setEnabled(needsKey);
    rootBox.setAlpha(needsKey ? 1.0f : 0.4f);

    repaint();
}

void MashTuneAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(Palette::bgDark);

    // Шапка
    g.setColour(Palette::textPrimary);
    g.setFont(juce::FontOptions(21.0f, juce::Font::bold));
    g.drawText("MashTune", 24, 14, 114, 28, juce::Justification::centredLeft);

    auto tagArea = juce::Rectangle<float>(134.0f, 19.0f, 42.0f, 18.0f);
    g.setColour(Palette::vocalViolet.withAlpha(0.18f));
    g.fillRoundedRectangle(tagArea, 5.0f);
    g.setColour(Palette::vocalViolet);
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText("v3.0", tagArea, juce::Justification::centred);

    // Бейдж статуса справа вверху
    const int modeIdx = static_cast<int>(processor.apvts.getRawParameterValue("mode")->load());
    const bool scActive = processor.uiSidechainActive.load();
    const bool locked   = processor.uiPitchLocked.load();
    const int liveMidi  = processor.uiLiveMidiNote.load();

    juce::String badgeText;
    juce::Colour badgeCol = Palette::panelBorder;
    bool dotActive = false;

    if (modeIdx == 0)
    {
        dotActive = scActive;
        badgeCol  = scActive ? Palette::lockGreen : Palette::panelBorder;
        badgeText = scActive ? (locked ? "SIDECHAIN LOCKED" : "SIDECHAIN READY") : "NO SIDECHAIN";
    }
    else if (modeIdx == 1)
    {
        const bool rec = recRefBtn.getToggleState();
        dotActive = true;
        badgeCol  = rec ? Palette::recRed : Palette::vocalViolet;
        badgeText = rec ? "CAPTURING REF..." : (locked ? "EDITOR LOCKED" : "MIDI EDITOR ON");
    }
    else
    {
        dotActive = (liveMidi >= 24);
        badgeCol  = dotActive ? Palette::lockGreen : Palette::panelBorder;
        badgeText = dotActive ? ("MIDI IN: " + midiToNoteName(static_cast<float>(liveMidi))) : "WAITING MIDI IN";
    }

    auto badgeArea = juce::Rectangle<float>(626.0f, 15.0f, 170.0f, 26.0f);
    g.setColour(Palette::panelBg);
    g.fillRoundedRectangle(badgeArea, 13.0f);
    g.setColour(badgeCol);
    g.drawRoundedRectangle(badgeArea, 13.0f, 1.2f);

    g.setColour(dotActive ? badgeCol : Palette::textMuted.withAlpha(0.5f));
    g.fillEllipse(638.0f, 23.5f, 9.0f, 9.0f);

    g.setColour(dotActive ? Palette::textPrimary : Palette::textMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText(badgeText, 652, 15, 138, 26, juce::Justification::centredLeft);

    // Центральная область: в режиме MIDI Editor рисуем только подсказку в тулбаре
    if (modeIdx == 1)
    {
        g.setColour(Palette::textMuted);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("LMB: Draw / Drag / Resize  |  RMB: Delete",
                   494, 58, 214, 26, juce::Justification::centredRight);
    }
    else
    {
        // Живой график питча для режимов Sidechain и MIDI In
        auto graphArea = juce::Rectangle<float>(24.0f, 56.0f, 772.0f, 296.0f);
        g.setColour(Palette::panelBg);
        g.fillRoundedRectangle(graphArea, 12.0f);
        g.setColour(Palette::panelBorder);
        g.drawRoundedRectangle(graphArea, 12.0f, 1.0f);

        constexpr float minMidi = 40.0f;
        constexpr float maxMidi = 84.0f;

        for (int m = 48; m <= 72; m += 12)
        {
            const float normY = 1.0f - (static_cast<float>(m) - minMidi) / (maxMidi - minMidi);
            const float y = graphArea.getY() + 30.0f + normY * (graphArea.getHeight() - 44.0f);

            g.setColour(Palette::panelBorder.withAlpha(0.45f));
            g.drawHorizontalLine(static_cast<int>(y), graphArea.getX() + 36.0f, graphArea.getRight() - 12.0f);

            g.setColour(Palette::textMuted.withAlpha(0.55f));
            g.setFont(juce::FontOptions(10.0f));
            g.drawText("C" + juce::String((m / 12) - 1),
                       static_cast<int>(graphArea.getX() + 10.0f), static_cast<int>(y - 7.0f),
                       22, 14, juce::Justification::centredLeft);
        }

        auto drawCurve = [&](const std::array<float, historySize>& hist, juce::Colour colour, float thickness, bool glow)
        {
            juce::Path path;
            bool started = false;

            for (int i = 0; i < historySize; ++i)
            {
                const float val = hist[static_cast<size_t>((historyIndex + i) % historySize)];
                if (val < minMidi || val > maxMidi)
                {
                    started = false;
                    continue;
                }
                const float x = graphArea.getX() + 38.0f + (static_cast<float>(i) / (historySize - 1)) * (graphArea.getWidth() - 52.0f);
                const float normY = 1.0f - (val - minMidi) / (maxMidi - minMidi);
                const float y = graphArea.getY() + 30.0f + normY * (graphArea.getHeight() - 44.0f);

                if (!started) { path.startNewSubPath(x, y); started = true; }
                else          { path.lineTo(x, y); }
            }

            if (glow)
            {
                g.setColour(colour.withAlpha(0.20f));
                g.strokePath(path, juce::PathStrokeType(thickness + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour(colour);
            g.strokePath(path, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };

        drawCurve(origHistory,   Palette::origGhost.withAlpha(0.45f), 1.4f, false);
        drawCurve(targetHistory, Palette::refCyan,                    2.4f, true);
        drawCurve(tunedHistory,  Palette::vocalViolet,                2.6f, true);

        const float mainN   = processor.uiMainMidiNote.load();
        const float targetN = processor.uiTargetMidiNote.load();
        const float shift   = processor.uiShiftSemitones.load();

        const juce::String shiftStr = (shift >= 0.0f ? "+" : "") + juce::String(shift, 1) + " st";
        const juce::String noteInfo = "VOCAL: " + midiToNoteName(mainN)
                                    + "   ->   TARGET: " + midiToNoteName(targetN)
                                    + "   (" + shiftStr + ")";

        g.setColour(Palette::textPrimary);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(noteInfo, 38, 63, 380, 20, juce::Justification::centredLeft);

        auto drawLegend = [&](float x, juce::Colour c, const juce::String& label)
        {
            g.setColour(c);
            g.fillEllipse(x, 69.0f, 7.0f, 7.0f);
            g.setColour(Palette::textMuted);
            g.setFont(juce::FontOptions(10.5f));
            g.drawText(label, static_cast<int>(x + 11.0f), 63, 68, 19, juce::Justification::centredLeft);
        };

        drawLegend(554.0f, Palette::origGhost,   "Original");
        drawLegend(628.0f, Palette::refCyan,     modeIdx == 0 ? "Reference" : "MIDI Target");
        drawLegend(718.0f, Palette::vocalViolet, "Tuned");
    }

    // Нижняя панель контролов
    auto controlsArea = juce::Rectangle<float>(24.0f, 364.0f, 772.0f, 204.0f);
    g.setColour(Palette::panelBg);
    g.fillRoundedRectangle(controlsArea, 12.0f);
    g.setColour(Palette::panelBorder);
    g.drawRoundedRectangle(controlsArea, 12.0f, 1.0f);

    g.setColour(Palette::panelBorder.withAlpha(0.6f));
    g.drawHorizontalLine(432, controlsArea.getX() + 18.0f, controlsArea.getRight() - 18.0f);
}

void MashTuneAudioProcessorEditor::resized()
{
    // Кнопки режимов и Formant Lock в шапке
    modeSidechainBtn.setBounds(196, 15, 92, 26);
    modeEditorBtn.setBounds   (292, 15, 96, 26);
    modeMidiInBtn.setBounds   (392, 15, 86, 26);
    formantsButton.setBounds  (496, 15, 120, 26);

    // Тулбар MIDI-редактора и сам Piano Roll
    recRefBtn.setBounds  (24,  58, 96, 26);
    gridBox.setBounds    (128, 58, 108, 26);
    followBtn.setBounds  (244, 58, 76, 26);
    scrollLBtn.setBounds (330, 58, 32, 26);
    scrollRBtn.setBounds (366, 58, 32, 26);
    zoomOutBtn.setBounds (408, 58, 32, 26);
    zoomInBtn.setBounds  (444, 58, 32, 26);
    clearBtn.setBounds   (716, 58, 80, 26);

    midiRoll.setBounds(24, 90, 772, 262);

    // Верхняя полоса селекторов
    octaveLabel.setBounds(44,  374, 216, 16);
    octaveBox.setBounds  (44,  392, 216, 28);

    scaleLabel.setBounds (282, 374, 240, 16);
    scaleBox.setBounds   (282, 392, 240, 28);

    rootLabel.setBounds  (544, 374, 232, 16);
    rootBox.setBounds    (544, 392, 232, 28);

    // 5 основных ручек
    const int knobSize = 92;
    const int knobY    = 444;
    const int labelY   = knobY + knobSize + 2;
    const int startX   = 60;
    const int stepX    = 152;

    amountSlider.setBounds (startX + stepX * 0, knobY, knobSize, knobSize);
    amountLabel.setBounds  (startX + stepX * 0, labelY, knobSize, 18);

    speedSlider.setBounds  (startX + stepX * 1, knobY, knobSize, knobSize);
    speedLabel.setBounds   (startX + stepX * 1, labelY, knobSize, 18);

    formantSlider.setBounds(startX + stepX * 2, knobY, knobSize, knobSize);
    formantLabel.setBounds (startX + stepX * 2, labelY, knobSize, 18);

    gateSlider.setBounds   (startX + stepX * 3, knobY, knobSize, knobSize);
    gateLabel.setBounds    (startX + stepX * 3, labelY, knobSize, 18);

    mixSlider.setBounds    (startX + stepX * 4, knobY, knobSize, knobSize);
    mixLabel.setBounds     (startX + stepX * 4, labelY, knobSize, 18);
}
