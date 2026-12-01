#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Utf8.h"

namespace sonidus
{

/** Design tokens. Colours are named by role; the first block keeps the names the panels already use. */
namespace Colours
{
    // Surfaces, darkest to lightest.
    inline const juce::Colour background  { 0xff0f1115 }; // window
    inline const juce::Colour sidebar     { 0xff141820 }; // rail, status bar, lane headers
    inline const juce::Colour panel       { 0xff181c24 }; // cards
    inline const juce::Colour panelHi     { 0xff232933 }; // controls on a card (buttons, fields)
    inline const juce::Colour outline     { 0xff2a313c }; // borders, dividers
    inline const juce::Colour text        { 0xffeef0f4 };
    inline const juce::Colour textDim     { 0xff9aa3b2 };
    inline const juce::Colour accent      { 0xff8b6cff };
    inline const juce::Colour accentDim   { 0xff4a3a8c };
    inline const juce::Colour ok          { 0xff2dd4a7 };
    inline const juce::Colour warn        { 0xfff5b942 };
    inline const juce::Colour error       { 0xffff5f6d };
    inline const juce::Colour midi        { 0xff4cc3ff };

    inline const juce::Colour surface4    { 0xff2d3441 }; // hover on panelHi
    inline const juce::Colour textFaint   { 0xff687182 }; // captions, hints
    inline const juce::Colour accentText  { 0xffb3a0ff }; // accent-coloured text on dark surfaces
    inline const juce::Colour accentSoft  { 0xff221d3a }; // selected item background
    inline const juce::Colour selection   { 0xff1d2130 }; // selected lane header
}

/** Spacing scale (px). Layouts use these instead of ad-hoc numbers. */
namespace Space
{
    constexpr int xs = 4, sm = 8, md = 12, lg = 16, xl = 24, xxl = 32;
}

/** Corner radii (px). */
namespace Radius
{
    constexpr float sm = 6.0f, md = 8.0f, lg = 12.0f, xl = 16.0f;
}

/** Type scale. Segoe UI on Windows (set by SonidusLookAndFeel::installDefaultFont). */
namespace Type
{
    inline juce::FontOptions caption()  { return juce::FontOptions (11.0f).withStyle ("Bold"); } // UPPERCASE labels
    inline juce::FontOptions small()    { return juce::FontOptions (12.5f); }
    inline juce::FontOptions body()     { return juce::FontOptions (14.0f); }
    inline juce::FontOptions strong()   { return juce::FontOptions (14.0f).withStyle ("Bold"); }
    inline juce::FontOptions subtitle() { return juce::FontOptions (15.5f).withStyle ("Bold"); }
    inline juce::FontOptions title()    { return juce::FontOptions (18.0f).withStyle ("Bold"); }
    inline juce::FontOptions headline() { return juce::FontOptions (24.0f).withStyle ("Bold"); }
}

/** Shared look. Buttons understand two properties (set with getProperties().set (...)):
      "icon"    - an Icons name drawn before the text (or alone when the text is empty)
      "variant" - "primary" (accent), "ghost" (outline only), "subtle" (no background until hovered)
    Toggle buttons with the property "switch" = true draw as a switch. */
class SonidusLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SonidusLookAndFeel();

    /** Makes Segoe UI the default sans-serif for all text drawn by this plugin (JUCE resolves default fonts
        through the default look-and-feel, not the component's). */
    static void installDefaultFont();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isHighlighted, bool isDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isHighlighted, bool isDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool isHighlighted, bool isDown) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;

    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h,
                      bool ticked, bool isEnabled, bool isMouseOverButton, bool isButtonDown) override;

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon,
                            const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>& area, const juce::String&) override;
    juce::Font getPopupMenuFont() override;
    int getPopupMenuBorderSize() override { return 6; }

    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;

    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
};

} // namespace sonidus
