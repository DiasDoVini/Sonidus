#pragma once

#include "Utf8.h"

namespace sonidus::noteinstruments
{
/** The pitched instruments of the engine's "notes2midi" job (its "instrument" option), and how stems and MIDI
    outputs map onto them. Shared by the Notes panel, the Studio, the library and the job list. */

/** Job title in the library / job list: "Guitarra → MIDI". `sourceName` (the transcribed file's name, if known)
    tells lead from backing vocals. */
inline juce::String toolLabel (const juce::String& instrument, const juce::String& sourceName = {})
{
    if (instrument == "bass")   return "Baixo → MIDI"_u;
    if (instrument == "guitar") return "Guitarra → MIDI"_u;
    if (instrument == "other")  return "Outros → MIDI"_u;
    if (instrument == "vocals")
        return sourceName.endsWithIgnoreCase ("Backing Vocals") ? "Backing vocals → MIDI"_u
             : sourceName.endsWithIgnoreCase ("Lead Vocals")    ? "Voz principal → MIDI"_u
                                                                 : "Voz → MIDI"_u;
    return "Teclado → MIDI"_u;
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
    if (label.equalsIgnoreCase ("Bass"))           return "MIDI Baixo";
    if (label.equalsIgnoreCase ("Guitar"))         return "MIDI Guitarra";
    if (label.equalsIgnoreCase ("Other"))          return "MIDI Outros";
    if (label.equalsIgnoreCase ("Vocals"))         return "MIDI Voz";
    if (label.equalsIgnoreCase ("Lead Vocals"))    return "MIDI Voz principal";
    if (label.equalsIgnoreCase ("Backing Vocals")) return "MIDI Backing vocals";
    return "MIDI " + (label.isNotEmpty() ? label : juce::String ("Teclado"));
}
} // namespace sonidus::noteinstruments
