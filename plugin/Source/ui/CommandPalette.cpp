#include "CommandPalette.h"
#include "I18n.h"

namespace sonidus
{

namespace
{
    /** Lowercase without accents, so "musica" finds "Song". */
    juce::String fold (const juce::String& s)
    {
        static const juce::String from = juce::String::fromUTF8 ("áàâãäéèêëíìîïóòôõöúùûüçñ");
        static const juce::String to = "aaaaaeeeeiiiiooooouuuucn";
        juce::String out;
        for (auto c : s.toLowerCase())
        {
            auto i = from.indexOfChar (c);
            out << (i >= 0 ? to[i] : c);
        }
        return out;
    }

    void dimBackdrop (juce::Graphics& g, juce::Rectangle<int> all)
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRect (all);
    }

    void paintBox (juce::Graphics& g, juce::Rectangle<int> box)
    {
        juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 30, { 0, 10 }).drawForRectangle (g, box);
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (box.toFloat(), Radius::xl);
        g.setColour (Colours::surface4);
        g.drawRoundedRectangle (box.toFloat().reduced (0.5f), Radius::xl, 1.0f);
    }
}

CommandPalette::CommandPalette()
{
    input.setTextToShowWhenEmpty (tr ("Search songs, tools or actions…"), Colours::textFaint);
    input.setFont (juce::FontOptions (16.0f));
    input.setIndents (40, 15);
    input.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    input.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    input.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    input.onTextChange = [this] { filter(); };
    input.onReturnKey = [this] { runSelected(); };
    input.onEscapeKey = [this] { close(); };
    input.addKeyListener (this);
    addAndMakeVisible (input);
    setWantsKeyboardFocus (false);
}

CommandPalette::~CommandPalette()
{
    input.removeKeyListener (this);
}

void CommandPalette::open (std::vector<Item> items)
{
    all = std::move (items);
    input.clear();
    filter();
    setVisible (true);
    toFront (true);
    fadeIn (*this, 110);
    input.grabKeyboardFocus();
}

void CommandPalette::close()
{
    setVisible (false);
    if (auto* p = getParentComponent())
        p->grabKeyboardFocus();
}

void CommandPalette::filter()
{
    auto words = juce::StringArray::fromTokens (fold (input.getText()), " ", "");
    words.removeEmptyStrings();
    shown.clear();
    for (auto& i : all)
    {
        auto hay = fold (i.label + " " + i.detail + " " + i.section);
        bool match = true;
        for (auto& w : words)
            match = match && hay.contains (w);
        if (match)
            shown.push_back (&i);
    }
    selected = 0;
    while (selected < (int) shown.size() && ! shown[(size_t) selected]->enabled)
        ++selected;
    scroll = 0;
    repaint();
}

void CommandPalette::runSelected()
{
    if (! juce::isPositiveAndBelow (selected, (int) shown.size()) || ! shown[(size_t) selected]->enabled)
        return;
    auto run = shown[(size_t) selected]->run;
    close();
    if (run)
        run();
}

bool CommandPalette::keyPressed (const juce::KeyPress& k, juce::Component*)
{
    if (k == juce::KeyPress::upKey || k == juce::KeyPress::downKey)
    {
        auto dir = k == juce::KeyPress::upKey ? -1 : 1;
        auto n = (int) shown.size();
        for (int step = 1; step <= n; ++step)
        {
            auto i = selected + dir * step;
            if (! juce::isPositiveAndBelow (i, n))
                break;
            if (shown[(size_t) i]->enabled)
            {
                selected = i;
                break;
            }
        }
        if (selected < scroll)
            scroll = selected;
        if (selected >= scroll + maxRows)
            scroll = selected - maxRows + 1;
        repaint();
        return true;
    }
    if (k == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return false;
}

juce::Rectangle<int> CommandPalette::boxBounds() const
{
    auto rows = juce::jlimit (1, maxRows, (int) shown.size());
    auto w = juce::jmin (620, getWidth() - 40);
    auto h = inputHeight + 1 + rows * rowHeight + Space::md + (shown.empty() ? 20 : 0);
    return { (getWidth() - w) / 2, juce::jmin (90, getHeight() / 8), w, h };
}

juce::Rectangle<int> CommandPalette::rowBounds (int visibleIndex) const
{
    auto box = boxBounds();
    return { box.getX() + Space::sm, box.getY() + inputHeight + 1 + Space::xs + visibleIndex * rowHeight,
             box.getWidth() - 2 * Space::sm, rowHeight };
}

int CommandPalette::rowAt (juce::Point<int> p) const
{
    for (int v = 0; v < maxRows && scroll + v < (int) shown.size(); ++v)
        if (rowBounds (v).contains (p))
            return scroll + v;
    return -1;
}

void CommandPalette::paint (juce::Graphics& g)
{
    dimBackdrop (g, getLocalBounds());
    auto box = boxBounds();
    paintBox (g, box);
    Icons::draw (g, "search", juce::Rectangle<float> ((float) box.getX() + 16.0f, (float) box.getY() + 17.0f, 18.0f, 18.0f), Colours::textDim);
    g.setColour (Colours::outline);
    g.fillRect (box.getX(), box.getY() + inputHeight, box.getWidth(), 1);

    if (shown.empty())
    {
        g.setColour (Colours::textFaint);
        g.setFont (Type::body());
        g.drawText (tr ("Nothing found"), rowBounds (0), juce::Justification::centred);
        return;
    }

    for (int v = 0; v < maxRows && scroll + v < (int) shown.size(); ++v)
    {
        auto idx = scroll + v;
        auto& item = *shown[(size_t) idx];
        auto r = rowBounds (v);
        if (idx == selected)
        {
            g.setColour (Colours::accentSoft);
            g.fillRoundedRectangle (r.toFloat(), Radius::md);
        }
        auto alpha = item.enabled ? 1.0f : 0.45f;
        auto c = r.reduced (Space::sm, 0);
        Paint::iconTile (g, item.icon, c.removeFromLeft (28).withSizeKeepingCentre (28, 28).toFloat(), item.colour.withMultipliedAlpha (alpha));
        c.removeFromLeft (Space::md);
        auto sectionW = Paint::textWidth (Paint::upper (item.section), Type::caption()) + 4;
        Paint::caption (g, item.section, c.removeFromRight (sectionW), juce::Justification::centredRight);
        if (item.shortcut.isNotEmpty())
        {
            c.removeFromRight (Space::sm);
            c.removeFromRight (Paint::kbd (g, item.shortcut, c));
        }
        c.removeFromRight (Space::md);
        g.setColour (Colours::text.withMultipliedAlpha (alpha));
        g.setFont (juce::FontOptions (14.0f));
        auto labelW = juce::jmin (c.getWidth(), Paint::textWidth (item.label, juce::FontOptions (14.0f)) + 2);
        g.drawText (item.label, c.removeFromLeft (labelW), juce::Justification::centredLeft, true);
        if (item.detail.isNotEmpty())
        {
            g.setColour (Colours::textFaint);
            g.setFont (Type::small());
            g.drawText ("  " + item.detail, c, juce::Justification::centredLeft, true);
        }
    }
}

void CommandPalette::resized()
{
    auto box = boxBounds();
    input.setBounds (box.getX() + 4, box.getY() + 4, box.getWidth() - 8, inputHeight - 6);
}

void CommandPalette::mouseMove (const juce::MouseEvent& e)
{
    auto i = rowAt (e.getPosition());
    if (i >= 0 && i != selected && shown[(size_t) i]->enabled)
    {
        selected = i;
        repaint();
    }
}

void CommandPalette::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    scroll = juce::jlimit (0, juce::jmax (0, (int) shown.size() - maxRows), scroll + (w.deltaY < 0 ? 1 : -1));
    repaint();
}

