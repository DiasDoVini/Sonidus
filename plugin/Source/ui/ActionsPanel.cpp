#include "ActionsPanel.h"
#include "I18n.h"

namespace sonidus
{

namespace
{
    constexpr int rowHeight = 40, rowGap = 2, captionHeight = 30, pad = Space::md;
}

juce::String ActionsPanel::shortcutText (const juce::KeyPress& k)
{
    if (! k.isValid())
        return {};
    juce::String s;
    if (k.getModifiers().isCtrlDown())  s << "Ctrl+";
    if (k.getModifiers().isShiftDown()) s << "Shift+";
    if (k.getModifiers().isAltDown())   s << "Alt+";
    auto c = k.getTextCharacter() != 0 ? k.getTextCharacter() : (juce::juce_wchar) k.getKeyCode();
    s << juce::String::charToString (c).toUpperCase();
    return s;
}

//==============================================================================
class ActionsPanel::Row : public juce::Button
{
public:
    Row (const Action& a) : juce::Button (a.contextLabel.isNotEmpty() ? a.contextLabel : a.label),
                            id (a.id), icon (a.icon), colour (a.colour), comingSoon (a.comingSoon),
                            shortcut (shortcutText (a.key))
    {
        setEnabled (! comingSoon);
        setTooltip (comingSoon ? tr ("Coming soon: ") + a.description : a.description
                                     + (shortcut.isNotEmpty() ? "  (" + shortcut + ")" : juce::String()));
        setMouseCursor (comingSoon ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat();
        if (isEnabled() && (over || down))
        {
            g.setColour (Colours::text.withAlpha (down ? 0.08f : 0.05f));
            g.fillRoundedRectangle (r, Radius::md + 2.0f);
        }
        auto alpha = isEnabled() ? 1.0f : 0.45f;
        auto area = getLocalBounds().reduced (compact ? 0 : 6, 0);
        auto tile = compact ? area.withSizeKeepingCentre (30, 30) : area.removeFromLeft (28).withSizeKeepingCentre (28, 28);
        Paint::iconTile (g, icon, tile.toFloat(), colour.withMultipliedAlpha (alpha));
        if (compact)
            return;
        area.removeFromLeft (Space::md - 2);
        if (comingSoon)
            area.removeFromRight (Paint::badge (g, tr ("Coming soon"), area, Colours::panelHi, Colours::textDim) + 2);
        else if (shortcut.isNotEmpty())
            area.removeFromRight (Paint::kbd (g, shortcut, area) + 2);
        g.setColour (Colours::text.withMultipliedAlpha (alpha));
        g.setFont (juce::FontOptions (13.5f));
        g.drawText (getButtonText(), area, juce::Justification::centredLeft, true);
    }

    juce::String id, icon;
    juce::Colour colour;
    bool comingSoon;
    juce::String shortcut;
    bool compact = false;
};

//==============================================================================
class ActionsPanel::SuggestionCard : public juce::Component
{
public:
    SuggestionCard (ActionsPanel& p) : panel (p)
    {
        accept.getProperties().set ("variant", "primary");
        accept.onClick = [this] { if (panel.onAcceptSuggestion) panel.onAcceptSuggestion (actionId); };
        dismiss.getProperties().set ("variant", "subtle");
        dismiss.getProperties().set ("icon", "close");
        dismiss.setTooltip (tr ("Not now"));
        dismiss.onClick = [this] { if (panel.onDismiss) panel.onDismiss (actionId); };
        addAndMakeVisible (accept);
        addAndMakeVisible (dismiss);
    }

    void set (const Action& a, const juce::String& t)
    {
        actionId = a.id;
        text = t;
        accept.setButtonText (a.suggestLabel.isNotEmpty() ? a.suggestLabel : a.label);
        accept.getProperties().set ("icon", a.icon);
        resized();
        repaint();
    }

    int getIdealHeight (int width) const
    {
        return 34 + textHeight (width) + Space::md + 30 + Space::md;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (Colours::accent.withAlpha (0.20f), r.getX(), r.getY(),
                                                 Colours::midi.withAlpha (0.07f), r.getRight(), r.getBottom(), false));
        g.fillRoundedRectangle (r, Radius::lg);
        g.setColour (Colours::accent.withAlpha (0.45f));
        g.drawRoundedRectangle (r, Radius::lg, 1.0f);

        auto c = getLocalBounds().reduced (Space::md);
        auto head = c.removeFromTop (22);
        Icons::draw (g, "spark", head.removeFromLeft (14).toFloat().withSizeKeepingCentre (13, 13), Colours::accentText);
        head.removeFromLeft (6);
        Paint::caption (g, tr ("Suggested next step"), head, juce::Justification::centredLeft, Colours::accentText);
        c.removeFromTop (Space::sm);
        layoutText (c.getWidth()).draw (g, c.removeFromTop (textHeight (c.getWidth())).toFloat());
    }

    void resized() override
    {
        auto c = getLocalBounds().reduced (Space::md);
        dismiss.setBounds (c.getRight() - 24, c.getY() - 2, 26, 26);
        auto buttons = c.removeFromBottom (30);
        auto w = juce::jmin (buttons.getWidth(), Paint::textWidth (accept.getButtonText(), juce::FontOptions (13.5f).withStyle ("Bold")) + 56);
        accept.setBounds (buttons.removeFromLeft (w));
    }

    juce::String actionId;

private:
    juce::TextLayout layoutText (int width) const
    {
        juce::AttributedString s;
        s.append (text, juce::FontOptions (13.5f), Colours::text);
        juce::TextLayout tl;
        tl.createLayout (s, (float) juce::jmax (40, width));
        return tl;
    }
    int textHeight (int width) const { return (int) std::ceil (layoutText (width - 2 * Space::md).getHeight()); }

