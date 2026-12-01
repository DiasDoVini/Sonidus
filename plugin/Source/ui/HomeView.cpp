#include "HomeView.h"
#include "../NoteInstruments.h"
#include "DropZone.h"
#include "SeparatePanel.h"

namespace sonidus
{

namespace
{
    constexpr int heroHeight = 184, cardHeight = 160, cardMinWidth = 250, gap = Space::md;

    juce::String normalisedTitle (const juce::String& t)
    {
        juce::String out;
        for (auto c : t.toLowerCase())
            if (juce::CharacterFunctions::isLetterOrDigit (c))
                out << c;
        return out;
    }

    juce::Colour colourForTitle (const juce::String& t)
    {
        static const juce::uint32 palette[] = { 0xff34d399, 0xffff5f9e, 0xfffacc15, 0xff38bdf8, 0xffff8a3d, 0xffa78bfa, 0xff4cc3ff };
        return juce::Colour (palette[(size_t) (t.hashCode() & 0x7fffffff) % std::size (palette)]);
    }

    juce::String initialsOf (const juce::String& title)
    {
        auto words = juce::StringArray::fromTokens (title, " -_()", "");
        words.removeEmptyStrings();
        juce::String s;
        for (auto& w : words)
            if (s.length() < 2 && juce::CharacterFunctions::isLetterOrDigit (w[0]))
                s << juce::String::charToString (w[0]).toUpperCase();
        return s.isEmpty() ? juce::String ("?") : s;
    }

    /** "Linha do Equador - Claudio Zoli" -> ("Linha do Equador", "Claudio Zoli"). */
    std::pair<juce::String, juce::String> splitTitle (const juce::String& t)
    {
        if (t.contains (" - "))
            return { t.upToFirstOccurrenceOf (" - ", false, false).trim(), t.fromFirstOccurrenceOf (" - ", false, false).trim() };
        return { t, {} };
    }

    juce::String midiChipLabel (const HistoryEntry& child)
    {
        if (child.type == "drums2midi") return "MIDI bateria";
        if (child.type == "notes2midi")
        {
            auto instrument = child.options.getProperty ("instrument", "keys").toString();
            return instrument == "bass" ? "MIDI baixo" : instrument == "guitar" ? "MIDI guitarra"
                 : instrument == "other" ? "MIDI outros" : instrument == "vocals" ? "MIDI voz" : "MIDI teclado";
        }
        return child.typeLabel();
    }
}

//==============================================================================
class HomeView::SearchBox : public juce::Button
{
public:
    SearchBox() : juce::Button ("Buscar música ou ação…"_u)
    {
        setMouseCursor (juce::MouseCursor::IBeamCursor);
        setTooltip ("Ctrl+K: abrir músicas, ferramentas e ações pelo teclado"_u);
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (over ? Colours::panelHi : Colours::panel);
        g.fillRoundedRectangle (r, Radius::md);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (r, Radius::md, 1.0f);
        auto content = getLocalBounds().reduced (Space::md, 0);
        Icons::draw (g, "search", content.removeFromLeft (16).toFloat().withSizeKeepingCentre (16, 16), Colours::textFaint);
        content.removeFromLeft (Space::sm);
        Paint::kbd (g, "Ctrl K", content.removeFromRight (60).withTrimmedLeft (0));
        g.setColour (Colours::textFaint);
        g.setFont (Type::small());
        g.drawText (getButtonText(), content, juce::Justification::centredLeft, true);
    }
};

//==============================================================================
class HomeView::Hero : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit Hero (HomeView& h) : home (h)
    {
        for (auto& [id, label] : SeparatePanel::presetChoices())
        {
            presetIds.add (id);
            preset.addItem (label, presetIds.size());
        }
        auto saved = home.settings.getProperty ("separatePreset", "full6").toString();
        preset.setSelectedItemIndex (juce::jmax (0, presetIds.indexOf (saved)), juce::dontSendNotification);
        preset.setTooltip ("Modelo usado para separar a música que você soltar aqui"_u);
        preset.onChange = [this]
        {
            if (auto* o = home.settings.getDynamicObject())
                o->setProperty ("separatePreset", getPreset());
        };
        addAndMakeVisible (preset);

