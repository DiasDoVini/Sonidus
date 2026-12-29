#pragma once

#include "Actions.h"
#include "I18n.h"
#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"
#include "../SongAnalysis.h"

namespace sonidus
{

/** Tool: BPM, beat grid, time signature, key and chords of a song (engine jobs "analyze" / "chords"),
    with the results shown right here: tempo, key and the chord chart. */
class AnalysisPanel : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit AnalysisPanel (ActionHost&);
    ~AnalysisPanel() override;

    /** Preselects a song (a mix or one of a separation's stems), e.g. when opened from the Studio. */
    void setFile (const juce::File&);
    /** Starts the analysis of a library entry (a separation) with the settings last used here. */
    static void analyzeEntry (ActionHost&, const HistoryEntry&);

    /** Whether every finished separation should be analysed right away (setting shown in this panel). */
    static bool autoAnalyzeEnabled (const juce::var& settings) { return (bool) settings.getProperty ("analysisAuto", true); }
    /** Job type and options for analysing a library entry with the settings last used here. */
    static juce::String jobTypeFor (const juce::var& settings);
    static juce::var optionsFor (const juce::var& settings, const HistoryEntry&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void save (const juce::Identifier& key, const juce::var& value);
    void setInput (const juce::File& f, const juce::String& entryId);
    void reloadResult();
    void updateStatus();
    void updateChart();
    /** "Analyse each separated song automatically": a separation that finishes while the window is open
        gets its BPM, key and chords right away (separations finished before are left alone). */
    void autoAnalyzeSeparations();
    /** Bar-by-bar chord chart ("| D7M . . . | Am7 . . . |") as wide as `columns` characters allow. */
    static juce::String formatChart (const SongAnalysis&, int columns);

    ActionHost& host;
    juce::var& settings;
    HistoryStore& history;
    Session& session;

    DropZone drop { tr ("Drag the song (or one of its stems) here\nor click to choose") };
    HistoryPicker picker;
    juce::ToggleButton withChords { tr ("Find the chords") },
        simplify { tr ("Simplify chords (major and minor only)") },
        autoAfterSeparation { tr ("Analyse each separated song automatically") };
    juce::TextButton process { tr ("Analyse") }, openStudio { tr ("Open in Studio") }, openChart { tr ("Open chart (.txt)") },
        revealButton { tr ("Show files") };
    juce::TextEditor chart;

    std::set<juce::String> separationsSeen;
    bool separationsSeeded = false;
    juce::String pickedEntryId; // input chosen from the library: its stems go along
    SongAnalysis result;
    juce::String status;
    juce::Colour statusColour;
    juce::Rectangle<int> resultArea, tilesArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AnalysisPanel)
};

} // namespace sonidus