    ActionsPanel& panel;
    juce::String text;
    juce::TextButton accept, dismiss;
};

//==============================================================================
void ActionsPanel::Content::paint (juce::Graphics& g)
{
    for (auto& t : texts)
    {
        if (t.caption)
        {
            Paint::caption (g, t.text, t.area);
        }
        else
        {
            g.setColour (Colours::textFaint);
            g.setFont (Type::small());
            g.drawFittedText (t.text, t.area, juce::Justification::topLeft, 3, 0.95f);
        }
    }
}

ActionsPanel::ActionsPanel()
{
    toggle.getProperties().set ("variant", "subtle");
    toggle.onClick = [this]
    {
        setCollapsed (! collapsed);
        if (onCollapsedChanged)
            onCollapsedChanged (collapsed);
    };
    addAndMakeVisible (toggle);

    suggestion = std::make_unique<SuggestionCard> (*this);
    content.addChildComponent (*suggestion);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (6);
    addAndMakeVisible (viewport);
    setCollapsed (false);
}

ActionsPanel::~ActionsPanel() = default;

void ActionsPanel::setCollapsed (bool c)
{
    collapsed = c;
    toggle.getProperties().set ("icon", collapsed ? "left" : "right");
    toggle.setTooltip (collapsed ? tr ("Show the actions panel (A)") : tr ("Collapse the actions panel (A)"));
    for (auto* rows : { &laneRows, &songRows })
        for (auto* r : *rows)
            r->compact = collapsed;
    layout();
    repaint();
}

void ActionsPanel::update (const ActionRegistry& registry, const ActionContext& ctx, const ActionRegistry::Suggestion& s)
{
    hasSong = ctx.song != nullptr;
    hasLane = ctx.lane != nullptr;
    laneName = hasLane ? ctx.lane->name : juce::String();

    auto build = [this] (juce::OwnedArray<Row>& rows, const std::vector<const Action*>& list)
    {
        rows.clear();
        for (auto* a : list)
        {
            auto* r = rows.add (new Row (*a));
            r->compact = collapsed;
            auto id = a->id;
            r->onClick = [this, id] { if (onRun) onRun (id); };
            content.addAndMakeVisible (r);
        }
    };
    build (laneRows, registry.forLane (ctx));
    build (songRows, registry.forSong (ctx));

    auto newId = s.action != nullptr ? s.action->id : juce::String();
    if (s.action != nullptr)
        suggestion->set (*s.action, s.text);
    const bool appeared = newId != suggestionId && newId.isNotEmpty() && ! collapsed;
    suggestionId = newId;
    layout();
    // After layout: the animator ends at the bounds the card has when it starts, so fading in before the
    // card was placed left it at its old (empty) bounds.
    if (appeared)
        fadeIn (*suggestion, 220);
    repaint();
}

void ActionsPanel::layout()
{
    auto w = viewport.getWidth() - (collapsed ? 0 : viewport.getScrollBarThickness() + 2);
    if (w <= 0)
        return;
    content.texts.clear();
    int y = 0;

    suggestion->setVisible (suggestionId.isNotEmpty() && ! collapsed);
    if (suggestion->isVisible())
    {
        auto h = suggestion->getIdealHeight (w);
        suggestion->setBounds (0, y, w, h);
        y += h + Space::md;
    }

    auto placeRows = [&] (juce::OwnedArray<Row>& rows)
    {
        for (auto* r : rows)
        {
            r->setBounds (0, y, w, rowHeight);
            y += rowHeight + rowGap;
        }
    };

    if (! hasSong)
    {
        if (! collapsed)
            content.texts.push_back ({ tr ("Open a song (Home or Library) to see what you can do with it."), { 4, y, w - 8, 60 }, false });
        content.setSize (juce::jmax (1, w), y + 60);
        return;
    }

    if (! collapsed)
    {
        content.texts.push_back ({ hasLane ? tr ("Track  ·  ") + laneName : juce::String (tr ("Track")), { 4, y, w - 8, captionHeight }, true });
        y += captionHeight;
        if (! hasLane)
        {
            content.texts.push_back ({ tr ("Click a track (or use ↑ ↓) to see what you can do with it."), { 4, y, w - 8, 40 }, false });
            y += 44;
        }
    }
    else if (hasLane)
    {
        y += Space::sm;
    }
    placeRows (laneRows);

    if (! collapsed)
    {
        y += Space::sm;
        content.texts.push_back ({ tr ("Song"), { 4, y, w - 8, captionHeight }, true });
        y += captionHeight;
    }
    else
    {
        y += Space::md;
    }
    placeRows (songRows);
    content.setSize (juce::jmax (1, w), y + Space::md);
    content.repaint();
}

void ActionsPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::sidebar);
    g.setColour (Colours::outline);
    g.fillRect (0, 0, 1, getHeight());
    if (! collapsed)
        Paint::caption (g, tr ("Actions"), getLocalBounds().reduced (pad + 4, 0).removeFromTop (48));
}

void ActionsPanel::resized()
{
    auto r = getLocalBounds().reduced (collapsed ? Space::sm - 2 : pad, 0);
    auto top = r.removeFromTop (48);
    toggle.setBounds (collapsed ? top.withSizeKeepingCentre (32, 30) : top.removeFromRight (32).withSizeKeepingCentre (32, 30));
    viewport.setBounds (r);
    layout();
}

} // namespace sonidus
