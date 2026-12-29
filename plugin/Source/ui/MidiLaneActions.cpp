// Studio actions for MIDI lanes: pick the instrument a lane plays with, and hear / silence it.
#include "Actions.h"
#include "I18n.h"
#include "MidiInstruments.h"
#include "Utf8.h"

using sonidus::operator""_u;

namespace
{
    bool isMidiLane (const sonidus::ActionContext& c) { return c.lane != nullptr && c.lane->isMidi && c.laneIndex >= 0; }
}

static sonidus::ActionRegistry::Registration midiLaneActions ([] (sonidus::ActionRegistry& r, sonidus::ActionHost& host)
{
    auto* h = &host;
    {
        sonidus::Action a;
        a.id = "midi_instrument";
        a.label = sonidus::tr ("Instrument…");
        a.description = sonidus::tr ("Chooses the instrument that plays this MIDI track in the Studio (pianos, guitars, synths, drums…)");
        a.icon = "keys";
        a.colour = sonidus::Colours::midi;
        a.order = 20;
        a.forLane = isMidiLane;
        a.run = [h] (const sonidus::ActionContext& c)
        {
            if (! isMidiLane (c))
                return;
            const int index = c.laneIndex;
            juce::Component::SafePointer<sonidus::StudioView> studio (&h->getStudio());
            sonidus::instruments::buildMenu (c.lane->instrument, [studio, index] (const juce::String& id)
            {
                if (studio != nullptr)
                    studio->setTrackInstrument (index, id);
            }).showMenuAsync (juce::PopupMenu::Options()); // at the mouse: works from the panel, lane menu and Ctrl+K
        };
        r.add (std::move (a));
    }
    {
        sonidus::Action a;
        a.id = "midi_listen";
        a.label = sonidus::tr ("Listen to the MIDI");
        a.description = sonidus::tr ("Unmutes this MIDI track so you hear it with the stems");
        a.icon = "play";
        a.colour = sonidus::Colours::midi;
        a.order = 21;
        a.forLane = [] (const sonidus::ActionContext& c) { return isMidiLane (c) && c.lane->mute; };
        a.run = [h] (const sonidus::ActionContext& c) { if (isMidiLane (c)) h->getStudio().setTrackMute (c.laneIndex, false); };
        r.add (std::move (a));
    }
    {
        sonidus::Action a;
        a.id = "midi_silence";
        a.label = sonidus::tr ("Mute the MIDI");
        a.description = sonidus::tr ("Mutes this MIDI track (it doubles the stem it came from)");
        a.icon = "minus";
        a.colour = sonidus::Colours::textDim;
        a.order = 21;
        a.forLane = [] (const sonidus::ActionContext& c) { return isMidiLane (c) && ! c.lane->mute; };
        a.run = [h] (const sonidus::ActionContext& c) { if (isMidiLane (c)) h->getStudio().setTrackMute (c.laneIndex, true); };
        r.add (std::move (a));
    }
});
