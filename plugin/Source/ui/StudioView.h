#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "History.h"
#include "LiveBridge.h"
#include "StemPlayer.h"
#include "SonidusLookAndFeel.h"
#include "SectionLane.h"
#include <set>

namespace sonidus
{

/** DAW-style view of one job: a horizontal lane per stem / MIDI file, synced playback, mute/solo/volume,
    drag-out and "create this track in Live". */
class StudioView : public juce::Component,
                   private juce::Timer,
                   private juce::ChangeListener,
                   private juce::ScrollBar::Listener
{
public:
    StudioView (StemPlayer&, HistoryStore&);
    ~StudioView() override;

    /** Shows an entry; a derived entry (Drums -> MIDI of a separation) opens its parent, so the whole song is there. */
    void open (const juce::String& entryId);
    void close();
    juce::String getOpenId() const { return openId; }
    /** A Click e guias job is about to rewrite this song's Click/Guia: release them, reopen when it is done. */
    void prepareForRender (const juce::String& entryId);

    /** Asked to transcribe a drum stem (the editor starts the job). */
    std::function<void (const juce::File&)> onConvertDrums;
    /** Asked to transcribe a pitched stem; instrument is "keys" or "bass". */
    std::function<void (const juce::File&, const juce::String& instrument)> onConvertNotes;
    /** Asked to re-render Click and Guia after the sections were edited (a "click" job with these options). */
    std::function<void (const juce::File& input, const juce::var& options)> onRenderGuides;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // Shared with the lanes.
    struct Track
    {
        juce::String name;
        juce::File file;
        bool isMidi = false, derived = false;
        juce::String midiKind; // "drums" (one row per piece) | "keys" | "bass" (piano roll)
        juce::Colour colour;
        int playerIndex = -1;
        std::unique_ptr<juce::AudioThumbnail> thumbnail;
        struct Note { double time, end; int pitch, velocity; };
        std::vector<Note> notes;
        std::vector<int> pitches; // distinct, high to low (drums: one row each)
        bool isPitched() const { return isMidi && midiKind != "drums"; }
        bool mute = false, solo = false;
        float gain = 1.0f;
    };

    double timeToX (double t) const { return (t - viewStart) * pixelsPerSecond; }
    double xToTime (double x) const { return viewStart + x / pixelsPerSecond; }
    void seek (double seconds);
    void zoomAround (double factor, double anchorTime);
    void scrollBy (double seconds);
    void setTrackMute (int index, bool);
    void setTrackSolo (int index, bool);
    void setTrackGain (int index, float);
    void sendToLive (int index);
    void notify (const juce::String& message, bool isError = false);
    /** Standalone: which device the preview plays on (shown under the title). */
    void setOutputInfo (const juce::String& info) { outputInfo = info; repaint(); }

    static constexpr int headerWidth = 270;
    static constexpr int rulerHeight = 26;

private:
    class Ruler;
    class TrackRow;
    class Playhead;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void rebuildRows();
    void updateScrollBar();
    void togglePlay();
    void sendAllToLive();
    double visibleSeconds() const;
    juce::String librarySignature (const juce::String& entryId) const;
    void renderGuides();

    StemPlayer& player;
    HistoryStore& history;
    juce::SharedResourcePointer<LiveBridge> live;

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 64 };

    juce::String openId, title, subtitle;
    std::vector<std::unique_ptr<Track>> tracks;
    double length = 0.0, viewStart = 0.0, pixelsPerSecond = 20.0;
    bool fitPending = true;

    juce::TextButton playButton, stopButton, zoomInButton { "+" }, zoomOutButton { "-" }, fitButton { "Ajustar" },
        allToLiveButton { "Todas para o Live" };
    std::unique_ptr<Ruler> ruler;
    juce::Viewport viewport;
    juce::Component stack;
    juce::OwnedArray<TrackRow> rows;
    std::unique_ptr<Playhead> playhead;
    juce::ScrollBar hScroll { false };
    GuideGrid guideGrid;
    bool hasGrid = false;
    std::unique_ptr<SectionLane> sectionLane;
    juce::String openSignature, awaitingRender; // re-rendering Click/Guia: reopen this entry when it is done
    juce::uint32 awaitingSince = 0;

    juce::Rectangle<int> titleArea, timeArea, livePillArea;
    juce::String outputInfo;
    juce::String toast;
    bool toastIsError = false;
    juce::uint32 toastUntil = 0;
    LiveBridge::Status lastLiveStatus = LiveBridge::Status::unknown;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StudioView)
};

} // namespace sonidus