        choose.getProperties().set ("variant", "primary");
        choose.getProperties().set ("icon", "upload");
        choose.setTooltip ("Ctrl+O");
        choose.onClick = [this] { home.chooseFile(); };
        addAndMakeVisible (choose);

        auto addChip = [this] (Chip& c, const juce::String& action)
        {
            c.setStyle (Chip::Style::outline);
            c.onClick = [this, action] { if (home.onOpenTool) home.onOpenTool (action, {}); };
            addAndMakeVisible (c);
        };
        addChip (moreChip, "separate");
        addChip (drumsChip, "drums2midi");
        addChip (notesChip, "notes2midi");
        // What runs after the separation, on each song (the same choice as the Fila page's step chips).
        for (auto& p : chainPresets())
        {
            auto* c = chainChips.add (new Chip (p.shortName, Chip::Style::outline));
            c->setTooltip (p.name + (p.steps.isEmpty() ? juce::String() : juce::String ("  ·  roda em cada música depois de separar"_u)));
            c->onClick = [this, steps = p.steps]
            {
                saveChainSteps (home.settings, steps);
                refreshChainChips();
            };
            addAndMakeVisible (c);
        }
        refreshChainChips();
        moreChip.setTooltip ("Abrir a ferramenta de separação com todas as opções"_u);
        drumsChip.setTooltip ("Já tem a faixa de bateria? Converta direto para MIDI");
        notesChip.setTooltip ("Já tem a faixa de teclado, baixo, guitarra ou voz? Converta direto para MIDI");
    }

    juce::String getPreset() const { return presetIds[juce::jmax (0, preset.getSelectedItemIndex())]; }

    void refreshChainChips()
    {
        auto current = presetIdFor (savedChainSteps (home.settings));
        for (int i = 0; i < chainChips.size(); ++i)
            chainChips[i]->setStyle (chainPresets()[(size_t) i].id == current ? Chip::Style::accent : Chip::Style::outline);
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (auto& f : files)
            if (DropZone::isAudioFile (juce::File (f)) || juce::File (f).isDirectory())
                return true;
        return false;
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        repaint();
        // Several songs or whole folders go through the queue one after the other.
        if (auto songs = collectAudioFiles (files); ! songs.isEmpty() && home.onNewSongs)
            home.onNewSongs (songs, getPreset());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked())
            home.chooseFile();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (r, Radius::xl);
        // A soft accent glow in the top-left corner.
        g.setGradientFill (juce::ColourGradient (Colours::accent.withAlpha (dragOver ? 0.30f : 0.14f), r.getX() + 80.0f, r.getY(),
                                                 Colours::accent.withAlpha (0.0f), r.getX() + 520.0f, r.getBottom() + 60.0f, true));
        g.fillRoundedRectangle (r, Radius::xl);

        juce::Path border, dashed;
        border.addRoundedRectangle (r, Radius::xl);
        const float dashes[] = { 7.0f, 5.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, border, dashes, 2);
        g.setColour (dragOver ? Colours::accent : Colours::surface4);
        g.fillPath (dashed);

        Paint::iconTile (g, "upload", tile.toFloat(), Colours::accent);

        g.setColour (Colours::text);
        g.setFont (Type::headline());
        g.drawText (dragOver ? juce::String ("Pode soltar!") : "Solte músicas para começar"_u, titleArea, juce::Justification::bottomLeft, true);
        g.setColour (Colours::textDim);
        g.setFont (Type::body());
        g.drawFittedText ("Uma, várias ou uma pasta, do Explorer ou do navegador do Live. A IA separa os stems e cada música aparece aqui embaixo."_u,
                          subtitleArea, juce::Justification::centredLeft, subtitleArea.getHeight() > 30 ? 2 : 1, 1.0f);
        Paint::caption (g, "Depois", chainCaption);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (Space::xxl, 0);
        const bool compact = getWidth() < 760;
        tile = compact ? juce::Rectangle<int>() : r.removeFromLeft (64).withSizeKeepingCentre (64, 64);
        if (! compact)
            r.removeFromLeft (Space::xl);
        choose.setBounds (r.removeFromRight (176).withSizeKeepingCentre (176, 38));
        r.removeFromRight (Space::xl);

