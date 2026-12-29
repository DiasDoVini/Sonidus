#pragma once

#include "ClickPanel.h"
#include "I18n.h"
#include "LiveBridge.h"
#include "Session.h"
#include <set>

namespace sonidus
{

/** Tool: the song's stems + click + guide as a ready-to-play VS (folder of WAVs, L/R file, playback-app
    package and/or tracks and locators in Ableton Live). */
class ExportPanel : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    /** With the "Ableton Live" target, a finished export of `session` is sent to Live (tracks, tempo, locators). */
    ExportPanel (juce::var& settings, HistoryStore& history, Session& session);
    ~ExportPanel() override;

    std::function<void (const juce::File&, const juce::var&)> onProcess;

    static constexpr int preferredHeight = 510;

    /** Progress of the "Ableton Live" target (shown next to the Exportar button). */
    void showStatus (const juce::String& text, bool isError = false);

    /** Selects the library song this file belongs to (a stem, a lane or the original mix). */
    void setSongFile (const juce::File&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct TrackRow : public juce::Component
    {
        TrackRow (ExportPanel&, const juce::String& label, const juce::String& display);
        void resized() override;
        void paint (juce::Graphics&) override;
        void store();

        ExportPanel& owner;
        juce::String label;
        juce::Label name, gainValue;
        juce::ComboBox mode;
        juce::Slider gain { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void sendToLive (const JobState&);
    void setSong (const juce::String& entryId);
    void rebuildTracks();
    void save (const juce::Identifier& key, const juce::var& value);
    juce::var trackSettings (const juce::String& label) const;
    void updateState();
    void chooseFolder();
    juce::File destination() const;

    juce::var& settings;
    HistoryStore& history;
    Session& session;
    juce::SharedResourcePointer<LiveBridge> live;
    std::set<juce::String> runningExports; // exports with the Live target, seen while running
    juce::String songId;

    HistoryPicker picker;
    juce::Label songInfo, tracksLabel, formatsLabel, optionsLabel, destLabel, destInfo, countLabel, rateLabel, sideLabel;
    juce::Viewport trackView;
    juce::Component trackList;
    juce::OwnedArray<TrackRow> rows;
    juce::ToggleButton folderTarget { tr ("WAV folder (one track per file)") },
        lrTarget { tr ("L/R file (click and guide on one side, band on the other)") },
        playbackTarget { tr ("Playback app package (48 kHz)") },
        liveTarget { tr ("Ableton Live (tracks, tempo and markers)") };
    juce::ComboBox countIn, rate, side;
    juce::TextButton destButton { tr ("Choose…") }, destReset { "x" }, process { tr ("Export") };
    juce::Label status;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportPanel)
};

} // namespace sonidus
