#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Utf8.h"

namespace sonidus
{

namespace Colours
{
    inline const juce::Colour background  { 0xff111317 };
    inline const juce::Colour sidebar     { 0xff15181d };
    inline const juce::Colour panel       { 0xff1b1f26 };
    inline const juce::Colour panelHi     { 0xff242932 };
    inline const juce::Colour outline     { 0xff2f3540 };
    inline const juce::Colour text        { 0xffe8eaee };
    inline const juce::Colour textDim     { 0xff8c95a4 };
    inline const juce::Colour accent      { 0xff8b6cff };
    inline const juce::Colour accentDim   { 0xff4a3a8c };
    inline const juce::Colour ok          { 0xff2dd4a7 };
    inline const juce::Colour warn        { 0xfff5b942 };
    inline const juce::Colour error       { 0xffff5f6d };
    inline const juce::Colour midi        { 0xff4cc3ff };
}

class SonidusLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SonidusLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isHighlighted, bool isDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;

    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h,
                      bool ticked, bool isEnabled, bool isMouseOverButton, bool isButtonDown) override;
};

} // namespace sonidus
