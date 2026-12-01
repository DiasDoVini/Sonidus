#pragma once

#include "EngineClient.h"
#include <juce_events/juce_events.h>
#include <set>

namespace sonidus
{

/** One finished job in the library (written by the engine to %LOCALAPPDATA%/Sonidus/history.json). */
struct HistoryEntry
{
    juce::String id, type, title, source, parent, message;
    double created = 0, finished = 0;
    juce::var options;
    std::vector<JobOutput> outputs;

    bool isDerived() const { return parent.isNotEmpty(); }
    /** Audio -> MIDI (drums, keys or bass): the source file is the reference audio for its MIDI. */
    bool isTranscription() const;
    /** MIDI -> sheet music: its "score" output is a .musicxml file. */
    bool isScore() const { return type == "midi2sheet"; }
    juce::String typeLabel() const;
    juce::File folder() const;
    const JobOutput* findOutput (const juce::String& name) const;
};

/** The library, shared by every editor in the process. Reads the engine's history file directly, so it
    is available instantly and works while the engine is stopped; deletions go through the engine,
    which is the only writer of that file. Message thread only. */
class HistoryStore : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    HistoryStore();
    ~HistoryStore() override;

    /** Newest first, without entries that are being deleted. */
    std::vector<const HistoryEntry*> getEntries() const;
    const HistoryEntry* find (const juce::String& id) const;
    /** Newest entry that has `file` among its outputs (results saved in older Live sets carry no library id). */
    const HistoryEntry* findByOutput (const juce::File& file) const;
    std::vector<const HistoryEntry*> childrenOf (const juce::String& id) const;

    /** Every audio output called `name` (e.g. "Drums"), newest first, with the entry it belongs to. */
    std::vector<std::pair<const HistoryEntry*, const JobOutput*>> findOutputs (const juce::String& name) const;

    void remove (const juce::String& id, bool deleteFiles);
    void reload();

    static juce::File getFile();
    /** Dev tools only: read the library from this file instead of the user's. */
    static inline juce::File fileOverride;

private:
    void timerCallback() override;

    std::vector<HistoryEntry> entries;
    std::set<juce::String> pendingDelete;
    juce::Time lastModified;
    juce::int64 lastSize = -1;
    juce::SharedResourcePointer<EngineManager> engine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HistoryStore)
};

} // namespace sonidus
