#pragma once

#include "DropZone.h"
#include "I18n.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"
#include "Widgets.h"

namespace sonidus
{

/** Tool: moves a whole song (stems, MIDI, chords; drums, click and guide copied as they are) or one stem / MIDI
    to another key. A song becomes a new song in the library ("<song> (Key D)"); a lane becomes a derived lane. */
class TransposePanel : public juce::Component, private juce::ChangeListener
{
public:
    TransposePanel (juce::var& settings, HistoryStore& history);
    ~TransposePanel() override;

    /** (input file, engine options) for a "transpose" job. */
    std::function<void (const juce::File&, const juce::var&)> onProcess;

    /** Whole song mode with this library song selected. */
    void setSong (const juce::String& entryId);
    /** One file (a lane opened from the Studio, or a dropped file). */
    void setFile (const juce::File&);

    static constexpr int preferredHeight = 470;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Every file of a song the engine should carry to the new key: its stems and MIDI, the newest click/guide,
        analysis and chords (not the kit pieces, effect renders or exports). */
    static juce::var songFiles (const HistoryStore&, const HistoryEntry& song);
    /** Key names as musicians write them: 0 -> "C", 1 -> "Db" (minor: "C#m"). */
    static juce::String keyName (int pitchClass, bool minor);
    static int pitchClassOf (const juce::String& noteName); // "Bb" -> 10, -1 if not a note

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void setSongMode (bool);
    void readKey();
    void setSemitones (int);
    void updateState();
    void save (const juce::Identifier&, const juce::var&);
    const HistoryEntry* songEntry() const;
    juce::String fileLabel() const;

    juce::var& settings;
    HistoryStore& history;

    bool songMode = true;
    juce::String songId;
    juce::File file;
    int fromPc = -1;      // original key's tonic, -1 = unknown
    bool minor = false;
    bool keyFromAnalysis = false;
    int semitones = 0;

    Chip songChip { tr ("Whole song"), Chip::Style::accent }, fileChip { tr ("One track or file"), Chip::Style::outline };
    HistoryPicker songPicker, filePicker;
    DropZone drop { tr ("Drag a stem (audio) or a MIDI here\nor click to choose") };
    juce::Label songInfo, keyLabel, targetLabel, shiftLabel, note;
    juce::ComboBox fromKey;
    juce::OwnedArray<Chip> keyChips;
    juce::TextButton down { "-" }, up { "+" };
    juce::ToggleButton includeDrums { tr ("Tune the drums too (usually left as is)") };
    juce::TextButton process { tr ("Transpose") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransposePanel)
};

} // namespace sonidus
