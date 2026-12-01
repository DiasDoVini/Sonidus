#pragma once

#include "Actions.h"

namespace sonidus
{

/** Ferramentas: every action that has its own page, as cards grouped by section (registry order).
    Coming-soon tools are listed disabled with a badge. */
class ToolsView : public juce::Component
{
public:
    explicit ToolsView (const ActionRegistry&);
    ~ToolsView() override;

    std::function<void (const juce::String& actionId)> onOpen;

    /** Re-reads the registry (call after registering actions). */
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Card;

    struct Header { juce::String text; int y; };
    struct Content : juce::Component
    {
        std::vector<Header> headers;
        void paint (juce::Graphics&) override;
    };

    const ActionRegistry& registry;
    juce::Viewport viewport;
    Content content;
    juce::OwnedArray<Card> cards;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ToolsView)
};

} // namespace sonidus
