#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Tool: cleans up a stem or a mix in the engine (noise, reverb/echo, bleed, clicks, loudness).
    The result is a new file next to the source; from a library stem it becomes a derived track. */
class EnhancePanel : public juce::Component
{
public:
    EnhancePanel (juce::var& settings, HistoryStore& history);

    std::function<void (const juce::File&, const juce::var&)> onProcess;
    /** Preselects a file (opened from a lane in the Estúdio). */
    void setFile (const juce::File& f) { if (picker.onPick) picker.onPick (f); }

    static constexpr int preferredHeight = 484;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateState();
    void save (const juce::Identifier& key, const juce::var& value);

    juce::var& settings;

    DropZone drop { "Arraste um stem ou uma música aqui\nou clique para escolher"_u };
    HistoryPicker picker;
    juce::ToggleButton denoise { "Remover ruído (chiado, hum, ar-condicionado, ruído de fundo)"_u },
        dereverb { "Reduzir reverb e eco da sala"_u },
        debleed { "Reduzir vazamento (outros instrumentos sobrando no stem)"_u },
        declick { "Remover cliques e estalos"_u },
        normalize { "Normalizar loudness"_u };
    juce::Label strengthLabel, targetLabel, engineLabel, note;
    juce::ComboBox strength, target, denoiseEngine;
    juce::TextButton process { "Tratar áudio"_u };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EnhancePanel)
};

} // namespace sonidus
