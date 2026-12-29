#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "I18n.h"
#include "SonidusLookAndFeel.h"
#include "../Utf8.h"

namespace sonidus
{

/** The song's beat grid and sections, as written by the engine's Click e guias job ("<song> - Guias.json").
    The Studio edits the sections (and which beat is the "1") and saves them back to the same file. */
struct GuideGrid
{
    struct Section { double time; juce::String label; };

    juce::File file;
    juce::var json; // everything else in the file is kept as it was
    std::vector<double> beats, downbeats;
    std::vector<Section> sections;
    int timeSignature = 4;
    double bpm = 0.0;
    juce::String clickEntryId; // the library entry that rendered Click/Guia from this file
    bool dirty = false;        // edited since Click/Guia were rendered

    bool load (const juce::File&);
    bool save();
    double snapToBar (double t) const;
    void setDownbeat (double t);
    juce::File input() const { return juce::File (json.getProperty ("input", "").toString()); }

    static juce::StringArray standardLabels();
};

/** Lane under the Studio's ruler: one block per section, moved by dragging (snaps to bar lines), renamed or
    removed with a click, added with a right click. "Renderizar guias" re-renders Click and Guia. */
class SectionLane : public juce::Component
{
public:
    /** Maps between seconds and lane x (the area right of the track headers). */
    struct Mapping
    {
        std::function<double (double)> timeToX, xToTime;
        std::function<void (double)> seek;
    };

    SectionLane (Mapping, int headerWidth);

    void setGrid (GuideGrid*);
    std::function<void()> onRender;
    std::function<void (const juce::String&, bool)> onMessage;

    static constexpr int height = 34;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    void refreshState();

private:
    int sectionAt (float x) const;
    void showMenu (int index, double time);
    void rename (int index);
    void changed (const juce::String& message);

    Mapping map;
    int headerWidth;
    GuideGrid* grid = nullptr;
    int dragging = -1, selected = -1;
    double dragOrigin = 0.0;
    bool moved = false;
    juce::TextButton renderButton { tr ("Render guides") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SectionLane)
};

} // namespace sonidus
