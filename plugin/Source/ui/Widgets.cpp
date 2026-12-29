#include "Widgets.h"
#include "I18n.h"

namespace sonidus
{

namespace Paint
{

int textWidth (const juce::String& text, const juce::FontOptions& font)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (font, text, 0, 0);
    return (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth());
}

void card (juce::Graphics& g, juce::Rectangle<float> r, bool hover, juce::Colour border)
{
    r = r.reduced (0.5f);
    g.setColour (hover ? Colours::panel.brighter (0.04f) : Colours::panel);
    g.fillRoundedRectangle (r, Radius::lg);
    g.setColour (hover && border == Colours::outline ? Colours::surface4 : border);
    g.drawRoundedRectangle (r, Radius::lg, 1.0f);
}

void progress (juce::Graphics& g, juce::Rectangle<float> r, float p, juce::Colour c)
{
    auto radius = r.getHeight() * 0.5f;
    g.setColour (Colours::panelHi);
    g.fillRoundedRectangle (r, radius);
    p = juce::jlimit (0.0f, 1.0f, p);
    if (p <= 0.0f)
        return;
    auto fill = r.withWidth (juce::jmax (r.getHeight(), r.getWidth() * p));
    g.setGradientFill (juce::ColourGradient (c, fill.getX(), 0, c.brighter (0.35f), fill.getRight(), 0, false));
    g.fillRoundedRectangle (fill, radius);
}

juce::String upper (const juce::String& s)
{
    // String::toUpperCase only knows ASCII on Windows: "Ações" would become "AçõES".
    static const juce::String lower = juce::String::fromUTF8 ("áàâãäéèêëíìîïóòôõöúùûüç");
    static const juce::String upperChars = juce::String::fromUTF8 ("ÁÀÂÃÄÉÈÊËÍÌÎÏÓÒÔÕÖÚÙÛÜÇ");
    juce::String out;
    for (auto ch : s)
    {
        auto i = lower.indexOfChar (ch);
        out << (i >= 0 ? upperChars[i] : juce::CharacterFunctions::toUpperCase (ch));
    }
    return out;
}

void caption (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, juce::Justification j, juce::Colour c)
{
    g.setColour (c);
    g.setFont (Type::caption());
    g.drawText (upper (text), area, j, true);
}

int kbd (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, juce::Colour c)
{
    auto font = juce::FontOptions (10.5f).withStyle ("Bold");
    auto w = textWidth (text, font) + 10;
    auto r = area.removeFromRight (w).withSizeKeepingCentre (w, 17).toFloat();
    g.setColour (c.withAlpha (0.5f));
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (c);
    g.setFont (font);
    g.drawText (text, r, juce::Justification::centred);
    return w;
}

void iconTile (juce::Graphics& g, const juce::String& icon, juce::Rectangle<float> r, juce::Colour tint)
{
    g.setColour (tint.withAlpha (0.16f));
    g.fillRoundedRectangle (r, juce::jmin (Radius::md, r.getHeight() * 0.3f));
    auto s = r.getHeight() * 0.58f;
    Icons::draw (g, icon, r.withSizeKeepingCentre (s, s), tint.brighter (0.15f));
}

void emptyState (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& icon, const juce::String& title,
                 const juce::String& body)
{
    auto block = area.withSizeKeepingCentre (juce::jmin (460, area.getWidth() - 40), 170);
    auto tile = block.removeFromTop (56).withSizeKeepingCentre (56, 56).toFloat();
    g.setColour (Colours::panelHi);
    g.fillRoundedRectangle (tile, Radius::xl);
    Icons::draw (g, icon, tile.withSizeKeepingCentre (26, 26), Colours::textDim);
    block.removeFromTop (Space::lg);
    g.setColour (Colours::text);
    g.setFont (Type::subtitle());
    g.drawText (title, block.removeFromTop (24), juce::Justification::centred, true);
    block.removeFromTop (Space::xs);
    g.setColour (Colours::textDim);
    g.setFont (Type::body());
    g.drawFittedText (body, block, juce::Justification::centredTop, 3);
}

int badge (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, juce::Colour fill, juce::Colour textColour)
{
    auto font = juce::FontOptions (10.5f).withStyle ("Bold");
    auto w = textWidth (text, font) + 12;
    auto r = area.removeFromRight (w).withSizeKeepingCentre (w, 18).toFloat();
    g.setColour (fill);
    g.fillRoundedRectangle (r, 9.0f);
    g.setColour (textColour);
    g.setFont (font);
    g.drawText (text, r, juce::Justification::centred);
    return w;
}

} // namespace Paint

