#pragma once

#include "Utf8.h"
#include "I18n.h"

namespace sonidus::noteinstruments
{
/** The pitched instruments of the engine's "notes2midi" job (its "instrument" option), and how stems and MIDI
    outputs map onto them. Shared by the Notes panel, the Studio, the library and the job list. */

/** Job title in the library / job list: "Guitarra → MIDI". `sourceName` (the transcribed file's name, if known)
    tells lead from backing vocals. */
inline juce::String toolLabel (const juce::String& instrument, const juce::String& sourceName = {})
{
    if (instrument == "bass")   return tr ("Bass → MIDI");
    if (instrument == "guitar") return tr ("Guitar → MIDI");
    if (instrument == "other")  return tr ("Other → MIDI");
    if (instrument == "vocals")
        return sourceName.endsWithIgnoreCase ("Backing Vocals") ? tr ("Backing vocals → MIDI")
             : sourceName.endsWithIgnoreCase ("Lead Vocals")    ? tr ("Lead vocals → MIDI")
                                                                 : tr ("Vocals → MIDI");
    return tr ("Keys → MIDI");
}

/** Which instrument transcribes a separated stem of this name ("→ MIDI" in the Studio); empty if none. */
inline juce::String forStem (const juce::String& stemName)
{
    if (stemName.equalsIgnoreCase ("Piano"))  return "keys";
    if (stemName.equalsIgnoreCase ("Bass"))   return "bass";
    if (stemName.equalsIgnoreCase ("Guitar")) return "guitar";
    if (stemName.equalsIgnoreCase ("Other"))  return "other";
    if (stemName.equalsIgnoreCase ("Vocals") || stemName.equalsIgnoreCase ("Lead Vocals")
        || stemName.equalsIgnoreCase ("Backing Vocals"))
        return "vocals";
    return {};
}

/** Stems to offer from the library for an instrument. Synth / organ parts often land in "Other", so keys lists it too. */
inline juce::StringArray stemsFor (const juce::String& instrument)
{
    if (instrument == "bass")   return { "Bass" };
    if (instrument == "guitar") return { "Guitar" };
    if (instrument == "other")  return { "Other" };
    if (instrument == "vocals") return { "Lead Vocals", "Vocals", "Backing Vocals" };
    return { "Piano", "Other" };
}

/** What a MIDI output holds, from the engine's output label ("Lead Vocals" of "Lead Vocals MIDI (...)").
    Older "Other" transcriptions made with the keys model read as "other" too: same notes, better preset in Live. */
inline juce::String kindForLabel (const juce::String& label)
{
    auto stem = forStem (label);
    return stem.isNotEmpty() ? stem : juce::String ("keys");
}

/** Studio lane name for a transcribed stem: "MIDI Guitarra". */
inline juce::String laneName (const juce::String& label)
{
    if (label.equalsIgnoreCase ("Bass"))           return tr ("MIDI Bass");
    if (label.equalsIgnoreCase ("Guitar"))         return tr ("MIDI Guitar");
    if (label.equalsIgnoreCase ("Other"))          return tr ("MIDI Other");
    if (label.equalsIgnoreCase ("Vocals"))         return tr ("MIDI Vocals");
    if (label.equalsIgnoreCase ("Lead Vocals"))    return tr ("MIDI Lead vocals");
    if (label.equalsIgnoreCase ("Backing Vocals")) return tr ("MIDI Backing vocals");
    return tr ("MIDI ") + (label.isNotEmpty() ? label : juce::String (tr ("Keys")));
}
} // namespace sonidus::noteinstruments
