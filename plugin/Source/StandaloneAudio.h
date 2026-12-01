#pragma once

#include <juce_core/juce_core.h>

namespace sonidus
{

/** Standalone app only: makes sure an audio *output* is open so the Studio can be heard.

    Windows Audio (WASAPI) can list endpoints without a name (seen with a Behringer UMC404HD), and
    JUCE then opens no output at all - only the default microphone. When that happens this opens
    the first output that does have a name (skipping S/PDIF), and DirectSound as a last resort.
    Inputs are never opened: Sonidus doesn't record.

    Returns the output in use, or an empty string with `problem` set when there is none.
    Does nothing (returns an empty string) inside a plugin host.
*/
juce::String ensureStandaloneAudioOutput (juce::String& problem);

struct AudioOutputChoice
{
    juce::String type, name;
    juce::String label() const { return name + "  (" + type + ")"; }
};

/** Outputs the standalone app can open (empty in a plugin host). */
std::vector<AudioOutputChoice> listStandaloneOutputs();
/** The output currently open, if any. */
AudioOutputChoice currentStandaloneOutput();
bool selectStandaloneOutput (const AudioOutputChoice&, juce::String& error);

} // namespace sonidus
