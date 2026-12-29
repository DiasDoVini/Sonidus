// MIDI -> Partitura in the action registry: the tool page (Ferramentas, Ctrl+K), "Gerar partitura" on MIDI lanes,
// "Song sheet music" (one score with every part) for the song, and the suggestion when MIDI has no score yet.

#include "SheetPanel.h"
#include "I18n.h"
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
    host.notify (parts.isEmpty() ? tr ("Generating the sheet music — click the result in the queue to open it")
                                 : tr ("Generating the song's sheet music (") + juce::String (parts.size() + 1)
                                       + tr (" parts) — click the result in the queue to open it"));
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
        a.label = tr ("MIDI → Sheet music");
        a.description = tr ("MusicXML sheet music for MuseScore, Finale, Sibelius and Dorico");
        a.icon = "score";
        a.colour = scoreColour;
        a.group = tr ("Transcribe");
        a.order = 50;
        a.pageHeight = SheetPanel::preferredHeight;
        a.setPageFile = [p] (const juce::File& f) { p->setFile (f); };
        a.contextLabel = tr ("Generate sheet music");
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
            return tr ("The MIDI is ready. Generate the sheet music (MusicXML) to print or send to the musicians?");
        };
        a.suggestLabel = tr ("Generate sheet music");
        registry.add (std::move (a), std::move (page));
    }

    // The score made before, from the lane.
    {
        Action a;
        a.id = "sheet_open";
        a.label = tr ("Open sheet music");
        a.description = tr ("Opens the MusicXML in the Windows sheet-music app");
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
        a.label = tr ("Song sheet music");
        a.description = tr ("One score with a staff for each transcribed MIDI");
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
        a.label = tr ("Open the song's sheet music");
        a.description = tr ("Opens the score with all the parts");
        a.icon = "score";
        a.colour = scoreColour;
        a.order = 51;
        a.forSong = [] (const ActionContext& c) { return bandScoreOf (midisOf (c)).existsAsFile(); };
        a.run = [] (const ActionContext& c) { SheetPanel::openScore (bandScoreOf (midisOf (c))); };
        registry.add (std::move (a));
    }
});

} // namespace sonidus
