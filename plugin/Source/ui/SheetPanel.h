#pragma once

#include "DropZone.h"
#include "I18n.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

class ActionHost;

/** Tool: MIDI -> sheet music (MusicXML for MuseScore, Finale, Sibelius, Dorico). Also the helpers the Studio and
    the Library use for their "Partitura" actions. */
class SheetPanel : public juce::Component
{
public:
    SheetPanel (juce::var& settings, HistoryStore& history);

    std::function<void (const juce::File&, const juce::var&)> onProcess;

    static constexpr int preferredHeight = 446;

    /** Engine options with the settings last used here. `instrument`: "auto" | "piano" | "keys" | "bass" | "guitar" |
        "acoustic" | "vocals" | "drums". `parts`: more MIDI files for one score with every part (the band). */
    static juce::var optionsFor (const juce::var& settings, const juce::String& instrument,
                                 const juce::Array<juce::File>& parts = {});
    /** Where the engine writes the score of a single MIDI file... */
    static juce::File scoreFor (const juce::File& midi) { return midi.withFileExtension (".musicxml"); }
    /** ...and the band score that has `midi` as one of its parts ("Song - Partitura.musicxml"). */
    static juce::File bandScoreFor (const juce::File& midi);
    /** The other MIDI files of the same song ("Song - Drums.mid" next to "Song - Piano.mid"), newest per part. */
    static juce::Array<juce::File> songMidis (const juce::File& midi);
    /** Opens a .musicxml with the app Windows associates with it (MuseScore etc.). */
    static void openScore (const juce::File& score);
    /** One score with a staff per MIDI file (newest per part; a single file gets its own score). */
    static void submitScore (ActionHost&, juce::Array<juce::File> midis, const juce::String& instrument = "auto");
    /** Biblioteca "Partitura": the entry's MIDI files and those of its transcriptions. (SheetActions.cpp) */
    static void scoreOfEntry (ActionHost&, const juce::String& entryId);

    /** Preselects a MIDI file (opened from a lane in the Studio). */
    void setFile (const juce::File&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateState();
    void save (const juce::Identifier& key, const juce::var& value);
    juce::String instrumentId() const;

    juce::var& settings;

    DropZone drop { tr ("Drag a MIDI file (.mid) here\nor click to choose") };
    HistoryPicker picker;
    juce::Label titleLabel, instrumentLabel, rhythmLabel, meterLabel, bandHint;
    juce::TextEditor title;
    juce::ComboBox instrument, rhythm, meter;
    juce::ToggleButton band { tr ("Band score: include the other parts of this song") };
    juce::TextButton process { tr ("Generate sheet music") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SheetPanel)
};

} // namespace sonidus
