#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include <algorithm>
#include "MidiNoteData.h"

class MidiRollComponent : public juce::Component
{
public:
    explicit MidiRollComponent(MidiNoteTrack& trackRef) : track(trackRef)
    {
        setWantsKeyboardFocus(true);
    }

    void setGridStepPpq(double step) { gridStepPpq = step; repaint(); }
    void setFollowPlayhead(bool shouldFollow) { followPlayhead = shouldFollow; }

    void zoomHorizontal(double factor)
    {
        pixelsPerBeat = juce::jlimit(18.0, 140.0, pixelsPerBeat * factor);
        repaint();
    }

    void scrollBars(double deltaBars)
    {
        viewStartPpq = std::max(0.0, viewStartPpq + deltaBars * 4.0);
        repaint();
    }

    void setLivePreviewNote(bool active, const EditorMidiNote& preview)
    {
        hasLivePreview = active;
        livePreview = preview;
    }

    void updatePlaybackState(double ppq, bool playing, float vocalOrigMidi, float vocalTunedMidi)
    {
        playheadPpq = ppq;
        isPlaying = playing;

        if (playing)
        {
            traceBuf[static_cast<size_t>(traceHead)] = { ppq, vocalOrigMidi, vocalTunedMidi };
            traceHead = (traceHead + 1) % traceSize;

            if (followPlayhead && getWidth() > static_cast<int>(keyWidth + 40))
            {
                const double visibleBeats = static_cast<double>(getWidth() - keyWidth) / pixelsPerBeat;
                if (ppq < viewStartPpq || ppq > viewStartPpq + visibleBeats * 0.85)
                    viewStartPpq = std::max(0.0, ppq - visibleBeats * 0.15);
            }
        }
        repaint();
    }

