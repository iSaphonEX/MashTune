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

    // Фоновая дуга
    juce::Path bgArc;
    bgArc.addCentredArc(centre.x, centre.y, radius - 3.0f, radius - 3.0f,
                        0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(Palette::panelBorder);
    g.strokePath(bgArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Активная дуга (для биполярной ручки Formant рисуем от центра 0)
    const bool isBipolar = (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0);
    const float midAngle = rotaryStartAngle + 0.5f * (rotaryEndAngle - rotaryStartAngle);
    const float arcStart = isBipolar ? std::min(midAngle, angle) : rotaryStartAngle;
    const float arcEnd   = isBipolar ? std::max(midAngle, angle) : angle;

    juce::Path valArc;
    valArc.addCentredArc(centre.x, centre.y, radius - 3.0f, radius - 3.0f,
                         0.0f, arcStart, arcEnd, true);
    g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
    g.strokePath(valArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Внутренний круг
    g.setColour(Palette::bgDark);
    g.fillEllipse(centre.x - radius + 10.0f, centre.y - radius + 10.0f,
                  (radius - 10.0f) * 2.0f, (radius - 10.0f) * 2.0f);

    // Значение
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

    g.setColour(on ? Palette::formantAmber.withAlpha(0.18f) : Palette::panelBg);
    g.fillRoundedRectangle(area, 13.0f);

    g.setColour(on ? Palette::formantAmber : (isHighlighted ? Palette::textMuted : Palette::panelBorder));
    g.drawRoundedRectangle(area, 13.0f, 1.2f);
}

MashTuneAudioProcessorEditor::MashTuneAudioProcessorEditor(MashTuneAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    setSize(720, 490);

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
    setLookAndFeel(nullptr);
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

void MashTuneAudioProcessorEditor::timerCallback()
{
    origHistory[static_cast<size_t>(historyIndex)]  = processor.uiMainMidiNote.load();
    refHistory[static_cast<size_t>(historyIndex)]   = processor.uiRefMidiNote.load();
    tunedHistory[static_cast<size_t>(historyIndex)] = processor.uiTunedMidiNote.load();
    historyIndex = (historyIndex + 1) % historySize;

    // Подсвечиваем выбор тоники только когда включён Scale Snap (кроме Off и Chromatic)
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
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("MashTune", 24, 15, 130, 28, juce::Justification::centredLeft);

    auto tagArea = juce::Rectangle<float>(138.0f, 20.0f, 44.0f, 18.0f);
    g.setColour(Palette::vocalViolet.withAlpha(0.18f));
    g.fillRoundedRectangle(tagArea, 5.0f);
    g.setColour(Palette::vocalViolet);
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText("v2.0", tagArea, juce::Justification::centred);

    // Статус Sidechain
    const bool scActive = processor.uiSidechainActive.load();
    const bool locked   = processor.uiPitchLocked.load();
    auto badgeArea = juce::Rectangle<float>(528.0f, 16.0f, 168.0f, 26.0f);
    g.setColour(Palette::panelBg);
    g.fillRoundedRectangle(badgeArea, 13.0f);
    g.setColour(scActive ? Palette::lockGreen : Palette::panelBorder);
    g.drawRoundedRectangle(badgeArea, 13.0f, 1.2f);

    g.setColour(scActive ? Palette::lockGreen : Palette::textMuted.withAlpha(0.5f));
    g.fillEllipse(540.0f, 24.5f, 9.0f, 9.0f);

    g.setColour(scActive ? Palette::textPrimary : Palette::textMuted);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText(scActive ? (locked ? "SIDECHAIN LOCKED" : "SIDECHAIN READY") : "NO SIDECHAIN",
               554, 16, 136, 26, juce::Justification::centredLeft);

    // График нот
    auto graphArea = juce::Rectangle<float>(24.0f, 56.0f, 672.0f, 196.0f);
    g.setColour(Palette::panelBg);
    g.fillRoundedRectangle(graphArea, 12.0f);
    g.setColour(Palette::panelBorder);
    g.drawRoundedRectangle(graphArea, 12.0f, 1.0f);

    constexpr float minMidi = 40.0f; // E2
    constexpr float maxMidi = 84.0f; // C6

    // Сетка октав с подписями C3, C4, C5
    for (int m = 48; m <= 72; m += 12)
    {
        const float normY = 1.0f - (static_cast<float>(m) - minMidi) / (maxMidi - minMidi);
        const float y = graphArea.getY() + 26.0f + normY * (graphArea.getHeight() - 38.0f);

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
            const float y = graphArea.getY() + 26.0f + normY * (graphArea.getHeight() - 38.0f);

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

    drawCurve(origHistory,  Palette::origGhost.withAlpha(0.45f), 1.4f, false);
    drawCurve(refHistory,   Palette::refCyan,                    2.4f, true);
    drawCurve(tunedHistory, Palette::vocalViolet,                2.6f, true);

    // Строка текущих нот
    const float mainN = processor.uiMainMidiNote.load();
    const float refN  = processor.uiRefMidiNote.load();
    const float shift = processor.uiShiftSemitones.load();

    const juce::String shiftStr = (shift >= 0.0f ? "+" : "") + juce::String(shift, 1) + " st";
    const juce::String noteInfo = "VOCAL: " + midiToNoteName(mainN)
                                + "   ->   TARGET: " + midiToNoteName(refN)
                                + "   (" + shiftStr + ")";

    g.setColour(Palette::textPrimary);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(noteInfo, 38, 63, 360, 20, juce::Justification::centredLeft);

    // Легенда
    auto drawLegend = [&](float x, juce::Colour c, const juce::String& label)
    {
        g.setColour(c);
        g.fillEllipse(x, 69.0f, 7.0f, 7.0f);
        g.setColour(Palette::textMuted);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(label, static_cast<int>(x + 11.0f), 63, 66, 19, juce::Justification::centredLeft);
    };

    drawLegend(456.0f, Palette::origGhost,   "Original");
    drawLegend(526.0f, Palette::refCyan,     "Reference");
    drawLegend(608.0f, Palette::vocalViolet, "Tuned");

    // Нижняя панель управления
    auto controlsArea = juce::Rectangle<float>(24.0f, 266.0f, 672.0f, 202.0f);
    g.setColour(Palette::panelBg);
    g.fillRoundedRectangle(controlsArea, 12.0f);
    g.setColour(Palette::panelBorder);
    g.drawRoundedRectangle(controlsArea, 12.0f, 1.0f);

    // Разделительная линия между селекторами и ручками
    g.setColour(Palette::panelBorder.withAlpha(0.6f));
    g.drawHorizontalLine(334, controlsArea.getX() + 18.0f, controlsArea.getRight() - 18.0f);
}

void MashTuneAudioProcessorEditor::resized()
{
    // Кнопка Formant Lock в шапке
    formantsButton.setBounds(394, 16, 124, 26);

    // Верхняя полоса селекторов внутри нижней панели
    octaveLabel.setBounds(44,  276, 180, 16);
    octaveBox.setBounds  (44,  294, 180, 28);

    scaleLabel.setBounds (248, 276, 220, 16);
    scaleBox.setBounds   (248, 294, 220, 28);

    rootLabel.setBounds  (492, 276, 184, 16);
    rootBox.setBounds    (492, 294, 184, 28);

    // 5 основных ручек
    const int knobSize = 92;
    const int knobY    = 346;
    const int labelY   = knobY + knobSize + 2;
    const int startX   = 44;
    const int stepX    = 134;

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