void CommandPalette::mouseUp (const juce::MouseEvent& e)
{
    if (! boxBounds().contains (e.getPosition()))
    {
        close();
        return;
    }
    auto i = rowAt (e.getPosition());
    if (i >= 0 && shown[(size_t) i]->enabled)
    {
        selected = i;
        runSelected();
    }
}

//==============================================================================
namespace
{
    struct Shortcut { juce::String keys; juce::String what; };
    std::vector<Shortcut> makeShortcuts() { return {
        { "Ctrl K", tr ("Search songs, tools or actions") },
        { "Ctrl O", tr ("Choose a song to separate") },
        { tr ("Ctrl 1 … 5"), tr ("Home · Library · Studio · Queue · Tools") },
        { "Esc", tr ("Back / close") },
        { tr ("Space"), tr ("Play / pause (Studio)") },
        { "Home", tr ("Back to the start of the song") },
        { juce::String::fromUTF8 ("↑ ↓"), tr ("Select track") },
        { "M", tr ("Convert the selected track to MIDI") },
        { "L", tr ("Create the selected track in Live") },
        { "Shift L", tr ("All tracks to Live") },
        { "A", tr ("Show / collapse the actions panel") },
        { "?", tr ("This list") },
    }; }
    const std::vector<Shortcut>& shortcuts() { static const auto list = makeShortcuts(); return list; }
}

ShortcutsSheet::ShortcutsSheet()
{
    setWantsKeyboardFocus (true);
}

bool ShortcutsSheet::keyPressed (const juce::KeyPress&)
{
    setVisible (false);
    if (auto* p = getParentComponent())
        p->grabKeyboardFocus();
    return true;
}

void ShortcutsSheet::paint (juce::Graphics& g)
{
    dimBackdrop (g, getLocalBounds());
    auto rows = (int) shortcuts().size();
    auto box = getLocalBounds().withSizeKeepingCentre (juce::jmin (520, getWidth() - 40), 70 + rows * 32 + 20);
    paintBox (g, box);
    auto r = box.reduced (Space::xl, Space::lg);
    auto head = r.removeFromTop (40);
    Icons::draw (g, "keyboard", head.removeFromLeft (22).toFloat().withSizeKeepingCentre (22, 22), Colours::accentText);
    head.removeFromLeft (Space::sm);
    g.setColour (Colours::text);
    g.setFont (Type::title());
    g.drawText (tr ("Keyboard shortcuts"), head, juce::Justification::centredLeft);
    r.removeFromTop (Space::sm);
    for (auto& s : shortcuts())
    {
        auto row = r.removeFromTop (32);
        auto keys = row.removeFromLeft (110);
        Paint::kbd (g, s.keys, keys.withWidth (Paint::textWidth (s.keys, juce::FontOptions (10.5f).withStyle ("Bold")) + 10), Colours::textDim);
        g.setColour (Colours::text);
        g.setFont (Type::body());
        g.drawText (s.what, row, juce::Justification::centredLeft, true);
    }
}

} // namespace sonidus
