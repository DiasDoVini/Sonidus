#include "ToolsView.h"
#include "I18n.h"

namespace sonidus
{

namespace
{
    constexpr int cardHeight = 92, cardMinWidth = 260, headerHeight = 40, gap = Space::md;
}

class ToolsView::Card : public juce::Button
{
public:
    explicit Card (const Action& a) : juce::Button (a.label), action (a)
    {
        setEnabled (! a.comingSoon);
        setTooltip (a.comingSoon ? tr ("Coming soon") : a.description);
        setMouseCursor (a.comingSoon ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat();
        Paint::card (g, r, over && isEnabled(), down ? action.colour.withAlpha (0.6f) : Colours::outline);
        auto area = getLocalBounds().reduced (Space::lg);
        auto alpha = isEnabled() ? 1.0f : 0.5f;
        Paint::iconTile (g, action.icon, area.removeFromLeft (40).withSizeKeepingCentre (40, 40).toFloat(),
                         action.colour.withMultipliedAlpha (alpha));
        area.removeFromLeft (Space::md);
        auto top = area.removeFromTop (area.getHeight() / 2);
        if (action.comingSoon)
            top.removeFromRight (Paint::badge (g, tr ("Coming soon"), top.withTrimmedBottom (2), Colours::panelHi, Colours::textDim) + Space::sm);
        g.setColour (Colours::text.withMultipliedAlpha (alpha));
        g.setFont (Type::subtitle());
        g.drawText (action.label, top, juce::Justification::bottomLeft, true);
        g.setColour (Colours::textDim.withMultipliedAlpha (alpha));
        g.setFont (Type::small());
        g.drawFittedText (action.description, area.withTrimmedTop (3), juce::Justification::topLeft, 2, 0.95f);
    }

    const Action action; // a copy: the registry vector may grow
};

void ToolsView::Content::paint (juce::Graphics& g)
{
    for (auto& h : headers)
        Paint::caption (g, h.text, { 2, h.y + 8, getWidth(), headerHeight - 12 });
}

ToolsView::ToolsView (const ActionRegistry& r) : registry (r)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    refresh();
}

ToolsView::~ToolsView() = default;

void ToolsView::refresh()
{
    cards.clear();
    for (auto* a : registry.tools())
    {
        auto* c = cards.add (new Card (*a));
        auto id = a->id;
        c->onClick = [this, id] { if (onOpen) onOpen (id); };
        content.addAndMakeVisible (c);
    }
    resized();
}

void ToolsView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (Space::xxl - 4, 0);
    g.setColour (Colours::text);
    g.setFont (Type::headline());
    g.drawText (tr ("Tools"), r.removeFromTop (Space::xl + 40).withTrimmedTop (Space::xl), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (Type::body());
    g.drawText (tr ("Each tool also shows up in the Studio, applied to the open song or the selected track."),
                r.removeFromTop (24), juce::Justification::centredLeft, true);
}

void ToolsView::resized()
{
    auto r = getLocalBounds().reduced (Space::xxl - 4, 0);
    r.removeFromTop (Space::xl + 40 + 24 + Space::sm);
    viewport.setBounds (r);

    auto w = viewport.getWidth() - viewport.getScrollBarThickness() - 2;
    auto columns = juce::jmax (1, (w + gap) / (cardMinWidth + gap));
    auto cardW = (w - gap * (columns - 1)) / columns;

    auto& headers = content.headers;
    headers.clear();
    int y = 0, col = 0;
    juce::String group = "\x01";
    for (auto* c : cards)
    {
        auto g = c->action.group.isEmpty() ? juce::String (tr ("Other")) : c->action.group;
        if (g != group)
        {
            if (col != 0)
                y += cardHeight + gap;
            col = 0;
            group = g;
            headers.push_back ({ g, y });
            y += headerHeight;
        }
        c->setBounds (col * (cardW + gap), y, cardW, cardHeight);
        if (++col == columns)
        {
            col = 0;
            y += cardHeight + gap;
        }
    }
    if (col != 0)
        y += cardHeight + gap;
    content.setSize (juce::jmax (1, w), juce::jmax (1, y));
    content.repaint();
}

} // namespace sonidus
