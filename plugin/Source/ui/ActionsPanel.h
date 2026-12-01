#pragma once

#include "Actions.h"

namespace sonidus
{

/** The Estúdio's right column: the suggested next step, then what can be done with the selected lane and
    with the whole song, all from the ActionRegistry. Collapses to a strip of icons for small windows. */
class ActionsPanel : public juce::Component
{
public:
    ActionsPanel();
    ~ActionsPanel() override;

    /** Rebuilds the lists. `suggestion.action` may be null. */
    void update (const ActionRegistry&, const ActionContext&, const ActionRegistry::Suggestion&);

    std::function<void (const juce::String& actionId)> onRun;
    std::function<void (const juce::String& actionId)> onAcceptSuggestion;
    std::function<void (const juce::String& actionId)> onDismiss;
    std::function<void (bool collapsed)> onCollapsedChanged;

    void setCollapsed (bool);
    bool isCollapsed() const { return collapsed; }

    static constexpr int expandedWidth = 284, collapsedWidth = 52;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** "M", "Shift+L" ... */
    static juce::String shortcutText (const juce::KeyPress&);

private:
    class Row;
    class SuggestionCard;
    struct Content : juce::Component
    {
        struct Text { juce::String text; juce::Rectangle<int> area; bool caption; };
        std::vector<Text> texts;
        void paint (juce::Graphics&) override;
    };

    void layout();

    bool collapsed = false;
    juce::TextButton toggle;
    juce::Viewport viewport;
    Content content;
    std::unique_ptr<SuggestionCard> suggestion;
    juce::OwnedArray<Row> laneRows, songRows;
    juce::String laneName, suggestionId;
    bool hasSong = false, hasLane = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ActionsPanel)
};

} // namespace sonidus
