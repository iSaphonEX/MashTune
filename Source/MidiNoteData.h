#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <algorithm>
#include <cmath>

struct EditorMidiNote
{
    double startPpq  = 0.0;
    double lengthPpq = 0.5;
    int    midiNote  = 60;
};

class MidiNoteTrack
{
public:
    // Вызывается в аудио-потоке без блокировок (TryLock)
    int getNoteAtPpq(double ppq) const
    {
        const juce::SpinLock::ScopedTryLockType sl(lock);
        if (!sl.isLocked())
            return lastQueriedNote;

        int found = -1;
        for (const auto& n : notes)
        {
            if (ppq >= n.startPpq && ppq < n.startPpq + n.lengthPpq)
                found = n.midiNote;
        }
        lastQueriedNote = found;
        return found;
    }

    std::vector<EditorMidiNote> getNotesCopy() const
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        return notes;
    }

    int addNote(const EditorMidiNote& newNote)
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        notes.push_back(newNote);
        return static_cast<int>(notes.size()) - 1;
    }

    void addNoteReplacingOverlap(const EditorMidiNote& newNote)
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        const double newEnd = newNote.startPpq + newNote.lengthPpq;

        notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const EditorMidiNote& existing) {
            const double exEnd = existing.startPpq + existing.lengthPpq;
            return (existing.startPpq < newEnd - 0.02) && (exEnd > newNote.startPpq + 0.02);
        }), notes.end());

        notes.push_back(newNote);
    }

    void updateNote(int index, const EditorMidiNote& updated)
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        if (index >= 0 && index < static_cast<int>(notes.size()))
            notes[static_cast<size_t>(index)] = updated;
    }

    void removeNote(int index)
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        if (index >= 0 && index < static_cast<int>(notes.size()))
            notes.erase(notes.begin() + index);
    }

    void clear()
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        notes.clear();
        lastQueriedNote = -1;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        const juce::SpinLock::ScopedLockType sl(lock);
        auto root = std::make_unique<juce::XmlElement>("EditorNotes");
        for (const auto& n : notes)
        {
            auto* el = root->createNewChildElement("Note");
            el->setAttribute("start",  n.startPpq);
            el->setAttribute("length", n.lengthPpq);
            el->setAttribute("pitch",  n.midiNote);
        }
        return root;
    }

    void fromXml(const juce::XmlElement& xml)
    {
        std::vector<EditorMidiNote> loaded;
        for (const auto* el : xml.getChildIterator())
        {
            if (el->hasTagName("Note"))
            {
                EditorMidiNote n;
                n.startPpq  = std::max(0.0, el->getDoubleAttribute("start", 0.0));
                n.lengthPpq = std::max(0.0625, el->getDoubleAttribute("length", 0.5));
                n.midiNote  = juce::jlimit(24, 96, el->getIntAttribute("pitch", 60));
                loaded.push_back(n);
            }
        }
        const juce::SpinLock::ScopedLockType sl(lock);
        notes = std::move(loaded);
    }

private:
    mutable juce::SpinLock lock;
    std::vector<EditorMidiNote> notes;
    mutable int lastQueriedNote = -1;
};
