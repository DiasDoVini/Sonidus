#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "History.h"
#include "LiveBridge.h"
#include "SongAnalysis.h"
#include "StemPlayer.h"
#include "SonidusLookAndFeel.h"
#include "SectionLane.h"
#include "LaneFxEditor.h"
#include <set>

namespace sonidus
{

class ChordLane;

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
    /** A song is open, or one is being re-rendered (Click e guias) and comes back by itself. */
    bool hasContent() const { return openId.isNotEmpty() || awaitingRender.isNotEmpty(); }
    /** A Click e guias job is about to rewrite this song's Click/Guia: release them, reopen when it is done. */
    void prepareForRender (const juce::String& entryId);

    /** Asked to transcribe a drum stem (the editor starts the job). */
    std::function<void (const juce::File&)> onConvertDrums;
    /** Asked to transcribe a pitched stem; instrument is "keys", "bass", "guitar", "other" or "vocals". */
    std::function<void (const juce::File&, const juce::String& instrument)> onConvertNotes;
    /** Asked to find the BPM, key and chords of the open song (the editor starts the job). */
    std::function<void (const HistoryEntry&)> onAnalyze;
    /** BPM / key / chords of the open song, if it was analysed. */
    const SongAnalysis& getAnalysis() const { return analysis; }
    /** Shows "Analisando…" in the chord lane while a job for the open song runs. */
    void setAnalysisPending (bool);
    double getPlayPosition() const { return player.getPosition(); }
    /** Asked to re-render Click and Guia after the sections were edited (a "click" job with these options). */
    std::function<void (const juce::File& input, const juce::var& options)> onRenderGuides;
    /** Starts an engine job (lane FX: registers a rendered file as a derived track). */
    std::function<void (const juce::String& type, const juce::File& input, const juce::var& options)> onSubmit;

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
        juce::String midiKind; // "drums" (one row per piece) | "keys" | "bass" | "guitar" | "other" | "vocals" (piano roll)
        juce::Colour colour;
        int playerIndex = -1;
        std::unique_ptr<juce::AudioThumbnail> thumbnail;
        struct Note { double time, end; int pitch, velocity; };
        std::vector<Note> notes;
        std::vector<int> pitches; // distinct, high to low (drums: one row each)
        bool isPitched() const { return isMidi && midiKind != "drums"; }
        bool mute = false, solo = false;
        float gain = 1.0f;
        juce::String instrument; // MIDI: instruments::Patch id the lane plays with
    };

    double timeToX (double t) const { return (t - viewStart) * pixelsPerSecond; }
    double xToTime (double x) const { return viewStart + x / pixelsPerSecond; }
    void seek (double seconds);
    void zoomAround (double factor, double anchorTime);
    void scrollBy (double seconds);
    void setTrackMute (int index, bool);
    void setTrackSolo (int index, bool);
    void setTrackGain (int index, float);
    void setTrackInstrument (int index, const juce::String& patchId);
    /** Built-in synth instead of the GM SoundFont (no bank installed). */
    bool midiUsesFallbackSynth() const { return midiFallback; }
    void sendToLive (int index);
    /** Opens (or closes, if already open for it) the effect editor of an audio lane. */
    void toggleFx (int index);
    bool hasFx (int index) const;
    void notify (const juce::String& message, bool isError = false);
    /** Standalone: which device the preview plays on (shown under the title). */
    void setOutputInfo (const juce::String& info) { outputInfo = info; repaint(); }
    void sendAllToLive();
    /** This song's audio lanes (not muted) as one row of Live's Session view: the repertoire / set list. */
    void sendToSession();

    // Lane selection and the lane menu (the editor fills both from the action registry).
    int getNumTracks() const { return (int) tracks.size(); }
    const Track* getTrack (int index) const { return juce::isPositiveAndBelow (index, (int) tracks.size()) ? tracks[(size_t) index].get() : nullptr; }
    int getSelectedTrack() const { return selectedTrack; }
    void selectTrack (int index);
    std::function<void()> onSelectionChanged;
    /** The lane's "more" button (or a right-click on its header) asks for its actions. */
    std::function<void (int trackIndex, juce::Component* anchor)> onLaneMenu;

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
    double visibleSeconds() const;
    void reloadAnalysis();
    juce::String librarySignature (const juce::String& entryId) const;
    void renderGuides();

    StemPlayer& player;
    HistoryStore& history;
    juce::SharedResourcePointer<LiveBridge> live;

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 64 };

    juce::String openId, title, subtitle;
    juce::File songFolder; // where per-song lane choices are kept
    bool midiFallback = false;
    std::vector<std::unique_ptr<Track>> tracks;
    double length = 0.0, viewStart = 0.0, pixelsPerSecond = 20.0;
    bool fitPending = true;
    int selectedTrack = -1;

    juce::TextButton playButton, stopButton, zoomInButton { "+" }, zoomOutButton { "-" }, fitButton { "Ajustar" },
        allToLiveButton { "Todas para o Live" }, sessionButton { "Para o Session" };
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<ChordLane> chordLane;
    SongAnalysis analysis;
    juce::String baseSubtitle;
    juce::Viewport viewport;
    juce::Component stack;
    juce::OwnedArray<TrackRow> rows;
    std::unique_ptr<Playhead> playhead;
    juce::SharedResourcePointer<LaneFxStore> fxStore;
    std::unique_ptr<LaneFxEditor> fxEditor;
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
