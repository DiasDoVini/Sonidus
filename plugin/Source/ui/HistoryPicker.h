#pragma once

#include "History.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** A combo box of files from the library (e.g. every Drums stem), kept up to date as jobs finish. */
class HistoryPicker : public juce::Component, private juce::ChangeListener
{
public:
    struct Item
    {
        juce::String label;
        juce::File file;
    };

    HistoryPicker (HistoryStore&, juce::String caption, std::function<std::vector<Item> (const HistoryStore&)> listItems);
    ~HistoryPicker() override;

    std::function<void (const juce::File&)> onPick;

    /** Re-reads the list (called automatically when the library changes; call it when the filter changes). */
    void refresh();

    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    HistoryStore& history;
    std::function<std::vector<Item> (const HistoryStore&)> listItems;
    std::vector<Item> items;
    juce::Label caption;
    juce::ComboBox combo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HistoryPicker)
};

} // namespace sonidus
