#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include "Utf8.h"
#include <optional>

namespace sonidus
{

/** Talks to the "Sonidus" Remote Script running inside Ableton Live (ableton/Sonidus), which can do
    what a VST3 can't: create tracks and put clips on them. Plain JSON lines over TCP on localhost.

    Shared by every editor in the process. Callbacks arrive on the message thread.
*/
class LiveBridge : private juce::Thread
{
public:
    static constexpr int port = 47822;

    enum class Status { unknown, connected, unavailable };
    using Callback = std::function<void (bool ok, const juce::String& message)>;

    LiveBridge();
    ~LiveBridge() override;

    Status getStatus() const { return status.load(); }
    juce::String getLiveVersion() const;

    /** New audio track at the end of the set, clip at bar 1 of the Arrangement, warping off. */
    void importAudio (const juce::String& trackName, const juce::File& file, Callback done, bool muted = false);

    /** Song tempo, time signature and a named locator per section (`locators`: [{ "beat", "name" }]). */
    void setSong (double tempo, int signature, const juce::var& locators, Callback done);

    /** Puts a song on one row of the Session view (a set list for live / rehearsal): every stem goes to the audio
        track with its name (created when missing) and the row is named after the song, with its tempo and meter.
        `stems`: [{ "name", "path", "color" }]. Sending the same song again replaces its row. */
    void sessionSong (const juce::String& songName, double tempo, int signature, const juce::var& stems, Callback done);

    /** New MIDI track, notes read from the .mid file (its ticks become beats), with an instrument for `kind`:
        "drums" (a Drum Rack kit), "keys" (a piano) or "bass". For keys the sustain pedal (CC64) is baked into the
        note lengths, since clips created through the Live API only carry notes. */
    void importMidi (const juce::String& trackName, const juce::File& midiFile, const juce::String& kind, Callback done);

private:
    struct Request
    {
        juce::var message;
        Callback done;
    };

    void run() override;
    std::optional<juce::var> send (const juce::var& message, int timeoutMs);
    void enqueue (juce::var message, Callback done);

    std::atomic<Status> status { Status::unknown };
    juce::CriticalSection lock;
    std::vector<Request> queue;
    juce::String liveVersion;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveBridge)
};

} // namespace sonidus
