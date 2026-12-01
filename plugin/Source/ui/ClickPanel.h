#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Songs in the library that have stems (separations), for the Click e guias and Exportar VS pickers. */
std::vector<HistoryPicker::Item> librarySongs (const HistoryStore&);
/** The stem a song-level job is sent with (Drums when there is one: the engine finds the siblings). */
juce::File preferredStem (const HistoryEntry&);
/** { label: path } of a song's stems, for the engine. */
juce::var stemsOf (const HistoryEntry&);
/** The newest Click e guias run of a song, if any. */
const HistoryEntry* clickEntryOf (const HistoryStore&, const juce::String& songId);

/** Tool: click on the song's real beat grid + spoken section cues. */
class ClickPanel : public juce::Component
{
public:
    ClickPanel (juce::var& settings, HistoryStore& history);

    /** The library song the file belongs to ("" for a file from outside the library). */
    std::function<void (const juce::File&, const juce::var&, const juce::String& songId)> onProcess;

    static constexpr int preferredHeight = 470;

    /** Preselects a file (a stem of a library song, or any audio file). */
    void setFile (const juce::File&);
    /** The engine options for `song` with the choices currently on the page (remembered settings). */
    juce::var buildOptions (const HistoryEntry* song) const;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void save (const juce::Identifier& key, const juce::var& value);
    void updateState();
    void chooseRecordings();

    juce::var& settings;
    HistoryStore& history;

    DropZone drop { "Arraste um stem da música (ou a música inteira) aqui\nou clique para escolher"_u };
    HistoryPicker picker;
    juce::Label countLabel, clickLabel, pulseLabel, voiceLabel, recordingsInfo;
    juce::ComboBox countIn, pulse, voice;
    juce::ToggleButton speakCount { "Falar a contagem (um, dois, três, quatro)"_u },
        accent { "Acentuar o 1 do compasso" }, subdivide { "Colcheias entre os tempos" };
    juce::TextButton recordingsButton { "Gravações próprias…"_u }, clearRecordings { "x" };
    juce::TextButton process { "Gerar click e guias" };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClickPanel)
};

} // namespace sonidus