        // Narrow windows give the subtitle two lines instead of cutting it off.
        const int subtitleH = compact ? 40 : 28;
        auto column = r.withSizeKeepingCentre (r.getWidth(), 76 + subtitleH + Chip::height + Space::sm);
        titleArea = column.removeFromTop (34);
        subtitleArea = column.removeFromTop (subtitleH);
        column.removeFromTop (Space::sm);
        auto chips = column.removeFromTop (Chip::height + 2);
        const auto presetW = juce::jmin (230, chips.getWidth());
        preset.setBounds (chips.removeFromLeft (presetW).withSizeKeepingCentre (presetW, 28));
        chips.removeFromLeft (Space::sm);
        for (auto* c : { &moreChip, &drumsChip, &notesChip })
        {
            auto w = c->getIdealWidth();
            c->setVisible (w <= chips.getWidth());
            if (c->isVisible())
                c->setBounds (chips.removeFromLeft (w).withSizeKeepingCentre (w, Chip::height));
            chips.removeFromLeft (Space::sm);
        }
        column.removeFromTop (Space::sm);
        auto chain = column.removeFromTop (Chip::height);
        chainCaption = chain.removeFromLeft (58);
        for (auto* c : chainChips)
        {
            auto w = c->getIdealWidth();
            c->setVisible (w <= chain.getWidth());
            if (c->isVisible())
                c->setBounds (chain.removeFromLeft (w));
            chain.removeFromLeft (Space::sm);
        }
    }

private:
    HomeView& home;
    juce::ComboBox preset;
    juce::StringArray presetIds;
    juce::TextButton choose { "Escolher arquivo…"_u };
    Chip moreChip { "Mais opções"_u, Chip::Style::outline, "settings" },
         drumsChip { "Bateria → MIDI"_u, Chip::Style::outline, "drums" },
         notesChip { "Notas → MIDI"_u, Chip::Style::outline, "keys" };
    juce::OwnedArray<Chip> chainChips;
    juce::Rectangle<int> tile, titleArea, subtitleArea, chainCaption;
    bool dragOver = false;
};

//==============================================================================
class HomeView::SongCard : public juce::Component, public juce::SettableTooltipClient, private juce::ChangeListener
{
public:
    struct Data
    {
        juce::String entryId, localJobId;
        juce::String title, artist, date;
        juce::File thumbFile;
        std::vector<std::pair<juce::String, Chip::Style>> chips;
        int versions = 1;
        bool processing = false;
        float progress = 0.0f;
        juce::String status;
    };

    SongCard (HomeView& h, Data d) : home (h), data (std::move (d))
    {
        colour = colourForTitle (data.title);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        if (! data.processing)
        {
            more.getProperties().set ("icon", "more");
            more.getProperties().set ("variant", "subtle");
            more.setTooltip ("Mais opções desta música"_u);
            more.onClick = [this] { if (home.onSongMenu) home.onSongMenu (data.entryId, &more); };
            addAndMakeVisible (more);
            setTooltip (data.versions > 1 ? "Abrir no Estúdio (a versão mais recente)"_u : "Abrir no Estúdio"_u);
        }
        if (data.thumbFile.existsAsFile())
        {
            thumb = std::make_unique<juce::AudioThumbnail> (2048, home.formats, home.thumbnails);
            thumb->setSource (new juce::FileInputSource (data.thumbFile));
            thumb->addChangeListener (this);
        }
    }

    ~SongCard() override
    {
        if (thumb != nullptr)
            thumb->removeChangeListener (this);
    }

