// "Treat audio": the AI/DSP cleanup tool page (placeholder id audio_fx) and the lane FX editor in the Studio.
// Registered from here so the editor needs no changes (see docs/ui-redesign/README.md).

#include "Actions.h"
#include "I18n.h"
#include "EnhancePanel.h"

namespace sonidus
{

static ActionRegistry::Registration audioFxRegistration ([] (ActionRegistry& r, ActionHost& host)
{
    auto* h = &host;

    // Lane FX "Aplicar" renders a file and asks the engine to register it as a derived lane.
    host.getStudio().onSubmit = [h] (const juce::String& type, const juce::File& f, const juce::var& o) { h->submit (type, f, o); };

    {
        Action a;
        a.id = "audio_fx";
        a.label = tr ("Treat audio");
        a.description = tr ("Noise (AI on vocals), room reverb, bleed, clicks and loudness");
        a.icon = "spark";
        a.colour = Colours::ok;
        a.group = tr ("Build the VS");
        a.order = 30;
        a.contextLabel = tr ("Clean audio: noise, reverb, bleed");
        a.forLane = [] (const ActionContext& c) { return c.isAudioLane(); };
        a.run = [h] (const ActionContext& c)
        {
            h->openPage ("audio_fx", c.isAudioLane() ? c.lane->file : juce::File());
        };

        auto page = std::make_unique<EnhancePanel> (host.getSettings(), host.getHistory());
        auto* p = page.get();
        p->onProcess = [h] (const juce::File& f, const juce::var& o) { h->submit ("enhance", f, o); };
        a.pageHeight = EnhancePanel::preferredHeight;
        a.setPageFile = [p] (const juce::File& f) { p->setFile (f); };
        r.add (std::move (a), std::move (page));
    }
    {
        Action a;
        a.id = "lane_fx";
        a.label = tr ("Track effects");
        a.description = tr ("EQ, compressor, reverb, delay and presets, heard instantly; \"Apply\" creates a new track");
        a.icon = "wave";
        a.colour = Colours::ok;
        a.group = tr ("Build the VS");
        a.order = 31;
        a.contextLabel = tr ("Treat audio: EQ, compressor, reverb");
        a.key = juce::KeyPress ('f');
        a.forLane = [] (const ActionContext& c) { return c.isAudioLane(); };
        a.run = [h] (const ActionContext& c)
        {
            if (c.isAudioLane())
                h->getStudio().toggleFx (c.laneIndex);
        };
        r.add (std::move (a));
    }
});

} // namespace sonidus
