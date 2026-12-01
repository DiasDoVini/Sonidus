#pragma once

#include "EngineClient.h"
#include "Batch.h"

namespace sonidus
{

/** The jobs started from one plugin instance. Submits them to the engine and polls their progress.

    Jobs are kept in the plugin state, so the outputs of earlier runs are still there (and draggable)
    when the Live set is reopened.
*/
class Session : private juce::Thread
{
public:
    Session();
    ~Session() override;

    void submit (const juce::String& type, const juce::File& input, const juce::var& options);
    void cancel (const juce::String& localId);
    void remove (const juce::String& localId);
    void clearFinished();

    std::vector<JobState> snapshot() const;
    /** Bumped on every change, so the UI can skip rebuilding when nothing moved. */
    int getVersion() const { return version.load(); }

    juce::var toVar() const;
    void restore (const juce::var& v);

    EngineManager& getEngine() { return *engine; }

    //==============================================================================
    // Processing queue (Batch.h, Batch.cpp): songs go through their chain one job at a time, in list order.
    // Each step is submitted only when the previous ones finished, on their outputs. It lives here (not in the
    // engine) so it keeps going while the editor window is closed and survives an engine restart: a step the
    // engine lost is submitted again.
    void enqueue (const juce::Array<juce::File>& songs, const std::vector<ChainStep>& chain);
    void cancelSong (const juce::String& songId); // empty = the whole queue
    void retrySong (const juce::String& songId);
    void removeSong (const juce::String& songId);
    void moveSong (const juce::String& songId, int delta);
    void clearFinishedSongs();
    std::vector<BatchSong> batchSnapshot() const;
    SpeedTable getSpeeds() const;
    juce::var batchToVar() const;
    void restoreBatch (const juce::var&);

private:
    void run() override;
    void changed() { ++version; }
    void advanceBatch();

    juce::SharedResourcePointer<EngineManager> engine;
    mutable juce::CriticalSection lock;
    std::vector<JobState> jobs; // newest first
    std::atomic<int> version { 0 };
    int nextId = 1;
    std::vector<BatchSong> batch; // in processing order
    SpeedTable speeds;
    int nextSongId = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};

} // namespace sonidus
