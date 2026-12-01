#pragma once

#include "EngineClient.h"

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

private:
    void run() override;
    void changed() { ++version; }

    juce::SharedResourcePointer<EngineManager> engine;
    mutable juce::CriticalSection lock;
    std::vector<JobState> jobs; // newest first
    std::atomic<int> version { 0 };
    int nextId = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};

} // namespace sonidus
