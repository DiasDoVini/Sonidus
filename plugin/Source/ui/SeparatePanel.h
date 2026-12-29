#pragma once

#include "DropZone.h"
#include "I18n.h"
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
    /** Several songs dropped at once: they go to the processing queue. */
    std::function<void (const juce::Array<juce::File>&)> onManyFiles;

    /** Preselects a file, as if it had been picked (used when the page is opened for a song or lane). */
    void setFile (const juce::File& f) { if (picker.onPick) picker.onPick (f); }

    static constexpr int preferredHeight = 294;

    /** (engine id, label) of each separation model, in menu order. */
    static std::vector<std::pair<juce::String, juce::String>> presetChoices();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateState();

    juce::var& settings;
    DropZone drop { tr ("Drag a song here (from Explorer or Live's browser)\nor click to choose") };
    HistoryPicker picker;
    juce::Label presetLabel, presetDescription;
    juce::ComboBox preset;
    juce::TextButton process { tr ("Separate stems") };
    juce::TextButton many { tr ("Several songs…") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SeparatePanel)
};

} // namespace sonidus
