// "Tratar áudio": the AI/DSP cleanup tool page (placeholder id audio_fx) and the lane FX editor in the Estúdio.
// Registered from here so the editor needs no changes (see docs/ui-redesign/README.md).

#include "Actions.h"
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
        a.label = "Tratar áudio"_u;
        a.description = "Ruído (IA em vozes), reverb da sala, vazamento, cliques e loudness"_u;
        a.icon = "spark";
        a.colour = Colours::ok;
        a.group = "Montar o VS";
        a.order = 30;
        a.contextLabel = "Limpar áudio: ruído, reverb, vazamento"_u;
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
        a.label = "Efeitos da pista"_u;
        a.description = "EQ, compressor, reverb, delay e presets, ouvidos na hora; \"Aplicar\" cria uma nova pista"_u;
        a.icon = "wave";
        a.colour = Colours::ok;
        a.group = "Montar o VS";
        a.order = 31;
        a.contextLabel = "Tratar áudio: EQ, compressor, reverb"_u;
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
