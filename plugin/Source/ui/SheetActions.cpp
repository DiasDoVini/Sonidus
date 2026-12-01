// MIDI -> Partitura in the action registry: the tool page (Ferramentas, Ctrl+K), "Gerar partitura" on MIDI lanes,
// "Partitura da música" (one score with every part) for the song, and the suggestion when MIDI has no score yet.

#include "SheetPanel.h"
#include "Actions.h"

namespace sonidus
{

namespace
{
    const juce::Colour scoreColour (0xffff5f9e);

    /** The song's MIDI files: its own and its transcriptions'. */
    juce::Array<juce::File> midisOf (const HistoryEntry* song, const std::vector<const HistoryEntry*>& derived)
    {
        juce::Array<juce::File> out;
        auto add = [&out] (const HistoryEntry& e)
        {
            for (auto& o : e.outputs)
                if (o.kind == "midi" && o.file.existsAsFile())
                    out.addIfNotAlreadyThere (o.file);
        };
        if (song != nullptr)
            add (*song);
        for (auto* d : derived)
            add (*d);
        return out;
    }

    juce::Array<juce::File> midisOf (const ActionContext& c) { return midisOf (c.song, c.derived); }

    bool isMidiLane (const ActionContext& c) { return c.hasLane() && c.lane->isMidi && c.lane->file.existsAsFile(); }

    juce::String instrumentFor (const StudioView::Track& t)
    {
        return t.midiKind == "drums" ? "drums" : t.midiKind == "bass" ? "bass" : "auto";
    }

    juce::File bandScoreOf (const juce::Array<juce::File>& midis)
    {
        for (auto& m : midis)
            if (auto f = SheetPanel::bandScoreFor (m); f.existsAsFile())
                return f;
        return {};
    }
}

void SheetPanel::submitScore (ActionHost& host, juce::Array<juce::File> midis, const juce::String& instrument)
{
    midis.removeIf ([] (const juce::File& f) { return ! f.existsAsFile(); });
    if (midis.isEmpty())
        return;
    std::sort (midis.begin(), midis.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getLastModificationTime() > b.getLastModificationTime(); });
    auto main = midis.getFirst();
    // Newest file per part (a song transcribed twice has "Piano.mid" and "Piano (2).mid").
    auto siblings = songMidis (main);
    juce::Array<juce::File> parts;
    for (auto& f : midis)
        if (f != main && siblings.contains (f))
            parts.add (f);
    host.submit ("midi2sheet", main, optionsFor (host.getSettings(), parts.isEmpty() ? instrument : "auto", parts));
    host.notify (parts.isEmpty() ? "Gerando a partitura — clique no resultado na fila para abrir"_u
                                 : "Gerando a partitura da música (" + juce::String (parts.size() + 1)
                                       + " partes) — clique no resultado na fila para abrir"_u);
}

void SheetPanel::scoreOfEntry (ActionHost& host, const juce::String& entryId)
{
    auto& history = host.getHistory();
    if (auto* entry = history.find (entryId))
        submitScore (host, midisOf (entry, history.childrenOf (entry->id)));
}

static ActionRegistry::Registration sheetActions ([] (ActionRegistry& registry, ActionHost& host)
{
    auto* h = &host;

    // Tool page + a MIDI lane.
    {
        auto page = std::make_unique<SheetPanel> (host.getSettings(), host.getHistory());
        auto* p = page.get();
        p->onProcess = [h] (const juce::File& f, const juce::var& o) { h->submit ("midi2sheet", f, o); };

        Action a;
        a.id = "sheet_music"; // replaces the "Em breve" placeholder
        a.label = "MIDI → Partitura"_u;
        a.description = "Partitura em MusicXML para MuseScore, Finale, Sibelius e Dorico";
        a.icon = "score";
        a.colour = scoreColour;
        a.group = "Transcrever";
        a.order = 50;
        a.pageHeight = SheetPanel::preferredHeight;
        a.setPageFile = [p] (const juce::File& f) { p->setFile (f); };
        a.contextLabel = "Gerar partitura";
        a.key = juce::KeyPress ('p');
        a.forLane = [] (const ActionContext& c) { return isMidiLane (c); };
        a.run = [h] (const ActionContext& c)
        {
            if (isMidiLane (c))
                SheetPanel::submitScore (*h, { c.lane->file }, instrumentFor (*c.lane));
            else
                SheetPanel::submitScore (*h, midisOf (c)); // from the suggestion: the whole song
        };
        a.suggest = [] (const ActionContext& c) -> juce::String
        {
            auto midis = midisOf (c);
            if (midis.isEmpty() || bandScoreOf (midis).existsAsFile())
                return {};
            for (auto& m : midis)
                if (SheetPanel::scoreFor (m).existsAsFile())
                    return {};
            return "O MIDI está pronto. Gerar a partitura (MusicXML) para imprimir ou mandar para os músicos?"_u;
        };
        a.suggestLabel = "Gerar partitura";
        registry.add (std::move (a), std::move (page));
    }

    // The score made before, from the lane.
    {
        Action a;
        a.id = "sheet_open";
        a.label = "Abrir partitura";
        a.description = "Abre o MusicXML no app de partituras do Windows";
        a.icon = "score";
        a.colour = scoreColour;
        a.order = 51;
        a.forLane = [] (const ActionContext& c) { return isMidiLane (c) && SheetPanel::scoreFor (c.lane->file).existsAsFile(); };
        a.run = [] (const ActionContext& c)
        {
            if (isMidiLane (c))
                SheetPanel::openScore (SheetPanel::scoreFor (c.lane->file));
        };
        registry.add (std::move (a));
    }

    // The whole song: one score, a staff per MIDI part, same bars.
    {
        Action a;
        a.id = "sheet_song";
        a.label = "Partitura da música"_u;
        a.description = "Uma partitura com uma pauta para cada MIDI transcrito"_u;
        a.icon = "score";
        a.colour = scoreColour;
        a.order = 50;
        a.forSong = [] (const ActionContext& c) { return ! midisOf (c).isEmpty(); };
        a.run = [h] (const ActionContext& c) { SheetPanel::submitScore (*h, midisOf (c)); };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "sheet_song_open";
        a.label = "Abrir partitura da música"_u;
        a.description = "Abre a partitura com todas as partes";
        a.icon = "score";
        a.colour = scoreColour;
        a.order = 51;
        a.forSong = [] (const ActionContext& c) { return bandScoreOf (midisOf (c)).existsAsFile(); };
        a.run = [] (const ActionContext& c) { SheetPanel::openScore (bandScoreOf (midisOf (c))); };
        registry.add (std::move (a));
    }
});

} // namespace sonidus
