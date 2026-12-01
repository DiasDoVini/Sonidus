#pragma once

#include "DropZone.h"
#include "HistoryPicker.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Tool: split a song into stems. */
class SeparatePanel : public juce::Component
{
public:
    SeparatePanel (juce::var& settings, HistoryStore& history);

    /** Called with (input file, engine options) when the user hits Process. */
    std::function<void (const juce::File&, const juce::var&)> onProcess;

    static constexpr int preferredHeight = 294;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateState();

    juce::var& settings;
    DropZone drop { "Arraste uma música aqui (do Explorer ou do navegador do Live)\nou clique para escolher"_u };
    HistoryPicker picker;
    juce::Label presetLabel, presetDescription;
    juce::ComboBox preset;
    juce::TextButton process { "Separar stems" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SeparatePanel)
};

} // namespace sonidus