    const Data& getData() const { return data; }
    void setChips (std::vector<std::pair<juce::String, Chip::Style>> c)
    {
        if (c != data.chips)
        {
            data.chips = std::move (c);
            repaint();
        }
    }
    void setProgress (float p, const juce::String& status)
    {
        if (std::abs (p - data.progress) > 0.001f || status != data.status)
        {
            data.progress = p;
            data.status = status;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto hover = isMouseOver (true) && ! data.processing;
        Paint::card (g, getLocalBounds().toFloat(), hover, data.processing ? Colours::accent.withAlpha (0.55f) : Colours::outline);

        auto r = getLocalBounds().reduced (Space::lg - 2);
        auto head = r.removeFromTop (40);
        auto cover = head.removeFromLeft (40).toFloat();
        g.setColour (colour.withAlpha (0.16f));
        g.fillRoundedRectangle (cover, Radius::md + 2.0f);
        g.setColour (colour);
        g.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
        g.drawText (initialsOf (data.title), cover, juce::Justification::centred);
        head.removeFromLeft (Space::md);
        head.removeFromRight (more.isVisible() ? 26 : 0);
        g.setColour (Colours::text);
        g.setFont (Type::subtitle());
        g.drawText (data.title, head.removeFromTop (21), juce::Justification::bottomLeft, true);
        juce::StringArray meta;
        if (data.artist.isNotEmpty()) meta.add (data.artist);
        if (data.date.isNotEmpty()) meta.add (data.date);
        if (data.versions > 1) meta.add (juce::String (data.versions) + " versões"_u);
        g.setColour (Colours::textDim);
        g.setFont (Type::small());
        g.drawText (meta.joinIntoString ("  ·  "_u), head, juce::Justification::topLeft, true);

        r.removeFromTop (Space::md);
        if (data.processing)
        {
            auto line = r.removeFromTop (20);
            auto pct = juce::String (juce::roundToInt (data.progress * 100.0f)) + "%";
            g.setColour (Colours::textDim);
            g.setFont (Type::small());
            g.drawText (pct, line.removeFromRight (44), juce::Justification::centredRight);
            g.setColour (Colours::text);
            g.drawText (data.status, line, juce::Justification::centredLeft, true);
            r.removeFromTop (Space::xs);
            Paint::progress (g, r.removeFromTop (6).toFloat(), data.progress);
        }
        else
        {
            auto wave = r.removeFromTop (44).toFloat();
            g.setColour (Colours::background.withAlpha (0.5f));
            g.fillRoundedRectangle (wave, Radius::md);
            if (thumb != nullptr && thumb->getTotalLength() > 0)
            {
                g.setColour (colour.withAlpha (0.85f));
                thumb->drawChannel (g, wave.reduced (6.0f, 3.0f).toNearestInt(), 0.0, thumb->getTotalLength(), 0, 0.7f);
            }
            else
            {
                g.setColour (colour.withAlpha (0.35f));
                g.fillRect (wave.reduced (8.0f, 0.0f).withSizeKeepingCentre (wave.getWidth() - 16.0f, 1.0f));
            }
        }

        auto chipRow = getLocalBounds().reduced (Space::lg - 2).removeFromBottom (Chip::height).toFloat();
        for (auto& [text, style] : data.chips)
        {
            auto w = (float) Chip::idealWidth (text, false, false);
            if (w > chipRow.getWidth())
                break;
            Chip::paintChip (g, chipRow.removeFromLeft (w), text, style, false);
            chipRow.removeFromLeft (6.0f);
        }
    }

    void resized() override
    {
        more.setBounds (getWidth() - Space::lg - 26, Space::lg - 2 + 7, 28, 26);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked())
            return;
        if (e.mods.isPopupMenu() && ! data.processing)
        {
            if (home.onSongMenu)
                home.onSongMenu (data.entryId, this);
            return;
        }
        if (data.processing)
        {
            if (home.onOpenQueue)
                home.onOpenQueue();
        }
        else if (home.onOpenSong)
        {
            home.onOpenSong (data.entryId);
        }
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }

    HomeView& home;
    Data data;
    juce::Colour colour;
    juce::TextButton more;
    std::unique_ptr<juce::AudioThumbnail> thumb;
};

