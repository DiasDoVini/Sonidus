#include "ChordLane.h"
#include "StudioView.h"

namespace sonidus
{

ChordLane::ChordLane (StudioView& v) : view (v) {}

juce::Rectangle<int> ChordLane::analyzeButtonArea() const
{
    return { 8, 3, 300, getHeight() - 6 };
}

void ChordLane::paint (juce::Graphics& g)
{
    g.fillAll (Colours::sidebar.darker (0.15f));
    g.setColour (Colours::outline);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    const bool hasData = analysis != nullptr && (analysis->hasRhythm() || analysis->hasChords());
    if (! hasData)
    {
        auto r = analyzeButtonArea();
        g.setFont (juce::FontOptions (12.5f));
        if (pending)
        {
            g.setColour (Colours::textDim);
            g.drawText ("Analisando BPM, tom e acordes…"_u, r.withTrimmedLeft (4), juce::Justification::centredLeft);
            return;
        }
        if (! onAnalyze)
            return;
        g.setColour (Colours::panelHi);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (Colours::accent);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
        g.setColour (Colours::text);
        g.drawText ("Descobrir BPM, tom e acordes desta música"_u, r, juce::Justification::centred);
        return;
    }

    const auto& a = *analysis;
    const float h = (float) getHeight();

    // Beat ticks when there is room, bar lines with numbers always.
    const double beatLen = a.bpm > 0 ? 60.0 / a.bpm : 0.5;
    const bool showBeats = beatLen * (view.timeToX (1.0) - view.timeToX (0.0)) >= 7.0;
    if (showBeats)
    {
        g.setColour (Colours::outline.withAlpha (0.6f));
        for (auto t : a.beats)
        {
            auto x = (float) view.timeToX (t);
            if (x >= 0 && x < (float) getWidth())
                g.drawVerticalLine ((int) x, h - 5.0f, h - 1.0f);
        }
    }
    const double barPx = beatLen * a.beatsPerBar * (view.timeToX (1.0) - view.timeToX (0.0));
    const int labelEvery = barPx >= 26 ? 1 : barPx >= 13 ? 2 : barPx >= 6 ? 4 : 8;
    g.setFont (juce::FontOptions (9.5f));
    for (size_t i = 0; i < a.downbeats.size(); ++i)
    {
        auto x = (float) view.timeToX (a.downbeats[i]);
        if (x < -40 || x >= (float) getWidth())
            continue;
        g.setColour (Colours::outline.brighter (0.4f));
        g.drawVerticalLine ((int) x, h - 9.0f, h - 1.0f);
        if (! a.hasChords() && i % (size_t) labelEvery == 0)
        {
            g.setColour (Colours::textDim);
            g.drawText (juce::String ((int) i + 1), (int) x + 3, 0, 40, (int) h - 4, juce::Justification::centredLeft);
        }
    }

    // Chord blocks.
    const int current = a.chordAt (view.getPlayPosition());
    for (int i = 0; i < (int) a.chords.size(); ++i)
    {
        auto& c = a.chords[(size_t) i];
        if (! c.isChord())
            continue;
        auto x0 = (float) view.timeToX (c.start), x1 = (float) view.timeToX (c.end);
        if (x1 < 0 || x0 > (float) getWidth())
            continue;
        auto box = juce::Rectangle<float> (x0 + 1.0f, 3.0f, juce::jmax (1.0f, x1 - x0 - 2.0f), h - 8.0f);
        const bool now = i == current;
        // Alternating shades: chord changes stay visible when zoomed out too far to read the names.
        g.setColour (now ? Colours::accent : (i % 2 == 0 ? Colours::panelHi : Colours::panelHi.brighter (0.18f)));
        g.fillRoundedRectangle (box, 4.0f);
        if (box.getWidth() >= 14.0f)
        {
            g.setColour (now ? juce::Colours::white : Colours::text);
            g.setFont (juce::FontOptions (12.5f).withStyle ("Bold"));
            // Keep the name visible while the chord's start is scrolled off to the left.
            auto textBox = box.withLeft (juce::jmax (box.getX(), 0.0f)).reduced (5.0f, 0.0f);
            g.drawText (c.label, textBox, juce::Justification::centredLeft, true);
        }
    }
}

void ChordLane::mouseUp (const juce::MouseEvent& e)
{
    const bool hasData = analysis != nullptr && (analysis->hasRhythm() || analysis->hasChords());
    if (! hasData)
    {
        if (! pending && onAnalyze && analyzeButtonArea().contains (e.getPosition()))
            onAnalyze();
        return;
    }
    auto t = view.xToTime (e.position.x);
    auto i = analysis->chordAt (t);
    view.seek (i >= 0 ? analysis->chords[(size_t) i].start : t);
}

void ChordLane::mouseMove (const juce::MouseEvent& e)
{
    const bool hasData = analysis != nullptr && (analysis->hasRhythm() || analysis->hasChords());
    setMouseCursor (! hasData && ! pending && onAnalyze && analyzeButtonArea().contains (e.getPosition())
                        ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (hasData)
    {
        auto i = analysis->chordAt (view.xToTime (e.position.x));
        setTooltip (i >= 0 ? analysis->chords[(size_t) i].label + "  (clique para tocar daqui)" : juce::String());
    }
}

} // namespace sonidus
