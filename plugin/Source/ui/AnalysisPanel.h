#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"
#include "../Session.h"
#include "../SongAnalysis.h"

namespace sonidus
{

/** Tool: BPM, beat grid, time signature, key and chords of a song (engine jobs "analyze" / "chords"),
    with the results shown right here: tempo, key and the chord chart. */
class AnalysisPanel : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    AnalysisPanel (juce::var& settings, HistoryStore& history, Session& session);
    ~AnalysisPanel() override;

    /** (job type, input, options) */
    std::function<void (const juce::String&, const juce::File&, const juce::var&)> onProcess;
    std::function<void (const juce::String& entryId)> onOpenStudio;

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
    /** Bar-by-bar chord chart ("| D7M . . . | Am7 . . . |") as wide as `columns` characters allow. */
    static juce::String formatChart (const SongAnalysis&, int columns);

    juce::var& settings;
    HistoryStore& history;
    Session& session;

    DropZone drop { "Arraste a música (ou um stem dela) aqui\nou clique para escolher"_u };
    HistoryPicker picker;
    juce::ToggleButton withChords { "Descobrir os acordes" },
        simplify { "Simplificar acordes (só maiores e menores)"_u },
        autoAfterSeparation { "Analisar automaticamente cada música separada"_u };
    juce::TextButton process { "Analisar" }, openStudio { "Abrir no Estúdio"_u }, openChart { "Abrir cifra (.txt)" },
        revealButton { "Mostrar arquivos" };
    juce::TextEditor chart;

    juce::String pickedEntryId; // input chosen from the library: its stems go along
    SongAnalysis result;
    juce::String status;
    juce::Colour statusColour;
    juce::Rectangle<int> resultArea, tilesArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AnalysisPanel)
};

} // namespace sonidus
