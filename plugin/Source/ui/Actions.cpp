#include "Actions.h"
#include "I18n.h"
#include "NotesPanel.h"
#include "../NoteInstruments.h"

namespace sonidus
{

juce::File ActionContext::songOutput (const juce::String& name) const
{
    if (song != nullptr)
        if (auto* o = song->findOutput (name); o != nullptr && o->file.existsAsFile())
            return o->file;
    return {};
}

bool ActionContext::hasDerived (const juce::String& type, const juce::String& instrument) const
{
    for (auto* d : derived)
        if (d->type == type
            && (instrument.isEmpty() || d->options.getProperty ("instrument", "keys").toString() == instrument))
            return true;
    return false;
}

bool ActionContext::hasMidiFor (const juce::String& stem) const
{
    // MIDI outputs are named "<stem label> MIDI (...)" ("Drums", "Bass", "Guitar", "Lead Vocals"...). A label that
    // isn't one of our stems (a file transcribed from elsewhere) counts as keys, like before.
    auto matches = [&stem] (const JobOutput& o)
    {
        if (o.kind != "midi")
            return false;
        auto label = o.name.upToFirstOccurrenceOf (" MIDI", false, true).trim();
        if (label.equalsIgnoreCase (stem))
            return true;
        return stem.equalsIgnoreCase ("Piano") && ! label.equalsIgnoreCase ("Drums")
               && noteinstruments::forStem (label).isEmpty();
    };
    if (song != nullptr)
        for (auto& o : song->outputs)
            if (matches (o))
                return true;
    for (auto* d : derived)
        for (auto& o : d->outputs)
            if (matches (o))
                return true;
    return false;
}

//==============================================================================
void ActionRegistry::add (Action a)
{
    for (auto& existing : actions)
    {
        if (existing.id != a.id)
            continue;
        if (a.comingSoon && ! existing.comingSoon)
            return; // the real feature is already here
        existing = std::move (a);
        return;
    }
    actions.push_back (std::move (a));
}

void ActionRegistry::add (Action a, std::unique_ptr<juce::Component> ownedPage)
{
    a.page = ownedPage.get();
    ownedPages.push_back (std::move (ownedPage));
    add (std::move (a));
}

const Action* ActionRegistry::find (const juce::String& id) const
{
    for (auto& a : actions)
        if (a.id == id)
            return &a;
    return nullptr;
}

namespace
{
    void sortByOrder (std::vector<const Action*>& list)
    {
        std::stable_sort (list.begin(), list.end(), [] (const Action* a, const Action* b) { return a->order < b->order; });
    }
}

std::vector<const Action*> ActionRegistry::forLane (const ActionContext& ctx) const
{
    std::vector<const Action*> list;
    if (ctx.lane == nullptr)
        return list;
    for (auto& a : actions)
        if (a.forLane && a.forLane (ctx))
            list.push_back (&a);
    sortByOrder (list);
    return list;
}

std::vector<const Action*> ActionRegistry::forSong (const ActionContext& ctx) const
{
    std::vector<const Action*> list;
    if (ctx.song == nullptr)
        return list;
    for (auto& a : actions)
        if (a.forSong && a.forSong (ctx))
            list.push_back (&a);
    sortByOrder (list);
    return list;
}

std::vector<const Action*> ActionRegistry::tools() const
{
    std::vector<const Action*> list;
    for (auto& a : actions)
        if (a.page != nullptr || a.comingSoon)
            list.push_back (&a);
    auto groups = groupOrder();
    auto groupIndex = [&groups] (const Action* a)
    {
        auto i = groups.indexOf (a->group);
        return i < 0 ? groups.size() : i;
    };
    std::stable_sort (list.begin(), list.end(), [&] (const Action* a, const Action* b)
    {
        auto ga = groupIndex (a), gb = groupIndex (b);
        return ga != gb ? ga < gb : a->order < b->order;
    });
    return list;
}

ActionRegistry::Suggestion ActionRegistry::suggestionFor (const ActionContext& ctx, const juce::StringArray& dismissed) const
{
    if (ctx.song == nullptr)
        return {};
    std::vector<const Action*> list;
    for (auto& a : actions)
        if (a.suggest && a.run && ! a.comingSoon && ! dismissed.contains (a.id))
            list.push_back (&a);
    sortByOrder (list);
    auto songOnly = ctx;
    songOnly.lane = nullptr;
    songOnly.laneIndex = -1;
    for (auto* a : list)
        if (auto text = a->suggest (songOnly); text.isNotEmpty())
            return { a, text };
    return {};
}

//==============================================================================
void registerBuiltInActions (ActionRegistry& registry, ActionHost& host, const BuiltInPages& pages)
{
    auto* h = &host;

    // --- Separar --------------------------------------------------------------
    {
        Action a;
        a.id = "separate";
        a.label = tr ("Separate stems");
        a.description = tr ("One track per instrument, aligned with the original");
        a.icon = "library";
        a.colour = Colours::accent;
        a.group = tr ("Separate");
        a.order = 10;
        a.page = pages.separate;
        a.pageHeight = pages.separateHeight;
        a.setPageFile = pages.separateSetFile;
        a.forSong = [] (const ActionContext& c) { return c.song->source.isNotEmpty() && juce::File (c.song->source).existsAsFile(); };
        a.contextLabel = tr ("Separate again (another model)");
        a.run = [h] (const ActionContext& c) { h->openPage ("separate", juce::File (c.song->source)); };
        registry.add (std::move (a));
    }

    // --- Transcrever ----------------------------------------------------------
    {
        Action a;
        a.id = "drums2midi";
        a.label = tr ("Drums → MIDI");
        a.description = tr ("Kick, snare, hi-hat, toms and cymbals as General MIDI");
        a.icon = "drums";
        a.colour = Colours::midi;
        a.group = tr ("Transcribe");
        a.order = 20;
        a.page = pages.drums;
        a.pageHeight = pages.drumsHeight;
        a.setPageFile = pages.drumsSetFile;
        a.contextLabel = tr ("Convert drums to MIDI");
        a.key = juce::KeyPress ('m');
        a.forLane = [] (const ActionContext& c) { return c.isAudioLane() && ! c.lane->derived && c.laneIs ("Drums"); };
        a.run = [h] (const ActionContext& c)
        {
            auto file = c.isAudioLane() ? c.lane->file : c.songOutput ("Drums");
            if (! file.existsAsFile())
                return;
            auto& ui = h->getSettings();
            auto* opts = new juce::DynamicObject();
            opts->setProperty ("source", "drums");
            opts->setProperty ("sensitivity", ui.getProperty ("drumsSensitivity", 0.5));
            opts->setProperty ("export_pieces", ui.getProperty ("drumsExportPieces", true));
            opts->setProperty ("bpm", (bool) ui.getProperty ("drumsUseHostBpm", true) ? h->getHostBpm() : 0.0);
            h->submit ("drums2midi", file, juce::var (opts));
            h->notify (tr ("Transcription started — the MIDI appears here as a new track when it finishes"));
        };
        a.suggest = [] (const ActionContext& c) -> juce::String
        {
            if (c.songOutput ("Drums").existsAsFile() && ! c.hasMidiFor ("Drums"))
                return tr ("Stems ready. Turn the drums into MIDI to trigger your own samples?");
            return {};
        };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "notes2midi";
        a.label = tr ("Notes → MIDI");
        a.description = tr ("Keys, bass, guitar, other and vocal melody as notes with length and dynamics");
        a.icon = "keys";
        a.colour = Colours::midi;
        a.group = tr ("Transcribe");
        a.order = 30;
        a.page = pages.notes;
        a.pageHeight = pages.notesHeight;
        a.setPageFile = pages.notesSetFile;
        a.contextLabel = tr ("Convert to MIDI");
        a.key = juce::KeyPress ('m');
        a.forLane = [] (const ActionContext& c)
        {
            return c.isAudioLane() && ! c.lane->derived && noteinstruments::forStem (c.lane->name).isNotEmpty();
        };
        a.run = [h] (const ActionContext& c)
        {
            juce::File file;
            juce::String instrument;
            if (c.isAudioLane())
            {
                file = c.lane->file;
                instrument = noteinstruments::forStem (c.lane->name);
            }
            else
            {
                // From the song (a suggestion): the first pitched stem that has no MIDI yet, in suggestion order.
                for (auto stem : { "Bass", "Piano", "Guitar", "Lead Vocals", "Vocals", "Other", "Backing Vocals" })
                    if (c.songOutput (stem).existsAsFile() && ! c.hasMidiFor (stem))
                    {
                        file = c.songOutput (stem);
                        instrument = noteinstruments::forStem (stem);
                        break;
                    }
            }
            if (instrument.isEmpty())
                instrument = "keys";
            if (! file.existsAsFile())
                return;
            h->submit ("notes2midi", file, NotesPanel::optionsFor (h->getSettings(), instrument, h->getHostBpm()));
            h->notify (tr ("Transcription started — the MIDI appears here as a new track when it finishes"));
        };
        a.suggest = [] (const ActionContext& c) -> juce::String
        {
            if (c.songOutput ("Bass").existsAsFile() && ! c.hasMidiFor ("Bass"))
                return c.hasMidiFor ("Drums") ? tr ("Drums are in MIDI. Want the bass in MIDI too?")
                                              : tr ("Turn the bass line into MIDI?");
            if (c.songOutput ("Piano").existsAsFile() && ! c.hasMidiFor ("Piano"))
                return tr ("Turn the keys into MIDI (notes, dynamics and pedal)?");
            // Then the guitar and the sung melody; "Other" and backing vocals stay in the lane menu (less often wanted).
            if (c.songOutput ("Guitar").existsAsFile() && ! c.hasMidiFor ("Guitar"))
                return tr ("Turn the guitar into MIDI (chords and notes)?");
            for (auto stem : { "Lead Vocals", "Vocals" })
                if (c.songOutput (stem).existsAsFile() && ! c.hasMidiFor (stem))
                    return tr ("Turn the vocal melody into MIDI?");
            return {};
        };
        a.suggestLabel = tr ("Convert to MIDI");
        registry.add (std::move (a));
    }

    // --- Lanes and the song in the Studio ------------------------------------
    {
        Action a;
        a.id = "live_lane";
        a.label = tr ("Create track in Live");
        a.description = tr ("Creates a track in Ableton with this file, at bar 1");
        a.icon = "live";
        a.colour = Colours::accent;
        a.order = 60;
        a.key = juce::KeyPress ('l');
        a.forLane = [] (const ActionContext&) { return true; };
        a.run = [h] (const ActionContext& c) { if (c.laneIndex >= 0) h->getStudio().sendToLive (c.laneIndex); };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "reveal_lane";
        a.label = tr ("Show file in Explorer");
        a.description = tr ("Opens the folder with this track's file selected");
        a.icon = "folder";
        a.colour = Colours::textDim;
        a.order = 70;
        a.forLane = [] (const ActionContext& c) { return c.lane->file.existsAsFile(); };
        a.run = [] (const ActionContext& c) { if (c.lane != nullptr) c.lane->file.revealToUser(); };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "live_all";
        a.label = tr ("All tracks to Live");
        a.description = tr ("One Ableton track for each unmuted track, all at bar 1");
        a.icon = "live";
        a.colour = Colours::accent;
        a.order = 50;
        a.key = juce::KeyPress ('l', juce::ModifierKeys::shiftModifier, 0);
        a.forSong = [] (const ActionContext&) { return true; };
        a.run = [h] (const ActionContext&) { h->getStudio().sendAllToLive(); };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "live_session";
        a.label = tr ("Song to the Session (setlist)");
        a.description = tr ("One Session row in Live with this song's stems, its name and tempo; creates any missing tracks");
        a.icon = "live";
        a.colour = Colours::accent;
        a.order = 55;
        a.key = juce::KeyPress ('r');
        a.forSong = [] (const ActionContext&) { return true; };
        a.run = [h] (const ActionContext&) { h->getStudio().sendToSession(); };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "song_folder";
        a.label = tr ("Open song folder");
        a.description = tr ("This song's files in Explorer");
        a.icon = "folder";
        a.colour = Colours::textDim;
        a.order = 90;
        a.forSong = [] (const ActionContext& c) { return c.song->folder().isDirectory(); };
        a.run = [] (const ActionContext& c) { c.song->folder().startAsProcess(); };
        registry.add (std::move (a));
    }

    // --- Coming soon (each feature replaces its placeholder by registering the same id) ---
    struct Soon { const char* id; juce::String label, description, icon, group; juce::Colour colour; int order; };
    const Soon soon[] = {
        { "sheet_music", tr ("Sheet music"), tr ("MIDI to sheet music to print or share"), "score", tr ("Transcribe"), juce::Colour (0xffff5f9e), 50 },
        { "bpm_key", tr ("BPM, key and chords"), tr ("The song's tempo, key and chart"), "sharp", tr ("Build the VS"), Colours::warn, 10 },
        { "click_guides", tr ("Click and guides"), tr ("Click on the song's tempo and spoken cues for the parts"), "metronome", tr ("Build the VS"), Colours::warn, 20 },
        { "audio_fx", tr ("Treat audio"), tr ("Cleanup, EQ and level for the stems"), "wave", tr ("Build the VS"), Colours::ok, 30 },
        { "export_vs", tr ("Export VS"), tr ("Ready-made folder with stems, click, guides and MIDI"), "export", tr ("Build the VS"), Colours::accent, 40 },
    };
    for (auto& s : soon)
    {
        Action a;
        a.id = s.id;
        a.label = s.label;
        a.description = s.description;
        a.icon = s.icon;
        a.group = s.group;
        a.colour = s.colour;
        a.order = 100 + s.order;
        a.comingSoon = true;
        a.forSong = [] (const ActionContext&) { return true; };
        registry.add (std::move (a));
    }
}

} // namespace sonidus
