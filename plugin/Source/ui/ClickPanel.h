#pragma once

#include "DropZone.h"
#include "I18n.h"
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

    DropZone drop { tr ("Drag a stem of the song (or the whole song) here\nor click to choose") };
    HistoryPicker picker;
    juce::Label countLabel, clickLabel, pulseLabel, voiceLabel, recordingsInfo;
    juce::ComboBox countIn, pulse, voice;
    juce::ToggleButton speakCount { tr ("Speak the count-in (one, two, three, four)") },
        accent { tr ("Accent beat 1 of the bar") }, subdivide { tr ("Eighth notes between the beats") };
    juce::TextButton recordingsButton { tr ("Own recordings…") }, clearRecordings { "x" };
    juce::TextButton process { tr ("Generate click and guides") };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClickPanel)
};

} // namespace sonidus
