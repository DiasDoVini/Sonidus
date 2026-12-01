#pragma once

#include "SonidusLookAndFeel.h"
#include "Icons.h"

namespace sonidus
{

/** Small building blocks of the design system (see docs/ui-redesign/README.md). */
namespace Paint
{
    /** A raised surface: panel fill, 1 px outline, Radius::lg corners. `hover` lifts it a little. */
    void card (juce::Graphics&, juce::Rectangle<float>, bool hover = false, juce::Colour border = Colours::outline);

    /** Rounded progress track with an accent gradient fill (progress 0..1). */
    void progress (juce::Graphics&, juce::Rectangle<float>, float progress, juce::Colour = Colours::accent);

    /** UPPERCASE section label. */
    void caption (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                  juce::Justification = juce::Justification::centredLeft, juce::Colour = Colours::textFaint);

    /** A keyboard key hint ("Ctrl K"), right-aligned in `area`; returns the width used. */
    int kbd (juce::Graphics&, const juce::String&, juce::Rectangle<int> area, juce::Colour = Colours::textFaint);

    /** Icon in a soft tinted rounded square (action rows, cards). */
    void iconTile (juce::Graphics&, const juce::String& icon, juce::Rectangle<float>, juce::Colour tint);

    /** Centred icon + title + body, for empty pages and lists. */
    void emptyState (juce::Graphics&, juce::Rectangle<int>, const juce::String& icon, const juce::String& title,
                     const juce::String& body);

    /** "Em breve"-style badge, returns its width. */
    int badge (juce::Graphics&, const juce::String&, juce::Rectangle<int> area, juce::Colour fill, juce::Colour text);

    int textWidth (const juce::String&, const juce::FontOptions&);

    /** Uppercase that also handles Portuguese accents. */
    juce::String upper (const juce::String&);
}

/** A rounded label: status ("✓ 13 stems"), facts ("116 BPM") or a clickable shortcut ("Bateria → MIDI").
    Clickable when onClick is set. */
class Chip : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Style { neutral, ok, accent, midi, outline, warn };

    Chip (juce::String text = {}, Style = Style::neutral, juce::String icon = {});

    void setText (const juce::String&);
    void setStyle (Style);
    void setDot (juce::Colour c) { dot = c; repaint(); }
    juce::String getText() const { return text; }

    std::function<void()> onClick;

    int getIdealWidth() const;
    static constexpr int height = 24;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    static void paintChip (juce::Graphics&, juce::Rectangle<float>, const juce::String& text, Style, bool hover,
                           const juce::String& icon = {}, juce::Colour dot = {});
    static int idealWidth (const juce::String& text, bool hasIcon, bool hasDot);

private:
    juce::String text, icon;
    Style style;
    juce::Colour dot;
};

/** A value that eases towards a target; call step() from a timer and repaint while it returns true. */
struct Smoothed
{
    float current = 0.0f, target = 0.0f;
    void snap (float v) { current = target = v; }
    bool step (float rate = 0.22f)
    {
        if (std::abs (target - current) < 0.002f)
        {
            current = target;
            return false;
        }
        current += (target - current) * rate;
        return true;
    }
};

/** Short fade-in when a page or overlay appears. */
void fadeIn (juce::Component&, int milliseconds = 140);

/** Human date for lists: "hoje 12:43", "ontem 09:10", "15/10/2026". */
juce::String friendlyDate (double secondsSinceEpoch);

} // namespace sonidus
