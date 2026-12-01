#include "SonidusLookAndFeel.h"
#include "Icons.h"

namespace sonidus
{

SonidusLookAndFeel::SonidusLookAndFeel()
{
   #if JUCE_WINDOWS
    setDefaultSansSerifTypefaceName ("Segoe UI");
   #endif
    setColour (juce::ResizableWindow::backgroundColourId, Colours::background);
    setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ComboBox::backgroundColourId, Colours::panelHi);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::ComboBox::outlineColourId, Colours::outline);
    setColour (juce::ComboBox::arrowColourId, Colours::textDim);
    setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    setColour (juce::PopupMenu::textColourId, Colours::text);
    setColour (juce::PopupMenu::headerTextColourId, Colours::textFaint);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accentSoft);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::Slider::trackColourId, Colours::accent);
    setColour (juce::Slider::backgroundColourId, Colours::panelHi);
    setColour (juce::Slider::thumbColourId, juce::Colours::white);
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxBackgroundColourId, Colours::panelHi);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ToggleButton::textColourId, Colours::text);
    setColour (juce::ToggleButton::tickColourId, juce::Colours::white);
    setColour (juce::ScrollBar::thumbColourId, Colours::surface4);
    setColour (juce::TooltipWindow::backgroundColourId, Colours::panelHi);
    setColour (juce::TooltipWindow::textColourId, Colours::text);
    setColour (juce::TooltipWindow::outlineColourId, Colours::outline);
    setColour (juce::TextEditor::backgroundColourId, Colours::panelHi);
    setColour (juce::TextEditor::textColourId, Colours::text);
    setColour (juce::TextEditor::outlineColourId, Colours::outline);
    setColour (juce::TextEditor::focusedOutlineColourId, Colours::accent);
    setColour (juce::TextEditor::highlightColourId, Colours::accent.withAlpha (0.35f));
    setColour (juce::CaretComponent::caretColourId, Colours::accentText);
    setColour (juce::AlertWindow::backgroundColourId, Colours::panel);
    setColour (juce::AlertWindow::textColourId, Colours::text);
    setColour (juce::AlertWindow::outlineColourId, Colours::outline);
}

void SonidusLookAndFeel::installDefaultFont()
{
   #if JUCE_WINDOWS
    juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypefaceName ("Segoe UI");
   #endif
}

//==============================================================================
void SonidusLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                               bool isHighlighted, bool isDown)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto radius = juce::jmin (Radius::md, r.getHeight() * 0.5f);
    auto variant = b.getProperties()["variant"].toString();
    auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : bg;
    if (variant == "primary" && ! b.getToggleState())
        c = Colours::accent;

    if (variant == "ghost" || (variant == "subtle" && ! b.getToggleState()))
    {
        if (variant == "ghost")
        {
            g.setColour (Colours::outline.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
            g.drawRoundedRectangle (r, radius, 1.0f);
        }
        if (b.isEnabled() && (isHighlighted || isDown))
        {
            g.setColour (Colours::text.withAlpha (isDown ? 0.10f : 0.06f));
            g.fillRoundedRectangle (r, radius);
        }
        return;
    }

    if (! b.isEnabled())
        c = c.withMultipliedAlpha (0.4f);
    else if (isDown)
        c = c.darker (0.15f);
    else if (isHighlighted)
        c = c.brighter (0.10f);

    if (c == Colours::accent || variant == "primary")
    {
        // A faint top-to-bottom sheen makes primary actions read as raised.
        g.setGradientFill (juce::ColourGradient (c.brighter (0.08f), 0, r.getY(), c.darker (0.06f), 0, r.getBottom(), false));
    }
    else
    {
        g.setColour (c);
    }
    g.fillRoundedRectangle (r, radius);
}

void SonidusLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    auto font = getTextButtonFont (b, b.getHeight());
    auto colour = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                      .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f);
    auto variant = b.getProperties()["variant"].toString();
    if (variant == "subtle" && ! b.getToggleState() && ! b.isOver())
        colour = colour.withMultipliedAlpha (0.75f);

    auto area = b.getLocalBounds().toFloat();
    auto icon = b.getProperties()["icon"].toString();
    auto text = b.getButtonText();
    auto iconSize = juce::jmin (18.0f, area.getHeight() * 0.56f);

    if (icon.isNotEmpty() && Icons::exists (icon))
    {
        if (text.isEmpty())
        {
            Icons::draw (g, icon, area.withSizeKeepingCentre (iconSize, iconSize), colour);
            return;
        }
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, text, 0, 0);
        auto textW = ga.getBoundingBox (0, -1, true).getWidth();
        auto total = juce::jmin (area.getWidth() - 12.0f, iconSize + 7.0f + textW);
        auto content = area.withSizeKeepingCentre (total, area.getHeight());
        Icons::draw (g, icon, content.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize), colour);
        content.removeFromLeft (7.0f);
        g.setColour (colour);
        g.setFont (font);
        g.drawText (text, content, juce::Justification::centredLeft, true);
        return;
    }

    g.setColour (colour);
    g.setFont (font);
    g.drawFittedText (text, b.getLocalBounds().reduced (6, 2), juce::Justification::centred, 1, 0.9f);
}

juce::Font SonidusLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::FontOptions (juce::jmin (13.5f, (float) buttonHeight * 0.48f)).withStyle ("Bold");
}

void SonidusLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool isHighlighted, bool isDown)
{
    if (! (bool) b.getProperties()["switch"])
    {
        LookAndFeel_V4::drawToggleButton (g, b, isHighlighted, isDown);
        return;
    }
    // Switch: a pill track with a sliding knob, then the label.
    auto r = b.getLocalBounds().toFloat();
    auto track = r.removeFromLeft (34.0f).withSizeKeepingCentre (34.0f, 20.0f);
    auto on = b.getToggleState();
    auto alpha = b.isEnabled() ? 1.0f : 0.45f;
    g.setColour ((on ? Colours::accent : Colours::surface4).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (track, 10.0f);
    auto knob = track.reduced (3.0f).withWidth (14.0f);
    if (on)
        knob.setX (track.getRight() - 17.0f);
    g.setColour (juce::Colours::white.withAlpha (alpha * (isHighlighted ? 1.0f : 0.92f)));
    g.fillEllipse (knob);

    r.removeFromLeft (10.0f);
    g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (alpha));
    g.setFont (Type::body());
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), juce::Justification::centredLeft, 2, 0.9f);
}

//==============================================================================
void SonidusLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int,
                                       juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) width, (float) height).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).brighter (box.isMouseOver (true) ? 0.05f : 0.0f));
    g.fillRoundedRectangle (r, Radius::md);
    g.setColour (box.hasKeyboardFocus (true) ? Colours::accent : Colours::outline);
    g.drawRoundedRectangle (r, Radius::md, 1.0f);

    juce::Path arrow;
    auto cx = (float) width - 16.0f, cy = (float) height * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 1.0f : 0.3f));
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font SonidusLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return juce::FontOptions (14.0f);
}

void SonidusLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void SonidusLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                           float, float, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0, 0, style, s);
        return;
    }
    auto cy = (float) y + (float) height * 0.5f;
    auto track = juce::Rectangle<float> ((float) x, cy - 2.0f, (float) width, 4.0f);
    g.setColour (Colours::panelHi.brighter (0.1f));
    g.fillRoundedRectangle (track, 2.0f);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle (track.withRight (sliderPos), 2.0f);
    auto knob = juce::Rectangle<float> (s.isMouseOverOrDragging() ? 15.0f : 13.0f, s.isMouseOverOrDragging() ? 15.0f : 13.0f)
                    .withCentre ({ sliderPos, cy });
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (knob.translated (0.0f, 1.0f));
    g.setColour (juce::Colours::white);
    g.fillEllipse (knob);
}

void SonidusLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                                      bool ticked, bool isEnabled, bool, bool)
{
    auto r = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
    g.setColour (ticked ? Colours::accent : Colours::panelHi);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (ticked ? Colours::accent : Colours::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    if (ticked)
    {
        juce::Path tick;
        tick.startNewSubPath (r.getX() + r.getWidth() * 0.25f, r.getCentreY());
        tick.lineTo (r.getX() + r.getWidth() * 0.43f, r.getBottom() - r.getHeight() * 0.28f);
        tick.lineTo (r.getRight() - r.getWidth() * 0.22f, r.getY() + r.getHeight() * 0.3f);
        g.setColour (juce::Colours::white.withAlpha (isEnabled ? 1.0f : 0.5f));
        g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

//==============================================================================
void SonidusLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::outline);
    g.drawRect (0, 0, width, height, 1);
}

void SonidusLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                            bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                            const juce::String& text, const juce::String& shortcutKeyText,
                                            const juce::Drawable* icon, const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour (Colours::outline);
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 1));
        return;
    }
    auto r = area.reduced (4, 1);
    if (isHighlighted && isActive)
    {
        g.setColour (Colours::accentSoft);
        g.fillRoundedRectangle (r.toFloat(), Radius::sm);
    }
    auto colour = textColour != nullptr ? *textColour : Colours::text;
    if (! isActive)
        colour = Colours::textFaint;

    auto content = r.reduced (10, 0);
    auto iconArea = content.removeFromLeft (20);
    if (icon != nullptr)
        icon->drawWithin (g, iconArea.toFloat().withSizeKeepingCentre (16, 16), juce::RectanglePlacement::centred, 1.0f);
    else if (isTicked)
        Icons::draw (g, "check", iconArea.toFloat().withSizeKeepingCentre (14, 14), Colours::accentText);
    content.removeFromLeft (6);

    if (hasSubMenu)
        Icons::draw (g, "right", content.removeFromRight (14).toFloat().withSizeKeepingCentre (12, 12), Colours::textDim);

    g.setFont (getPopupMenuFont());
    if (shortcutKeyText.isNotEmpty())
    {
        g.setColour (Colours::textFaint);
        g.setFont (Type::small());
        g.drawText (shortcutKeyText, content.removeFromRight (90), juce::Justification::centredRight);
        g.setFont (getPopupMenuFont());
    }
    g.setColour (colour);
    g.drawFittedText (text, content, juce::Justification::centredLeft, 1);
}

void SonidusLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area,
                                                     const juce::String& text)
{
    g.setColour (Colours::textFaint);
    g.setFont (Type::caption());
    g.drawText (text, area.reduced (14, 0).withTrimmedTop (4), juce::Justification::centredLeft);
}

juce::Font SonidusLookAndFeel::getPopupMenuFont()
{
    return juce::FontOptions (14.0f);
}

void SonidusLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height,
                                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                                        bool isMouseOver, bool isMouseDown)
{
    juce::Rectangle<int> thumb;
    if (isScrollbarVertical)
        thumb = { x, thumbStartPosition, width, thumbSize };
    else
        thumb = { thumbStartPosition, y, thumbSize, height };
    auto t = thumb.toFloat().reduced (isScrollbarVertical ? 2.0f : 0.0f, isScrollbarVertical ? 0.0f : 2.0f);
    g.setColour (bar.findColour (juce::ScrollBar::thumbColourId).brighter (isMouseDown ? 0.3f : isMouseOver ? 0.15f : 0.0f));
    g.fillRoundedRectangle (t, juce::jmin (t.getWidth(), t.getHeight()) * 0.5f);
}

void SonidusLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, (float) width, (float) height), Radius::md);
}

void SonidusLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    if (! e.isEnabled())
        return;
    auto focused = e.hasKeyboardFocus (true) && ! e.isReadOnly();
    g.setColour (e.findColour (focused ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (juce::Rectangle<float> (0, 0, (float) width, (float) height).reduced (0.5f), Radius::md,
                            focused ? 1.5f : 1.0f);
}

juce::Rectangle<int> SonidusLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                           juce::Rectangle<int> parentArea)
{
    juce::TextLayout tl;
    juce::AttributedString s;
    s.append (tipText, Type::small(), Colours::text);
    tl.createLayoutWithBalancedLineLengths (s, 320.0f);
    auto w = (int) (tl.getWidth() + 20.0f), h = (int) (tl.getHeight() + 12.0f);
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
        .constrainedWithin (parentArea);
}

void SonidusLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    auto r = juce::Rectangle<float> (0, 0, (float) width, (float) height);
    g.setColour (Colours::panelHi);
    g.fillRoundedRectangle (r, Radius::sm);
    g.setColour (Colours::outline.brighter (0.1f));
    g.drawRoundedRectangle (r.reduced (0.5f), Radius::sm, 1.0f);
    juce::AttributedString s;
    s.append (text, Type::small(), Colours::text);
    s.setJustification (juce::Justification::centredLeft);
    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths (s, 320.0f);
    tl.draw (g, r.reduced (10.0f, 6.0f));
}

} // namespace sonidus
