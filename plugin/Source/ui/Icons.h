#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sonidus
{

/** Line icons drawn from code, on a 24x24 grid (stroke ~2 px at that size), so they scale with the UI.

    Names: home, library, studio, queue, tools, settings, search, play, pause, stop, toStart, plus, minus,
    fit, more, upload, midi, live, folder, wave, sharp, metronome, score, export, refresh, check, close,
    left, right, up, down, spark, drums, keys, bass, voice, guitar, file, keyboard, trash. Unknown names draw nothing. */
namespace Icons
{
    void draw (juce::Graphics&, const juce::String& name, juce::Rectangle<float> area, juce::Colour,
               float strokeWidth = 2.0f); // in grid units (24 = the icon size)
    bool exists (const juce::String& name);
}

} // namespace sonidus
