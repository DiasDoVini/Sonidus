#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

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
    /** Where the engine writes the score of a single MIDI file. */
    static juce::File scoreFor (const juce::File& midi) { return midi.withFileExtension (".musicxml"); }
    /** The other MIDI files of the same song ("Song - Drums.mid" next to "Song - Piano.mid"), newest per part. */
    static juce::Array<juce::File> songMidis (const juce::File& midi);
    /** Opens a .musicxml with the app Windows associates with it (MuseScore etc.). */
    static void openScore (const juce::File& score);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateState();
    void save (const juce::Identifier& key, const juce::var& value);
    juce::String instrumentId() const;

    juce::var& settings;

    DropZone drop { "Arraste um arquivo MIDI (.mid) aqui\nou clique para escolher"_u };
    HistoryPicker picker;
    juce::Label titleLabel, instrumentLabel, rhythmLabel, meterLabel, bandHint;
    juce::TextEditor title;
    juce::ComboBox instrument, rhythm, meter;
    juce::ToggleButton band { "Partitura da banda: incluir as outras partes desta música"_u };
    juce::TextButton process { "Gerar partitura" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SheetPanel)
};

} // namespace sonidus
