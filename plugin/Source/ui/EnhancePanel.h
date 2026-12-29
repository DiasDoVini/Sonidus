#pragma once

#include "DropZone.h"
#include "I18n.h"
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
    /** Preselects a file (opened from a lane in the Studio). */
    void setFile (const juce::File& f) { if (picker.onPick) picker.onPick (f); }

    static constexpr int preferredHeight = 484;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateState();
    void save (const juce::Identifier& key, const juce::var& value);

    juce::var& settings;

    DropZone drop { tr ("Drag a stem or a song here\nor click to choose") };
    HistoryPicker picker;
    juce::ToggleButton denoise { tr ("Remove noise (hiss, hum, air conditioning, background noise)") },
        dereverb { tr ("Reduce room reverb and echo") },
        debleed { tr ("Reduce bleed (other instruments left over in the stem)") },
        declick { tr ("Remove clicks and pops") },
        normalize { tr ("Normalise loudness") };
    juce::Label strengthLabel, targetLabel, engineLabel, note;
    juce::ComboBox strength, target, denoiseEngine;
    juce::TextButton process { tr ("Treat audio") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EnhancePanel)
};

} // namespace sonidus
