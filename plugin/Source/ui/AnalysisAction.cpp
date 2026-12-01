// "BPM, tom e acordes": registers the tool (replacing the "Em breve" placeholder), the Estúdio action, the
// suggestion after a separation and the chord lane's "Descobrir" button. Engine jobs "analyze" / "chords".

#include "Actions.h"
#include "AnalysisPanel.h"

namespace sonidus
{
namespace
{

bool hasAudio (const HistoryEntry& e)
{
    for (auto& o : e.outputs)
        if (o.kind == "audio" && o.file.existsAsFile())
            return true;
    return e.source.isNotEmpty() && juce::File (e.source).existsAsFile();
}

bool alreadyAnalysed (const ActionContext& c)
{
    return c.hasDerived ("chords") || c.hasDerived ("analyze");
}

ActionRegistry::Registration registration ([] (ActionRegistry& r, ActionHost& host)
{
    auto page = std::make_unique<AnalysisPanel> (host);
    auto* panel = page.get();

    Action a;
    a.id = "bpm_key";
    a.label = "BPM, tom e acordes";
    a.description = "Andamento, tonalidade e cifra da música"_u;
    a.icon = "sharp";
    a.colour = Colours::warn;
    a.group = "Montar o VS";
    a.order = 110; // where the placeholder was
    a.page = panel;
    a.pageHeight = 0; // the results (tempo, key, chord chart) live on the page itself
    a.setPageFile = [panel] (const juce::File& f) { panel->setFile (f); };
    a.contextLabel = "Descobrir BPM, tom e acordes";
    a.key = juce::KeyPress ('b');
    a.forSong = [] (const ActionContext& c) { return c.song != nullptr && hasAudio (*c.song); };
    a.run = [&host] (const ActionContext& c)
    {
        if (c.song == nullptr || ! hasAudio (*c.song))
            return;
        AnalysisPanel::analyzeEntry (host, *c.song);
        host.notify ("Analisando BPM, tom e acordes — aparecem na faixa Acordes quando terminar"_u);
    };
    a.suggest = [] (const ActionContext& c) -> juce::String
    {
        if (c.song == nullptr || c.song->type != "separate" || ! hasAudio (*c.song) || alreadyAnalysed (c))
            return {};
        return "Descobrir BPM, tom e acordes desta música?"_u;
    };
    a.suggestLabel = "Descobrir";
    r.add (std::move (a), std::move (page));

    // The chord lane's own button (shown while the song has no analysis yet).
    host.getStudio().onAnalyze = [&host] (const HistoryEntry& e) { AnalysisPanel::analyzeEntry (host, e); };
});

} // namespace
} // namespace sonidus
