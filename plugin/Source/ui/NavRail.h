#pragma once

#include "Widgets.h"

namespace sonidus
{

/** The narrow left navigation: logo, one icon + label per page, a badge (e.g. jobs running), settings at the
    bottom. The highlight slides to the selected item. */
class NavRail : public juce::Component, private juce::Timer
{
public:
    struct Item
    {
        juce::String id, label, icon, tooltip;
    };

    NavRail();
    ~NavRail() override;

    void setItems (std::vector<Item>);
    void setSelected (const juce::String& id);
    void setBadge (const juce::String& id, int count);

    std::function<void (const juce::String& id)> onSelect;
    std::function<void (juce::Component* anchor)> onSettings;

    static constexpr int width = 76;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class ItemButton;

    void timerCallback() override;
    juce::Rectangle<float> highlightFor (int index) const;

    std::vector<Item> items;
    juce::OwnedArray<ItemButton> buttons;
    juce::TextButton settingsButton;
    juce::String selected;
    std::map<juce::String, int> badges;
    Smoothed highlightY;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NavRail)
};

} // namespace sonidus
