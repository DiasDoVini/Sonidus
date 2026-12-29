#pragma once

#include "Session.h"
#include "I18n.h"
#include "LiveBridge.h"
#include "Widgets.h"

namespace sonidus
{

/** Status bar along the bottom of every page: the job running now (with progress), how many wait, the last
    result (click opens it), and the engine / Live connection. Clicking the bar opens the full queue. */
class QueueDock : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit QueueDock (Session&);

    std::function<void()> onOpenQueue;
    std::function<void (const juce::String& engineId, const juce::File& anyOutput)> onOpenResult;

    /** Number of jobs pending/queued/running (for the rail badge). */
    int getActiveCount() const { return activeCount; }
    std::function<void()> onActiveCountChanged;

    static constexpr int height = 40;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void refresh();

    Session& session;
    juce::SharedResourcePointer<LiveBridge> live;
    int lastVersion = -1, activeCount = 0, waitingCount = 0;
    bool hasCurrent = false, hasLastDone = false;
    JobState current, lastDone;
    Smoothed shownProgress;

    Chip lastChip;
    juce::TextButton queueButton { tr ("Queue") }, cancelSongButton;

    // The current job belongs to a song of the processing queue: show the song, its step and the queue's ETA.
    juce::String songTitle, songStep, queueEta;

    juce::String engineText, engineDetail;
    juce::Colour engineColour;
    LiveBridge::Status liveStatus = LiveBridge::Status::unknown;
    juce::Rectangle<int> enginePill, livePill, currentArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QueueDock)
};

} // namespace sonidus