//==============================================================================
namespace
{
    /** A song going through the queue: the whole chain's progress, what runs now, one chip per step. */
    void fillQueueCard (HomeView::CardInfo& d, const BatchSong& song, const std::vector<JobState>& jobs, const SpeedTable& speeds)
    {
        auto p = songProgress (song, jobs, speeds);
        d.progress = p.fraction;
        if (p.state == "waiting")
            d.status = "Na fila"_u + (p.remaining >= 1 ? "  ·  "_u + formatEta (p.remaining) : juce::String());
        else
            d.status = "Etapa "_u + juce::String (juce::jmin (p.totalSteps, p.finishedSteps + 1)) + " de " + juce::String (p.totalSteps)
                       + (p.activeLabel.isNotEmpty() ? "  ·  "_u + p.activeLabel + ": " + p.activeMessage : juce::String())
                       + (p.remaining >= 1 ? "  ·  "_u + formatEta (p.remaining) : juce::String());
        d.chips.clear();
        for (auto& st : song.steps)
        {
            if (st.status == "done")
                d.chips.push_back ({ st.label + juce::String (" ✓"_u), Chip::Style::ok });
            else if (st.status == "active")
                d.chips.push_back ({ st.label, Chip::Style::accent });
            else if (st.status == "skipped")
                d.chips.push_back ({ st.label + " · pulada"_u, Chip::Style::neutral });
            else if (st.status == "error")
                d.chips.push_back ({ st.label + " · erro"_u, Chip::Style::warn });
            else
                d.chips.push_back ({ st.label, Chip::Style::outline });
        }
    }

    /** Queue songs shown as cards: the running one and the next few. */
    std::vector<BatchSong> queueSongsToShow (const std::vector<BatchSong>& all, int& hidden)
    {
        std::vector<BatchSong> shown;
        hidden = 0;
        for (auto& s : all)
        {
            auto st = s.state();
            if (st != "running" && st != "waiting")
                continue;
            if (shown.size() < 4)
                shown.push_back (s);
            else
                ++hidden;
        }
        return shown;
    }
}

HomeView::HomeView (HistoryStore& h, Session& s, juce::var& st) : history (h), session (s), settings (st)
{
    formats.registerBasicFormats();

    hero = std::make_unique<Hero> (*this);
    addAndMakeVisible (*hero);

    search = std::make_unique<SearchBox>();
    search->onClick = [this] { if (onSearch) onSearch(); };
    addAndMakeVisible (*search);

    libraryLink.getProperties().set ("variant", "subtle");
    libraryLink.onClick = [this] { if (onOpenLibrary) onOpenLibrary(); };
    addAndMakeVisible (libraryLink);

    viewport.setViewedComponent (&grid, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    history.addChangeListener (this);
    rebuild();
    startTimerHz (4);
}

HomeView::~HomeView()
{
    history.removeChangeListener (this);
}

void HomeView::chooseFile()
{
    auto chooser = std::make_shared<juce::FileChooser> ("Escolha uma ou mais músicas"_u, juce::File(), "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.m4a");
    juce::Component::SafePointer<HomeView> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe, chooser] (const juce::FileChooser& fc)
                          {
                              juce::StringArray paths;
                              for (auto& f : fc.getResults())
                                  paths.add (f.getFullPathName());
                              auto songs = collectAudioFiles (paths);
                              if (safe != nullptr && ! songs.isEmpty() && safe->onNewSongs)
                                  safe->onNewSongs (songs, safe->hero->getPreset());
                          });
}

void HomeView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuild();
}

