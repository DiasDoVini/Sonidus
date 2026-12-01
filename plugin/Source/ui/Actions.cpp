#include "Actions.h"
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
        a.label = "Separar stems";
        a.description = "Uma faixa por instrumento, alinhada com a original"_u;
        a.icon = "library";
        a.colour = Colours::accent;
        a.group = "Separar";
        a.order = 10;
        a.page = pages.separate;
        a.pageHeight = pages.separateHeight;
        a.setPageFile = pages.separateSetFile;
        a.forSong = [] (const ActionContext& c) { return c.song->source.isNotEmpty() && juce::File (c.song->source).existsAsFile(); };
        a.contextLabel = "Separar de novo (outro modelo)";
        a.run = [h] (const ActionContext& c) { h->openPage ("separate", juce::File (c.song->source)); };
        registry.add (std::move (a));
    }

    // --- Transcrever ----------------------------------------------------------
    {
        Action a;
        a.id = "drums2midi";
        a.label = "Bateria → MIDI"_u;
        a.description = "Kick, caixa, chimbal, tons e pratos em MIDI General MIDI";
        a.icon = "drums";
        a.colour = Colours::midi;
        a.group = "Transcrever";
        a.order = 20;
        a.page = pages.drums;
        a.pageHeight = pages.drumsHeight;
        a.setPageFile = pages.drumsSetFile;
        a.contextLabel = "Converter bateria para MIDI";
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
            h->notify ("Transcrição iniciada — o MIDI aparece aqui como nova pista quando terminar"_u);
        };
        a.suggest = [] (const ActionContext& c) -> juce::String
        {
            if (c.songOutput ("Drums").existsAsFile() && ! c.hasMidiFor ("Drums"))
                return "Stems prontos. Transformar a bateria em MIDI para disparar seus próprios samples?"_u;
            return {};
        };
        registry.add (std::move (a));
    }
    {
        Action a;
        a.id = "notes2midi";
        a.label = "Notas → MIDI"_u;
        a.description = "Teclado, baixo, guitarra, outros e melodia da voz em notas com duração e dinâmica"_u;
        a.icon = "keys";
        a.colour = Colours::midi;
        a.group = "Transcrever";
        a.order = 30;
        a.page = pages.notes;
        a.pageHeight = pages.notesHeight;
        a.setPageFile = pages.notesSetFile;
        a.contextLabel = "Converter para MIDI";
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
            h->notify ("Transcrição iniciada — o MIDI aparece aqui como nova pista quando terminar"_u);
        };
        a.suggest = [] (const ActionContext& c) -> juce::String
        {
            if (c.songOutput ("Bass").existsAsFile() && ! c.hasMidiFor ("Bass"))
                return c.hasMidiFor ("Drums") ? "Bateria em MIDI. Quer o baixo em MIDI também?"_u
                                              : "Transformar a linha de baixo em MIDI?"_u;
            if (c.songOutput ("Piano").existsAsFile() && ! c.hasMidiFor ("Piano"))
                return "Transformar o teclado em MIDI (notas, dinâmica e pedal)?"_u;
            // Then the guitar and the sung melody; "Other" and backing vocals stay in the lane menu (less often wanted).
            if (c.songOutput ("Guitar").existsAsFile() && ! c.hasMidiFor ("Guitar"))
                return "Transformar a guitarra em MIDI (acordes e notas)?"_u;
            for (auto stem : { "Lead Vocals", "Vocals" })
                if (c.songOutput (stem).existsAsFile() && ! c.hasMidiFor (stem))
                    return "Transformar a melodia da voz em MIDI?"_u;
            return {};
        };
        a.suggestLabel = "Converter para MIDI";
        registry.add (std::move (a));
    }

    // --- Lanes and the song in the Estúdio ------------------------------------
    {
        Action a;
        a.id = "live_lane";
        a.label = "Criar faixa no Live";
        a.description = "Cria uma faixa no Ableton com este arquivo, no compasso 1"_u;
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
        a.label = "Mostrar arquivo no Explorer";
        a.description = "Abre a pasta com o arquivo desta pista selecionado";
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
        a.label = "Todas as pistas para o Live";
        a.description = "Uma faixa no Ableton para cada pista não mutada, todas no compasso 1"_u;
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
        a.label = "Música para o Session (repertório)"_u;
        a.description = "Uma linha no Session do Live com os stems desta música, o nome e o andamento dela; "
                        "cria as faixas que faltarem"_u;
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
        a.label = "Abrir pasta da música"_u;
        a.description = "Os arquivos desta música no Explorer"_u;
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
        { "sheet_music", "Partitura", "MIDI em partitura para imprimir ou compartilhar", "score", "Transcrever", juce::Colour (0xffff5f9e), 50 },
        { "bpm_key", "BPM, tom e acordes", "Andamento, tonalidade e cifra da música"_u, "sharp", "Montar o VS", Colours::warn, 10 },
        { "click_guides", "Click e guias", "Click no tempo da música e guias faladas das partes"_u, "metronome", "Montar o VS", Colours::warn, 20 },
        { "audio_fx", "Tratar áudio"_u, "Limpeza, EQ e volume dos stems", "wave", "Montar o VS", Colours::ok, 30 },
        { "export_vs", "Exportar VS", "Pasta pronta com stems, click, guias e MIDI", "export", "Montar o VS", Colours::accent, 40 },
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
