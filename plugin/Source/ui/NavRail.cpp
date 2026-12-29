#include "NavRail.h"
#include "I18n.h"

namespace sonidus
{

namespace
{
    constexpr int logoArea = 64, itemHeight = 58, itemGap = 4;
}

/** Icon over a small label. A Button, so the snapshot tool's click=<label> can press it. */
class NavRail::ItemButton : public juce::Button
{
public:
    ItemButton (NavRail& r, Item i) : juce::Button (i.label), rail (r), item (std::move (i))
    {
        setTooltip (item.tooltip);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool isHighlighted, bool isDown) override
    {
        auto on = rail.selected == item.id;
        auto r = getLocalBounds().toFloat().reduced (8.0f, 2.0f);
        if (! on && (isHighlighted || isDown))
        {
            g.setColour (Colours::text.withAlpha (isDown ? 0.08f : 0.05f));
            g.fillRoundedRectangle (r, Radius::lg);
        }
        auto colour = on ? Colours::accentText : isHighlighted ? Colours::text : Colours::textDim;
        auto iconArea = r.removeFromTop (r.getHeight() * 0.62f).withTrimmedTop (6.0f);
        Icons::draw (g, item.icon, iconArea.withSizeKeepingCentre (20.0f, 20.0f), colour);
        g.setColour (colour);
        g.setFont (juce::FontOptions (10.5f).withStyle (on ? "Bold" : tr ("Regular")));
        g.drawText (item.label, r.withTrimmedBottom (4.0f).toNearestInt(), juce::Justification::centredTop, false);

        auto it = rail.badges.find (item.id);
        if (it != rail.badges.end() && it->second > 0)
        {
            auto count = juce::String (it->second);
            auto w = juce::jmax (16, Paint::textWidth (count, juce::FontOptions (10.0f).withStyle ("Bold")) + 8);
            auto badge = juce::Rectangle<float> ((float) w, 16.0f).withCentre ({ iconArea.getCentreX() + 13.0f, iconArea.getY() + 3.0f });
            g.setColour (Colours::sidebar);
            g.fillRoundedRectangle (badge.expanded (2.0f), 10.0f);
            g.setColour (Colours::accent);
            g.fillRoundedRectangle (badge, 8.0f);
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (10.0f).withStyle ("Bold"));
            g.drawText (count, badge, juce::Justification::centred);
        }
    }

    NavRail& rail;
    Item item;
};

NavRail::NavRail()
{
    settingsButton.getProperties().set ("icon", "settings");
    settingsButton.getProperties().set ("variant", "subtle");
    settingsButton.setTooltip (tr ("Settings: audio output, keyboard shortcuts"));
    settingsButton.onClick = [this] { if (onSettings) onSettings (&settingsButton); };
    addAndMakeVisible (settingsButton);
}

NavRail::~NavRail() = default;

void NavRail::setItems (std::vector<Item> list)
{
    items = std::move (list);
    buttons.clear();
    for (auto& i : items)
    {
        auto* b = buttons.add (new ItemButton (*this, i));
        auto id = i.id;
        b->onClick = [this, id] { if (onSelect) onSelect (id); };
        addAndMakeVisible (b);
    }
    resized();
}

void NavRail::setSelected (const juce::String& id)
{
    if (id == selected)
        return;
    selected = id;
    for (int i = 0; i < (int) items.size(); ++i)
        if (items[(size_t) i].id == id)
        {
            highlightY.target = highlightFor (i).getY();
            if (highlightY.current <= 0.0f)
                highlightY.snap (highlightY.target);
        }
    startTimerHz (60);
    repaint();
}

void NavRail::setBadge (const juce::String& id, int count)
{
    if (badges[id] == count)
        return;
    badges[id] = count;
    repaint();
}

juce::Rectangle<float> NavRail::highlightFor (int index) const
{
    return { 8.0f, (float) (logoArea + index * (itemHeight + itemGap)) + 2.0f, (float) width - 16.0f, (float) itemHeight - 4.0f };
}

void NavRail::timerCallback()
{
    if (! highlightY.step (0.3f))
        stopTimer();
    repaint();
}

void NavRail::paint (juce::Graphics& g)
{
    g.fillAll (Colours::sidebar);
    g.setColour (Colours::outline);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());

    // Logo: gradient tile with an "S".
    auto logo = juce::Rectangle<float> (30.0f, 30.0f).withCentre ({ (float) width * 0.5f, 32.0f });
    g.setGradientFill (juce::ColourGradient (Colours::accent, logo.getX(), logo.getY(), Colours::midi, logo.getRight(), logo.getBottom(), false));
    g.fillRoundedRectangle (logo, 9.0f);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (16.0f).withStyle ("Bold"));
    g.drawText ("S", logo, juce::Justification::centred);

    if (selected.isNotEmpty() && std::any_of (items.begin(), items.end(), [this] (const Item& i) { return i.id == selected; }))
    {
        auto h = highlightFor (0).withY (highlightY.current);
        g.setColour (Colours::accentSoft);
        g.fillRoundedRectangle (h, Radius::lg);
        g.setColour (Colours::accent);
        g.fillRoundedRectangle (juce::Rectangle<float> (3.0f, 18.0f).withCentre ({ 2.0f, h.getCentreY() }), 1.5f);
    }
}

void NavRail::resized()
{
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds (highlightFor (i).withX (0.0f).withWidth ((float) width).toNearestInt());
    settingsButton.setBounds (juce::Rectangle<int> (40, 40).withCentre ({ width / 2, getHeight() - 32 }));
    for (int i = 0; i < (int) items.size(); ++i)
        if (items[(size_t) i].id == selected)
            highlightY.snap (highlightFor (i).getY());
}

} // namespace sonidus
