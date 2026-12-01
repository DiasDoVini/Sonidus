#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Tool: pitched audio (keys, bass, guitar, other, vocals) -> MIDI notes with length and velocity
    (piano also gets its sustain pedal, vocals become a one-note-at-a-time melody). */
class NotesPanel : public juce::Component, private juce::Timer
{
public:
    NotesPanel (juce::var& settings, HistoryStore& history, std::function<double()> hostBpm);

    std::function<void (const juce::File&, const juce::var&)> onProcess;

    /** Preselects a file, as if it had been picked (used when the page is opened for a song or lane). */
    void setFile (const juce::File& f) { if (picker.onPick) picker.onPick (f); }

    /** Engine options for transcribing `instrument` ("keys" | "bass" | "guitar" | "other" | "vocals") with the
        settings last used here. */
    static juce::var optionsFor (const juce::var& settings, const juce::String& instrument, double hostBpm);

    static constexpr int preferredHeight = 456;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateState();
    void save (const juce::Identifier& key, const juce::var& value);
    juce::String currentInstrument() const;

    juce::var& settings;
    std::function<double()> hostBpm;

    DropZone drop { "Arraste a faixa (teclado, baixo, guitarra, outros ou voz) ou a música inteira aqui\n"
                    "ou clique para escolher"_u };
    HistoryPicker picker;
    juce::Label instrumentLabel, modelLabel, modelHint, sourceLabel, sensLabel, sensValue, bpmLabel;
    juce::ComboBox instrument, model, source;
    juce::Slider sensitivity { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::ToggleButton useHostBpm, pedal { "Incluir o pedal de sustain (CC64)" };
    juce::TextButton process { "Converter para MIDI" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NotesPanel)
};

} // namespace sonidus
