#pragma once

#include "Widgets.h"

namespace sonidus
{

/** Ctrl+K: type to find a song, a page, a tool or an action for the open song; Enter runs it.
    Shown over the whole editor with a dimmed backdrop; Esc or a click outside closes it. */
class CommandPalette : public juce::Component, private juce::KeyListener
{
public:
    struct Item
    {
        juce::String section;  // "Ações", "Músicas", "Ir para", "Ferramentas"
        juce::String label, detail, icon, shortcut;
        juce::Colour colour = Colours::textDim;
        bool enabled = true;
        std::function<void()> run;
    };

    CommandPalette();
    ~CommandPalette() override;

    void open (std::vector<Item>);
    void close();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    void filter();
    void runSelected();
    juce::Rectangle<int> boxBounds() const;
    juce::Rectangle<int> rowBounds (int visibleIndex) const;
    int rowAt (juce::Point<int>) const;

    std::vector<Item> all;
    std::vector<const Item*> shown;
    int selected = 0, scroll = 0;
    juce::TextEditor input;

    static constexpr int rowHeight = 40, maxRows = 9, inputHeight = 52;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CommandPalette)
};

/** "?" / F1: the keyboard shortcuts, in the same overlay style. */
class ShortcutsSheet : public juce::Component
{
public:
    ShortcutsSheet();
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override { setVisible (false); }
    bool keyPressed (const juce::KeyPress&) override;
};

} // namespace sonidus
