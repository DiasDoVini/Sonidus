#pragma once

#include "../LaneFx.h"
#include "I18n.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Compact editor for one Studio lane's effect chain, shown over the lanes. Every change is heard live
    (through the lane's LaneFx); "Aplicar" renders the stem through the same chain into a new file. */
class LaneFxEditor : public juce::Component, private juce::Timer
{
public:
    LaneFxEditor (LaneFxStore&, juce::File stem, juce::String laneName);
    ~LaneFxEditor() override;

    /** Close button. */
    std::function<void()> onClose;
    /** The render finished: `rendered` is a temporary file next to the stem, ready to be registered. */
    std::function<void (const juce::File& stem, const juce::File& rendered, const FxSettings&)> onRendered;
    /** Something to tell the user (errors, "rendering…"). */
    std::function<void (const juce::String&, bool isError)> onMessage;

    const juce::File& getStem() const { return stem; }

    static constexpr int preferredWidth = 820, preferredHeight = 500;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Param;
    struct Section;
    class Renderer;

    void timerCallback() override;
    Param& addParam (Section&, const juce::String& label, double min, double max, double step, const juce::String& suffix,
                     std::function<float& (FxSettings&)> field, double skewCentre = 0.0);
    Section& addSection (const juce::String& title, std::function<bool& (FxSettings&)> enabled);
    void changed (bool fromPreset = false);
    void refresh();
    void updateStatus();
    void startRender();

    LaneFxStore& store;
    juce::File stem;
    juce::String laneName;
    FxSettings settings;

    juce::ComboBox preset;
    juce::ToggleButton bypass { tr ("Hear original (A/B)") }, matchLoudness { tr ("Match level to the original") };
    juce::TextButton closeButton { tr ("Close") }, renderButton { tr ("Apply and create new track") }, resetButton { tr ("Reset") };
    juce::OwnedArray<Section> sections;
    juce::OwnedArray<Param> params;
    juce::Label status;
    std::unique_ptr<Renderer> renderer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaneFxEditor)
};

} // namespace sonidus