void HomeView::timerCallback()
{
    if (session.getVersion() == lastSessionVersion)
        return;
    lastSessionVersion = session.getVersion();

    // Only progress moved: update the processing cards in place (rebuilding would reload every thumbnail).
    auto jobs = session.snapshot();
    juce::StringArray active;
    for (auto& j : jobs)
        if (j.isActive() && j.group.isEmpty())
            active.add (j.localId);
    int hidden = 0;
    auto queued = queueSongsToShow (session.batchSnapshot(), hidden);
    auto speeds = session.getSpeeds();
    for (auto& s : queued)
        active.add ("song:" + s.id);
    juce::StringArray shown;
    for (auto* c : cards)
        if (c->getData().processing)
            shown.add (c->getData().localJobId);
    active.sort (false); // compare as sets: cards are laid out oldest job first
    shown.sort (false);
    if (active != shown)
    {
        rebuild();
        return;
    }
    for (auto* c : cards)
        for (auto& s : queued)
            if (c->getData().processing && c->getData().localJobId == "song:" + s.id)
            {
                CardInfo d;
                fillQueueCard (d, s, jobs, speeds);
                if (&s == &queued.back() && hidden > 0)
                    d.chips.push_back ({ "+" + juce::String (hidden) + " na fila", Chip::Style::neutral });
                c->setProgress (d.progress, d.status);
                c->setChips (std::move (d.chips));
            }
    for (auto* c : cards)
        for (auto& j : jobs)
            if (c->getData().processing && j.localId == c->getData().localJobId)
                c->setProgress (j.progress, j.status == "running" ? (j.message.isNotEmpty() ? j.message : juce::String ("Processando…"_u))
                                                                  : juce::String ("Aguardando a IA…"_u));
}

void HomeView::rebuild()
{
    lastSessionVersion = session.getVersion();
    cards.clear();

    // In progress first: songs going through the queue (one card per song, its whole chain), then single jobs.
    auto jobs = session.snapshot();
    int hidden = 0;
    auto queued = queueSongsToShow (session.batchSnapshot(), hidden);
    auto speeds = session.getSpeeds();
    for (auto& s : queued)
    {
        SongCard::Data d;
        d.localJobId = "song:" + s.id;
        d.processing = true;
        auto [t, artist] = splitTitle (s.file.getFileNameWithoutExtension());
        d.title = t;
        d.artist = artist;
        CardInfo info;
        fillQueueCard (info, s, jobs, speeds);
        if (&s == &queued.back() && hidden > 0)
            info.chips.push_back ({ "+" + juce::String (hidden) + " na fila", Chip::Style::neutral });
        d.progress = info.progress;
        d.status = info.status;
        d.chips = std::move (info.chips);
        grid.addAndMakeVisible (cards.add (new SongCard (*this, std::move (d))));
    }
    for (auto it = jobs.rbegin(); it != jobs.rend(); ++it)
    {
        auto& j = *it;
        if (! j.isActive() || j.group.isNotEmpty())
            continue;
        SongCard::Data d;
        d.localJobId = j.localId;
        d.processing = true;
        auto [t, artist] = splitTitle (j.title.upToFirstOccurrenceOf ("  ·  "_u, false, false));
        d.title = t;
        d.artist = artist;
        d.progress = j.progress;
        d.status = j.status == "running" ? (j.message.isNotEmpty() ? j.message : juce::String ("Processando…"_u)) : juce::String ("Aguardando a IA…"_u);
        d.chips.push_back ({ j.title.fromFirstOccurrenceOf ("  ·  "_u, false, false), Chip::Style::accent });
        grid.addAndMakeVisible (cards.add (new SongCard (*this, std::move (d))));
    }

    // Then every song in the library, once (the newest version), newest first.
    std::map<juce::String, int> versions;
    std::vector<const HistoryEntry*> songs;
    for (auto* e : history.getEntries())
    {
        if (e->isDerived() && history.find (e->parent) != nullptr)
            continue;
        auto key = normalisedTitle (e->title);
        if (versions[key]++ == 0)
            songs.push_back (e);
    }
    songCount = (int) songs.size();
    for (auto* e : songs)
    {
        SongCard::Data d;
        d.entryId = e->id;
        auto [t, artist] = splitTitle (e->title);
        d.title = t;
        d.artist = artist;
        d.date = friendlyDate (e->finished);
        d.versions = versions[normalisedTitle (e->title)];
        // The original mix when it's there, else the stem that looks most like the whole song.
        if (juce::File (e->source).existsAsFile())
            d.thumbFile = juce::File (e->source);
        for (auto* name : { "Instrumental", "Other", "Drums", "Bass", "Guitar", "Piano" })
            if (d.thumbFile == juce::File())
                if (auto* o = e->findOutput (name); o != nullptr && o->file.existsAsFile())
                    d.thumbFile = o->file;
        for (auto& o : e->outputs)
            if (d.thumbFile == juce::File() && o.kind == "audio" && o.file.existsAsFile())
                d.thumbFile = o.file;
        int audio = 0;
        for (auto& o : e->outputs)
            audio += o.kind == "audio" ? 1 : 0;
        if (e->type == "separate")
            d.chips.push_back ({ juce::String::fromUTF8 ("✓ ") + juce::String (audio) + " stems", Chip::Style::ok });
        else
            d.chips.push_back ({ e->typeLabel(), e->isTranscription() ? Chip::Style::midi : Chip::Style::neutral });
        juce::StringArray seen;
        for (auto* c : history.childrenOf (e->id))
        {
            auto label = midiChipLabel (*c);
            if (! seen.contains (label))
            {
                seen.add (label);
                d.chips.push_back ({ label, c->isTranscription() ? Chip::Style::midi : Chip::Style::neutral });
            }
        }
        grid.addAndMakeVisible (cards.add (new SongCard (*this, std::move (d))));
        if (cards.size() >= 30)
            break;
    }

    libraryLink.setButtonText ("Ver biblioteca (" + juce::String (songCount) + ")  " + juce::String::fromUTF8 ("→"));
    libraryLink.setVisible (songCount > 0);
    resized();
    repaint();
}