    void clearTrace()
    {
        traceBuf.fill({ -1.0, 0.0f, 0.0f });
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff13161f));
        g.fillRoundedRectangle(bounds, 8.0f);

        const float w = bounds.getWidth();
        const float h = bounds.getHeight();
        const float gridX = keyWidth;
        const float gridY = rulerHeight;
        const float gridW = w - gridX;
        const float gridH = h - gridY;

        // 1. Строки нот + клавиши слева
        const int numRows = static_cast<int>(std::ceil(gridH / rowHeight)) + 1;
        for (int r = 0; r < numRows; ++r)
        {
            const int midi = topVisibleMidi - r;
            if (midi < minMidi || midi > maxMidi)
                continue;

            const float y = gridY + static_cast<float>(r) * rowHeight;
            if (y > h) break;

            const int pc = ((midi % 12) + 12) % 12;
            const bool isBlack = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);

            // Фон строки сетки
            g.setColour(isBlack ? juce::Colour(0xff13161f) : juce::Colour(0xff181c27));
            g.fillRect(gridX, y, gridW, rowHeight);

            g.setColour(pc == 0 ? juce::Colour(0xff2e3547) : juce::Colour(0xff1f2433));
            g.drawHorizontalLine(static_cast<int>(y + rowHeight), gridX, w);

            // Клавиша пианино слева
            g.setColour(isBlack ? juce::Colour(0xff1f2430) : juce::Colour(0xffd8dee9));
            g.fillRect(0.0f, y, keyWidth - 1.0f, rowHeight - 0.5f);

            if (pc == 0)
            {
                g.setColour(juce::Colour(0xff111319));
                g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                g.drawText("C" + juce::String((midi / 12) - 1),
                           4, static_cast<int>(y), static_cast<int>(keyWidth - 8), static_cast<int>(rowHeight),
                           juce::Justification::centredRight);
            }
        }

        // 2. Вертикальная сетка и верхняя линейка тактов
        g.setColour(juce::Colour(0xff1a1e2a));
        g.fillRect(0.0f, 0.0f, w, rulerHeight);
        g.setColour(juce::Colour(0xff2a3040));
        g.drawHorizontalLine(static_cast<int>(rulerHeight), 0.0f, w);
        g.drawVerticalLine(static_cast<int>(keyWidth), 0.0f, h);

        const double visibleBeats = static_cast<double>(gridW) / pixelsPerBeat;
        const double subStep = (gridStepPpq > 0.0) ? gridStepPpq : 0.5;
        const double firstStep = std::floor(viewStartPpq / subStep) * subStep;
        const double endPpq = viewStartPpq + visibleBeats + subStep;

        for (double p = firstStep; p <= endPpq; p += subStep)
        {
            if (p < 0.0) continue;
            const float x = ppqToX(p);
            if (x < gridX || x > w) continue;

            const double beatFrac = std::abs(p - std::round(p));
            const int beatInt = static_cast<int>(std::round(p));
            const bool isBeat = (beatFrac < 0.001);
            const bool isBar  = isBeat && (beatInt % 4 == 0);

            if (isBar)
            {
                g.setColour(juce::Colour(0xff374157));
                g.drawVerticalLine(static_cast<int>(x), 0.0f, h);

                g.setColour(juce::Colour(0xff94a3b8));
                g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
                g.drawText(juce::String((beatInt / 4) + 1),
                           static_cast<int>(x + 4), 2, 34, static_cast<int>(rulerHeight - 4),
                           juce::Justification::centredLeft);
            }
            else if (isBeat)
            {
                g.setColour(juce::Colour(0xff262c3d));
                g.drawVerticalLine(static_cast<int>(x), gridY, h);
            }
            else
            {
                g.setColour(juce::Colour(0xff1c202e));
                g.drawVerticalLine(static_cast<int>(x), gridY, h);
            }
        }

        // 3. Отрисовка MIDI-нот (с обрезкой по области сетки)
        {
            juce::Graphics::ScopedSaveState clipState(g);
            g.reduceClipRegion(static_cast<int>(gridX), static_cast<int>(gridY),
                               static_cast<int>(gridW), static_cast<int>(gridH));

            const auto notes = track.getNotesCopy();
            for (int i = 0; i < static_cast<int>(notes.size()); ++i)
                drawSingleNote(g, notes[static_cast<size_t>(i)], i == selectedIndex, false);

            if (hasLivePreview)
                drawSingleNote(g, livePreview, false, true);

            // Живая линия вокала поверх нот
            drawVocalTrace(g);

            // Плейхед из FL Studio
            const float playX = ppqToX(playheadPpq);
            if (playX >= gridX && playX <= w)
            {
                g.setColour(isPlaying ? juce::Colour(0xff34d399) : juce::Colour(0xff64748b));
                g.drawLine(playX, gridY, playX, h, 1.8f);
            }
        }

        // Рамка
        g.setColour(juce::Colour(0xff292f3f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        if (e.position.x < keyWidth || e.position.y < rulerHeight)
        {
            setMouseCursor(juce::MouseCursor::NormalCursor);
            return;
        }
        bool onResizeEdge = false;
        const int hit = hitTestNote(e.position, onResizeEdge);
        setMouseCursor((hit >= 0 && onResizeEdge)
            ? juce::MouseCursor::LeftRightResizeCursor
            : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();

        // Перетаскивание верхней линейки прокручивает время
        if (e.position.y < rulerHeight)
        {
            dragMode = DragMode::PanRuler;
            dragStartX = e.position.x;
            dragStartViewPpq = viewStartPpq;
            return;
        }

        if (e.position.x < keyWidth)
            return;

        bool onResizeEdge = false;
        const int hit = hitTestNote(e.position, onResizeEdge);

        // Правый клик по ноте — мгновенное удаление (как в FL Studio)
        if (e.mods.isRightButtonDown())
        {
            if (hit >= 0)
            {
                track.removeNote(hit);
                if (selectedIndex == hit) selectedIndex = -1;
                else if (selectedIndex > hit) --selectedIndex;
                repaint();
            }
            return;
        }

        if (hit >= 0)
        {
            selectedIndex = hit;
            const auto notes = track.getNotesCopy();
            dragOrigNote = notes[static_cast<size_t>(hit)];
            dragStartPpq = xToPpq(e.position.x);
            dragMode = onResizeEdge ? DragMode::ResizeNote : DragMode::MoveNote;
        }
        else
        {
            // Создание новой ноты в точке клика
            const double rawPpq = std::max(0.0, xToPpq(e.position.x));
            const double snappedStart = (gridStepPpq > 0.0)
                ? std::floor(rawPpq / gridStepPpq) * gridStepPpq
                : rawPpq;
            const int pitch = juce::jlimit(minMidi, maxMidi, yToMidi(e.position.y));
            const double defLen = (gridStepPpq > 0.0) ? gridStepPpq : 0.5;

            EditorMidiNote n { snappedStart, defLen, pitch };
            selectedIndex = track.addNote(n);
            dragOrigNote = n;
            dragStartPpq = rawPpq;
            dragMode = DragMode::MoveNote;
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragMode == DragMode::PanRuler)
        {
            const double deltaBeats = static_cast<double>(dragStartX - e.position.x) / pixelsPerBeat;
            viewStartPpq = std::max(0.0, dragStartViewPpq + deltaBeats);
            repaint();
            return;
        }

        if (selectedIndex < 0)
            return;

        if (dragMode == DragMode::MoveNote)
        {
            const double curPpq = xToPpq(e.position.x);
            const double rawStart = std::max(0.0, dragOrigNote.startPpq + (curPpq - dragStartPpq));
            const double newStart = (gridStepPpq > 0.0)
                ? std::max(0.0, std::round(rawStart / gridStepPpq) * gridStepPpq)
                : rawStart;
            const int newPitch = juce::jlimit(minMidi, maxMidi, yToMidi(e.position.y));

            EditorMidiNote updated = dragOrigNote;
            updated.startPpq = newStart;
            updated.midiNote = newPitch;
            track.updateNote(selectedIndex, updated);
            repaint();
        }
        else if (dragMode == DragMode::ResizeNote)
        {
            const double curPpq = xToPpq(e.position.x);
            const double minLen = (gridStepPpq > 0.0) ? gridStepPpq : 0.125;
            double rawLen = curPpq - dragOrigNote.startPpq;
            if (gridStepPpq > 0.0)
                rawLen = std::round(rawLen / gridStepPpq) * gridStepPpq;

            EditorMidiNote updated = dragOrigNote;
            updated.lengthPpq = std::max(minLen, rawLen);
            track.updateNote(selectedIndex, updated);
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragMode = DragMode::None;
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCtrlDown() || e.mods.isCommandDown())
        {
            zoomHorizontal(wheel.deltaY > 0.0f ? 1.18 : 0.85);
        }
        else if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
        {
            const double delta = (std::abs(wheel.deltaX) > 0.001f) ? -wheel.deltaX : -wheel.deltaY;
            viewStartPpq = std::max(0.0, viewStartPpq + delta * 4.0);
            repaint();
        }
        else
        {
            const int step = (wheel.deltaY > 0.0f) ? 2 : -2;
            topVisibleMidi = juce::jlimit(minMidi + 12, maxMidi, topVisibleMidi + step);
            repaint();
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && selectedIndex >= 0)
        {
            track.removeNote(selectedIndex);
            selectedIndex = -1;
            repaint();
            return true;
        }
        return false;
    }

private:
    enum class DragMode { None, MoveNote, ResizeNote, PanRuler };

    struct TracePoint
    {
        double ppq = -1.0;
        float origMidi = 0.0f;
        float tunedMidi = 0.0f;
    };

    float ppqToX(double ppq) const
    {
        return keyWidth + static_cast<float>((ppq - viewStartPpq) * pixelsPerBeat);
    }

    double xToPpq(float x) const
    {
        return viewStartPpq + static_cast<double>(x - keyWidth) / pixelsPerBeat;
    }

    float midiToTopY(int midi) const
    {
        return rulerHeight + static_cast<float>(topVisibleMidi - midi) * rowHeight;
    }

    float midiFloatToCenterY(float midi) const
    {
        return rulerHeight + (static_cast<float>(topVisibleMidi) - midi + 0.5f) * rowHeight;
    }

    int yToMidi(float y) const
    {
        const int rowIndex = static_cast<int>(std::floor((y - rulerHeight) / rowHeight));
        return topVisibleMidi - rowIndex;
    }

    static juce::String noteName(int midi)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String(names[((midi % 12) + 12) % 12]) + juce::String((midi / 12) - 1);
    }

    int hitTestNote(juce::Point<float> pt, bool& isResizeEdge) const
    {
        isResizeEdge = false;
        const auto notes = track.getNotesCopy();
        for (int i = static_cast<int>(notes.size()) - 1; i >= 0; --i)
        {
            const auto& n = notes[static_cast<size_t>(i)];
            const float x1 = ppqToX(n.startPpq);
            const float x2 = std::max(x1 + 8.0f, ppqToX(n.startPpq + n.lengthPpq));
            const float y1 = midiToTopY(n.midiNote);
            const float y2 = y1 + rowHeight;

            if (pt.x >= x1 && pt.x <= x2 && pt.y >= y1 && pt.y <= y2)
            {
                isResizeEdge = (pt.x >= x2 - 7.0f) && ((x2 - x1) >= 14.0f);
                return i;
            }
        }
        return -1;
    }

    void drawSingleNote(juce::Graphics& g, const EditorMidiNote& n, bool selected, bool isRecording) const
    {
        const float x1 = ppqToX(n.startPpq);
        const float w  = std::max(6.0f, static_cast<float>(n.lengthPpq * pixelsPerBeat));
        const float y1 = midiToTopY(n.midiNote) + 1.0f;
        const float h  = rowHeight - 2.0f;

        if (x1 + w < keyWidth || x1 > static_cast<float>(getWidth()))
            return;

        auto rect = juce::Rectangle<float>(x1, y1, w, h);

        const juce::Colour fill = isRecording
            ? juce::Colour(0xffef4444).withAlpha(0.85f)
            : (selected ? juce::Colour(0xffc084fc) : juce::Colour(0xff38bdf8).withAlpha(0.82f));

        g.setColour(fill);
        g.fillRoundedRectangle(rect, 3.5f);

        g.setColour(selected ? juce::Colours::white : fill.brighter(0.35f));
        g.drawRoundedRectangle(rect, 3.5f, selected ? 1.4f : 0.9f);

        if (w >= 26.0f)
        {
            g.setColour(juce::Colour(0xff0f172a));
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText(noteName(n.midiNote),
                       rect.reduced(3.0f, 0.0f).toNearestInt(),
                       juce::Justification::centredLeft, false);
        }
    }

    void drawVocalTrace(juce::Graphics& g) const
    {
        juce::Path tunedPath;
        bool started = false;
        double prevPpq = -1.0;

        for (int i = 0; i < traceSize; ++i)
        {
            const auto& pt = traceBuf[static_cast<size_t>((traceHead + i) % traceSize)];
            if (pt.ppq < 0.0 || pt.tunedMidi < 24.0f || (prevPpq >= 0.0 && (pt.ppq < prevPpq || pt.ppq - prevPpq > 0.35)))
            {
                started = false;
                prevPpq = pt.ppq;
                continue;
            }
            const float x = ppqToX(pt.ppq);
            const float y = midiFloatToCenterY(pt.tunedMidi);
            if (!started) { tunedPath.startNewSubPath(x, y); started = true; }
            else          { tunedPath.lineTo(x, y); }
            prevPpq = pt.ppq;
        }

        g.setColour(juce::Colour(0xffc084fc).withAlpha(0.9f));
        g.strokePath(tunedPath, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    MidiNoteTrack& track;

    static constexpr float keyWidth    = 46.0f;
    static constexpr float rulerHeight = 22.0f;
    static constexpr float rowHeight   = 14.0f;
    static constexpr int   minMidi     = 36; // C2
    static constexpr int   maxMidi     = 88; // E6

    double viewStartPpq  = 0.0;
    double pixelsPerBeat = 44.0;
    double gridStepPpq   = 0.5; // 1/8 по умолчанию
    int    topVisibleMidi = 74; // D5 сверху — удобно для вокала
    bool   followPlayhead = true;

    double playheadPpq = 0.0;
    bool   isPlaying   = false;

    int            selectedIndex    = -1;
    DragMode       dragMode         = DragMode::None;
    EditorMidiNote dragOrigNote     {};
    double         dragStartPpq     = 0.0;
    float          dragStartX       = 0.0;
    double         dragStartViewPpq = 0.0;

    bool           hasLivePreview = false;
    EditorMidiNote livePreview    {};

    static constexpr int traceSize = 240;
    std::array<TracePoint, traceSize> traceBuf {};
    int traceHead = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiRollComponent)
};
