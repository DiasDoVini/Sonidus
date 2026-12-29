#include "HistoryPicker.h"
#include "I18n.h"

namespace sonidus
{

HistoryPicker::HistoryPicker (HistoryStore& h, juce::String text, std::function<std::vector<Item> (const HistoryStore&)> list)
    : history (h), listItems (std::move (list))
{
    caption.setText (text, juce::dontSendNotification);
    caption.setColour (juce::Label::textColourId, Colours::textDim);
    caption.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (caption);

    combo.onChange = [this]
    {
        auto idx = combo.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (idx, (int) items.size()) && onPick)
            onPick (items[(size_t) idx].file);
        // Back to the prompt: the drop zone above shows what was picked.
        combo.setSelectedId (0, juce::dontSendNotification);
    };
    addAndMakeVisible (combo);

    history.addChangeListener (this);
    refresh();
}

HistoryPicker::~HistoryPicker()
{
    history.removeChangeListener (this);
}

void HistoryPicker::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void HistoryPicker::refresh()
{
    items = listItems (history);
    combo.clear (juce::dontSendNotification);
    for (int i = 0; i < (int) items.size(); ++i)
        combo.addItem (items[(size_t) i].label, i + 1);
    combo.setTextWhenNothingSelected (items.empty() ? tr ("Nothing in the history yet") : tr ("Choose from history…"));
    combo.setTextWhenNoChoicesAvailable (tr ("Nothing in the history yet"));
    combo.setEnabled (! items.empty());
}

void HistoryPicker::resized()
{
    auto r = getLocalBounds();
    caption.setBounds (r.removeFromLeft (100));
    combo.setBounds (r.removeFromLeft (juce::jmin (440, r.getWidth())));
}

} // namespace sonidus
