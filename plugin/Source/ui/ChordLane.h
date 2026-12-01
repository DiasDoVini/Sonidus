#pragma once

#include "../SongAnalysis.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

class StudioView;

/** Strip under the Studio's time ruler: bar lines from the beat grid and the chords, aligned with the lanes.
    Click a chord to jump there. Without an analysis it offers to run one. */
class ChordLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ChordLane (StudioView&);

    void setAnalysis (const SongAnalysis* a) { analysis = a; repaint(); }
    /** "Analisando…" while a job for this song runs. */
    void setPending (bool p) { if (p != pending) { pending = p; repaint(); } }

    std::function<void()> onAnalyze;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    static constexpr int height = 30;

private:
    juce::Rectangle<int> analyzeButtonArea() const;

    StudioView& view;
    const SongAnalysis* analysis = nullptr;
    bool pending = false;
};

} // namespace sonidus