void HomeView::layoutCards()
{
    auto w = viewport.getWidth() - viewport.getScrollBarThickness() - 2;
    auto columns = juce::jmax (1, (w + gap) / (cardMinWidth + gap));
    auto cardW = (w - gap * (columns - 1)) / columns;
    for (int i = 0; i < cards.size(); ++i)
        cards[i]->setBounds ((i % columns) * (cardW + gap), (i / columns) * (cardHeight + gap), cardW, cardHeight);
    auto rowsCount = (cards.size() + columns - 1) / columns;
    grid.setSize (juce::jmax (1, w), juce::jmax (1, rowsCount * (cardHeight + gap)));
}

void HomeView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (Space::xxl - 4, 0);
    g.setColour (Colours::text);
    g.setFont (Type::headline());
    g.drawText (juce::String ("Início"_u), r.removeFromTop (Space::xl + 40).withTrimmedTop (Space::xl), juce::Justification::centredLeft);

    g.setColour (Colours::text);
    g.setFont (Type::title());
    g.drawText (cards.isEmpty() ? juce::String() : juce::String ("Músicas recentes"_u), recentHeader, juce::Justification::centredLeft);

    if (cards.isEmpty())
        Paint::emptyState (g, viewport.getBounds(), "library", "Nenhuma música ainda"_u,
                           "Solte uma música acima. Em poucos minutos os stems estão prontos e ela aparece aqui."_u);
}

void HomeView::resized()
{
    auto r = getLocalBounds().reduced (Space::xxl - 4, 0);
    auto header = r.removeFromTop (Space::xl + 40).withTrimmedTop (Space::xl);
    search->setBounds (header.removeFromRight (juce::jmin (380, header.getWidth() / 2)).withSizeKeepingCentre (juce::jmin (380, header.getWidth() / 2), 36));
    r.removeFromTop (Space::lg);
    hero->setBounds (r.removeFromTop (getHeight() < 600 ? 156 : heroHeight));
    r.removeFromTop (Space::xl);
    recentHeader = r.removeFromTop (30);
    libraryLink.setBounds (recentHeader.withLeft (recentHeader.getRight() - 170).withSizeKeepingCentre (170, 28));
    r.removeFromTop (Space::sm);
    viewport.setBounds (r);
    layoutCards();
}

} // namespace sonidus
