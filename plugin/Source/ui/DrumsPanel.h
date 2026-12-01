#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Tool: drum audio -> General MIDI drum clip (plus optional kick/snare/... stems). */
class DrumsPanel : public juce::Component, private juce::Timer
{
public:
    DrumsPanel (juce::var& settings, HistoryStore& history, std::function<double()> hostBpm);

    std::function<void (const juce::File&, const juce::var&)> onProcess;

    /** Preselects a file, as if it had been picked (used when the page is opened for a song or lane). */
    void setFile (const juce::File& f) { if (picker.onPick) picker.onPick (f); }

    static constexpr int preferredHeight = 384;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateState();
    void save (const juce::Identifier& key, const juce::var& value);

    juce::var& settings;
    std::function<double()> hostBpm;

    DropZone drop { "Arraste a faixa de bateria (ou a música inteira) aqui\nou clique para escolher"_u };
    HistoryPicker picker;
    juce::Label sourceLabel, sensLabel, sensValue, bpmLabel;
    juce::ComboBox source;
    juce::Slider sensitivity { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::ToggleButton useHostBpm, exportPieces { "Exportar peças como áudio (kick, caixa, tons, chimbal…)"_u };
    juce::TextButton process { "Converter para MIDI" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumsPanel)
};

} // namespace sonidus