//==============================================================================
namespace
{
    struct ChipColours { juce::Colour fill, text, border; };

    ChipColours coloursFor (Chip::Style s)
    {
        switch (s)
        {
            case Chip::Style::ok:      return { Colours::ok.withAlpha (0.14f), Colours::ok, {} };
            case Chip::Style::accent:  return { Colours::accent.withAlpha (0.18f), Colours::accentText, {} };
            case Chip::Style::midi:    return { Colours::midi.withAlpha (0.14f), Colours::midi, {} };
            case Chip::Style::warn:    return { Colours::warn.withAlpha (0.14f), Colours::warn, {} };
            case Chip::Style::outline: return { {}, Colours::textDim, Colours::surface4 };
            case Chip::Style::neutral:
            default:                   return { Colours::panelHi, Colours::text, {} };
        }
    }

    const juce::FontOptions chipFont() { return juce::FontOptions (12.5f); }
}

Chip::Chip (juce::String t, Style s, juce::String i) : text (std::move (t)), icon (std::move (i)), style (s) {}

void Chip::setText (const juce::String& t)
{
    if (t != text)
    {
        text = t;
        repaint();
    }
}

void Chip::setStyle (Style s)
{
    style = s;
    repaint();
}

int Chip::idealWidth (const juce::String& text, bool hasIcon, bool hasDot)
{
    return Paint::textWidth (text, chipFont()) + 22 + (hasIcon ? 18 : 0) + (hasDot ? 13 : 0);
}

int Chip::getIdealWidth() const
{
    return idealWidth (text, icon.isNotEmpty(), ! dot.isTransparent());
}

void Chip::paintChip (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, Style style, bool hover,
                      const juce::String& icon, juce::Colour dot)
{
    auto c = coloursFor (style);
    auto radius = r.getHeight() * 0.5f;
    if (! c.fill.isTransparent())
    {
        g.setColour (hover ? c.fill.brighter (0.25f).withMultipliedAlpha (1.4f) : c.fill);
        g.fillRoundedRectangle (r, radius);
    }
    if (! c.border.isTransparent())
    {
        const float dashes[] = { 3.0f, 3.0f };
        juce::Path outline, dashed;
        outline.addRoundedRectangle (r.reduced (0.5f), radius);
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (hover ? Colours::accent : c.border);
        g.fillPath (dashed);
    }
    auto content = r.reduced (11.0f, 0.0f);
    if (! dot.isTransparent())
    {
        g.setColour (dot);
        g.fillEllipse (content.removeFromLeft (7.0f).withSizeKeepingCentre (7.0f, 7.0f));
        content.removeFromLeft (6.0f);
    }
    auto textColour = hover && style == Style::outline ? Colours::text : c.text;
    if (icon.isNotEmpty())
    {
        Icons::draw (g, icon, content.removeFromLeft (13.0f).withSizeKeepingCentre (13.0f, 13.0f), textColour);
        content.removeFromLeft (5.0f);
    }
    g.setColour (textColour);
    g.setFont (chipFont());
    g.drawText (text, content, juce::Justification::centredLeft, true);
}

void Chip::paint (juce::Graphics& g)
{
    paintChip (g, getLocalBounds().toFloat(), text, style, onClick != nullptr && isMouseOver(), icon, dot);
}

void Chip::mouseUp (const juce::MouseEvent& e)
{
    if (onClick && e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()))
        onClick();
}

//==============================================================================
void fadeIn (juce::Component& c, int ms)
{
    c.setAlpha (0.0f);
    juce::Desktop::getInstance().getAnimator().animateComponent (&c, c.getBounds(), 1.0f, ms, false, 1.0, 0.4);
}

juce::String friendlyDate (double seconds)
{
    if (seconds <= 0)
        return {};
    juce::Time t ((juce::int64) (seconds * 1000.0));
    auto now = juce::Time::getCurrentTime();
    auto dayStart = juce::Time (now.getYear(), now.getMonth(), now.getDayOfMonth(), 0, 0);
    if (t >= dayStart)
        return tr ("today ") + t.formatted ("%H:%M");
    if (t >= dayStart - juce::RelativeTime::days (1))
        return tr ("yesterday ") + t.formatted ("%H:%M");
    return t.formatted ("%d/%m/%Y");
}

} // namespace sonidus
