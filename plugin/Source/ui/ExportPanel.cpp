#include "ExportPanel.h"
#include "Actions.h"
#include <map>

namespace sonidus
{

namespace
{
    void styleCaption (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, Colours::textDim);
        l.setFont (juce::FontOptions (13.0f));
    }

    const juce::StringArray kitPieces { "Kick", "Snare", "Toms", "Hi-Hat", "Ride", "Crash" };

    juce::String displayName (const juce::String& label)
    {
        static const std::map<juce::String, juce::String> names {
            { "Click", "Click" }, { "Guia", "Guia (voz)" }, { "Drums", "Bateria" }, { "Bass", "Baixo" },
            { "Guitar", "Guitarra" }, { "Piano", "Teclado" }, { "Other", "Outros" }, { "Instrumental", "Playback" },
            { "Vocals", "Voz" }, { "Lead Vocals", "Voz principal" }, { "Backing Vocals", "Vozes de apoio" } };
        auto it = names.find (label);
        return it != names.end() ? it->second : label;
    }
}

//==============================================================================
ExportPanel::TrackRow::TrackRow (ExportPanel& o, const juce::String& l, const juce::String& display) : owner (o), label (l)
{
    name.setText (display, juce::dontSendNotification);
    name.setFont (juce::FontOptions (13.5f));
    name.setColour (juce::Label::textColourId, Colours::text);
    addAndMakeVisible (name);

    mode.addItem ("Incluir", 1);
    mode.addItem ("Mudo", 2);
    mode.addItem ("Fora", 3);
    mode.setTooltip ("Mudo: o arquivo é exportado, mas não toca no L/R e entra mutado no Live (ex.: baixista ao vivo). "
                     "Fora: não é exportado."_u);
    auto s = owner.trackSettings (label);
    auto m = s.getProperty ("mode", "on").toString();
    mode.setSelectedId (m == "mute" ? 2 : m == "off" ? 3 : 1, juce::dontSendNotification);
    mode.onChange = [this] { store(); repaint(); };
    addAndMakeVisible (mode);

    gain.setRange (-24.0, 6.0, 0.5);
    gain.setValue ((double) s.getProperty ("gain_db", 0.0), juce::dontSendNotification);
    gain.setDoubleClickReturnValue (true, 0.0);
    gain.setTooltip ("Ganho desta pista na exportação (duplo clique volta a 0 dB)"_u);
    gain.onValueChange = [this] { store(); };
    addAndMakeVisible (gain);
    gainValue.setFont (juce::FontOptions (12.5f));
    gainValue.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (gainValue);
    store();
}

void ExportPanel::TrackRow::store()
{
    auto db = gain.getValue();
    gainValue.setText (db == 0.0 ? juce::String ("0 dB") : juce::String (db, 1) + " dB", juce::dontSendNotification);
    auto modeId = mode.getSelectedId();
    gain.setEnabled (modeId != 3);
    name.setColour (juce::Label::textColourId, modeId == 3 ? Colours::textDim : Colours::text);
    // Remembered per kind of track, for every song (e.g. "always without the bass").
    auto all = owner.settings.getProperty ("vsTracks", {});
    if (! all.isObject())
        all = juce::var (new juce::DynamicObject());
    auto* t = new juce::DynamicObject();
    t->setProperty ("mode", modeId == 2 ? "mute" : modeId == 3 ? "off" : "on");
    t->setProperty ("gain_db", db);
    all.getDynamicObject()->setProperty (label, juce::var (t));
    owner.save ("vsTracks", all);
}

void ExportPanel::TrackRow::paint (juce::Graphics& g)
{
    g.setColour (Colours::outline.withAlpha (0.5f));
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
}

void ExportPanel::TrackRow::resized()
{
    auto r = getLocalBounds().reduced (0, 3);
    name.setBounds (r.removeFromLeft (170));
    mode.setBounds (r.removeFromLeft (110));
    r.removeFromLeft (12);
    gainValue.setBounds (r.removeFromRight (60));
    gain.setBounds (r.removeFromLeft (juce::jmin (260, r.getWidth())));
}

//==============================================================================
ExportPanel::ExportPanel (juce::var& s, HistoryStore& h, Session& se)
    : settings (s), history (h), session (se),
      picker (h, "Música"_u, [] (const HistoryStore& hs) { return librarySongs (hs); })
{
    picker.onPick = [this] (const juce::File& f)
    {
        if (auto* e = history.findByOutput (f))
            setSong (e->isDerived() ? e->parent : e->id);
    };
    addAndMakeVisible (picker);
    styleCaption (songInfo, {});
    songInfo.setColour (juce::Label::textColourId, Colours::text);
    addAndMakeVisible (songInfo);

    styleCaption (tracksLabel, "Pistas");
    styleCaption (formatsLabel, "Formatos");
    styleCaption (optionsLabel, "Opções"_u);
    styleCaption (destLabel, "Salvar em");
    styleCaption (destInfo, {});
    styleCaption (countLabel, "Contagem");
    styleCaption (rateLabel, "Taxa");
    styleCaption (sideLabel, "Click no");

    trackView.setViewedComponent (&trackList, false);
    trackView.setScrollBarsShown (true, false);
    trackView.setScrollBarThickness (8);
    addAndMakeVisible (trackView);

    auto targets = settings.getProperty ("vsTargets", "folder,lr").toString();
    const std::initializer_list<std::pair<juce::ToggleButton*, const char*>> targetKeys {
        { &folderTarget, "folder" }, { &lrTarget, "lr" }, { &playbackTarget, "playback" }, { &liveTarget, "live" } };
    for (auto [b, key] : targetKeys)
    {
        b->setToggleState (juce::StringArray::fromTokens (targets, ",", "").contains (key), juce::dontSendNotification);
        b->onClick = [this]
        {
            juce::StringArray t;
            if (folderTarget.getToggleState()) t.add ("folder");
            if (lrTarget.getToggleState()) t.add ("lr");
            if (playbackTarget.getToggleState()) t.add ("playback");
            if (liveTarget.getToggleState()) t.add ("live");
            save ("vsTargets", t.joinIntoString (","));
            updateState();
        };
    }
    liveTarget.setTooltip ("Exporta a pasta de WAVs e cria no Live aberto uma faixa por pista (sem warp, no compasso 1), "
                           "o tempo e um marcador por seção. Precisa do Control Surface \"Sonidus\" ativo."_u);
    playbackTarget.setTooltip ("WAV 48 kHz / 24-bit com nomes em inglês (Click, Guide, Drums…), mapa de tempo em MIDI e "
                               "marcadores em CSV, como os apps de playback multipista esperam."_u);

    countIn.addItem ("Sem contagem", 1);
    countIn.addItem ("1 compasso", 2);
    countIn.addItem ("2 compassos", 3);
    countIn.setSelectedId ((int) settings.getProperty ("vsCountIn", 1) + 1, juce::dontSendNotification);
    countIn.onChange = [this] { save ("vsCountIn", countIn.getSelectedId() - 1); };
    countIn.setTooltip ("Compassos de click antes da música. O silêncio necessário é adicionado no começo de todas as pistas."_u);
    rate.addItem ("Original", 1);
    rate.addItem ("44,1 kHz", 2);
    rate.addItem ("48 kHz", 3);
    auto sr = (int) settings.getProperty ("vsRate", 0);
    rate.setSelectedId (sr == 44100 ? 2 : sr == 48000 ? 3 : 1, juce::dontSendNotification);
    rate.onChange = [this] { save ("vsRate", rate.getSelectedId() == 2 ? 44100 : rate.getSelectedId() == 3 ? 48000 : 0); };
    side.addItem ("Esquerdo (L)", 1);
    side.addItem ("Direito (R)", 2);
    side.setSelectedId (settings.getProperty ("vsSide", "left").toString() == "right" ? 2 : 1, juce::dontSendNotification);
    side.onChange = [this] { save ("vsSide", side.getSelectedId() == 2 ? "right" : "left"); };
    side.setTooltip ("Em qual lado do arquivo L/R ficam o click e a guia (a banda vai no outro)"_u);

    destButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    destButton.onClick = [this] { chooseFolder(); };
    destReset.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    destReset.setTooltip ("Voltar para a pasta da música"_u);
    destReset.onClick = [this] { save ("vsFolder", ""); updateState(); };

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        auto* song = history.find (songId);
        if (song == nullptr || ! onProcess)
            return;
        auto* o = new juce::DynamicObject();
        juce::Array<juce::var> targets, tracks;
        if (folderTarget.getToggleState()) targets.add ("folder");
        if (lrTarget.getToggleState()) targets.add ("lr");
        if (playbackTarget.getToggleState()) targets.add ("playback");
        if (liveTarget.getToggleState()) targets.add ("live");
        o->setProperty ("targets", targets);
        for (auto* r : rows)
        {
            auto t = trackSettings (r->label);
            auto* to = new juce::DynamicObject();
            to->setProperty ("label", r->label);
            to->setProperty ("mode", t.getProperty ("mode", "on"));
            to->setProperty ("gain_db", t.getProperty ("gain_db", 0.0));
            tracks.add (juce::var (to));
        }
        o->setProperty ("tracks", tracks);
        o->setProperty ("count_in", countIn.getSelectedId() - 1);
        o->setProperty ("sample_rate", settings.getProperty ("vsRate", 0));
        o->setProperty ("lr_side", side.getSelectedId() == 2 ? "right" : "left");
        o->setProperty ("stems", stemsOf (*song));
        o->setProperty ("title", song->title);
        o->setProperty ("out_dir", destination().getFullPathName());
        if (auto* click = clickEntryOf (history, songId))
            for (auto& out : click->outputs)
                if (out.kind == "grid" && out.file.existsAsFile())
                    o->setProperty ("grid_file", out.file.getFullPathName());
        onProcess (preferredStem (*song), juce::var (o));
    };

    for (juce::Component* c : { (juce::Component*) &tracksLabel, (juce::Component*) &formatsLabel, (juce::Component*) &optionsLabel,
                                (juce::Component*) &destLabel, (juce::Component*) &destInfo, (juce::Component*) &countLabel,
                                (juce::Component*) &rateLabel, (juce::Component*) &sideLabel, (juce::Component*) &folderTarget,
                                (juce::Component*) &lrTarget, (juce::Component*) &playbackTarget, (juce::Component*) &liveTarget,
                                (juce::Component*) &countIn, (juce::Component*) &rate, (juce::Component*) &side,
                                (juce::Component*) &destButton, (juce::Component*) &destReset, (juce::Component*) &process,
                                (juce::Component*) &status })
        addAndMakeVisible (c);
    styleCaption (status, {});

    history.addChangeListener (this);
    setSong (settings.getProperty ("vsSong", "").toString());
    startTimer (500);
}

void ExportPanel::setSongFile (const juce::File& f)
{
    auto* e = history.findByOutput (f);
    if (e == nullptr)
        for (auto* entry : history.getEntries())
            if (! entry->isDerived() && entry->source.isNotEmpty() && juce::File (entry->source) == f)
                e = entry;
    if (e != nullptr)
        setSong (e->isDerived() ? e->parent : e->id);
}

void ExportPanel::timerCallback()
{
    // Exportar VS with the Ableton Live target: build the tracks once the files are on disk. Only jobs seen
    // running in this window, so reopening a set never re-sends an old export.
    for (auto& j : session.snapshot())
    {
        if (j.type != "vsexport")
            continue;
        if (j.isActive())
            runningExports.insert (j.localId);
        else if (runningExports.erase (j.localId) > 0 && j.status == "done")
            sendToLive (j);
    }
}

void ExportPanel::sendToLive (const JobState& job)
{
    juce::File manifest;
    for (auto& o : job.outputs)
        if (o.kind == "live")
            manifest = o.file;
    auto m = juce::JSON::parse (manifest);
    if (! m.isObject())
        return;
    if (live->getStatus() == LiveBridge::Status::unavailable)
    {
        showStatus ("Arquivos exportados, mas o Live não respondeu: ative o Control Surface \"Sonidus\""_u, true);
        return;
    }
    juce::Component::SafePointer<ExportPanel> safe (this);
    auto tracks = m.getProperty ("tracks", {});
    auto total = tracks.isArray() ? tracks.size() : 0;
    auto done = std::make_shared<int> (0);
    auto failed = std::make_shared<juce::String>();
    auto report = [safe, done, failed, total] (bool ok, const juce::String& msg)
    {
        if (! ok && failed->isEmpty())
            *failed = msg;
        if (safe == nullptr)
            return;
        ++*done;
        if (failed->isNotEmpty())
            safe->showStatus ("Live: " + *failed, true);
        else if (*done > total)
            safe->showStatus ("No Live: " + juce::String (total) + " faixas, tempo e marcadores");
        else
            safe->showStatus ("Enviando para o Live… "_u + juce::String (*done) + "/" + juce::String (total + 1));
    };
    live->setSong ((double) m.getProperty ("tempo", 120.0), (int) m.getProperty ("signature", 4), m.getProperty ("locators", {}), report);
    for (int i = 0; i < total; ++i)
    {
        auto t = tracks[i];
        live->importAudio (t.getProperty ("name", "").toString(), juce::File (t.getProperty ("path", "").toString()), report,
                           (bool) t.getProperty ("mute", false));
    }
}

ExportPanel::~ExportPanel()
{
    history.removeChangeListener (this);
}

void ExportPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Click e guias may have just finished for this song (its grid is used), or the song was deleted.
    if (songId.isNotEmpty() && history.find (songId) == nullptr)
        setSong ({});
    else
        updateState();
}

juce::var ExportPanel::trackSettings (const juce::String& label) const
{
    auto t = settings.getProperty ("vsTracks", {}).getProperty (label, {});
    if (t.isObject())
        return t;
    auto* d = new juce::DynamicObject();
    d->setProperty ("mode", label == "Instrumental" ? "off" : "on");
    d->setProperty ("gain_db", label == "Guia" ? -2.0 : 0.0);
    return juce::var (d);
}

void ExportPanel::setSong (const juce::String& id)
{
    auto* e = history.find (id);
    songId = e != nullptr ? e->id : juce::String();
    save ("vsSong", songId);
    rebuildTracks();
    updateState();
}

void ExportPanel::rebuildTracks()
{
    rows.clear();
    auto* e = history.find (songId);
    if (e == nullptr)
        return;
    juce::StringArray labels { "Click", "Guia" };
    for (auto& o : e->outputs)
        if (o.kind == "audio" && o.file.existsAsFile() && ! kitPieces.contains (o.name) && ! labels.contains (o.name))
            labels.add (o.name);
    for (auto& l : labels)
        trackList.addAndMakeVisible (rows.add (new TrackRow (*this, l, displayName (l))));
    resized();
}

juce::File ExportPanel::destination() const
{
    juce::File chosen (settings.getProperty ("vsFolder", "").toString());
    if (chosen.isDirectory())
        return chosen;
    if (auto* e = history.find (songId))
        return e->folder().getChildFile ("VS");
    return {};
}

void ExportPanel::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Onde salvar as exportações"_u, destination());
    juce::Component::SafePointer<ExportPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;
        safe->save ("vsFolder", fc.getResult().getFullPathName());
        safe->updateState();
    });
}

void ExportPanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void ExportPanel::updateState()
{
    auto* e = history.find (songId);
    juce::String info;
    if (e == nullptr)
        info = "Escolha uma música separada em stems"_u;
    else
    {
        auto* click = clickEntryOf (history, songId);
        info = e->title + "  ·  "_u
               + (click != nullptr ? "click e seções do Click e guias"_u
                                   : "sem Click e guias ainda: tempo e seções detectados na exportação"_u);
    }
    songInfo.setText (info, juce::dontSendNotification);
    destInfo.setText (e != nullptr ? destination().getFullPathName() : juce::String(), juce::dontSendNotification);
    destReset.setVisible (juce::File (settings.getProperty ("vsFolder", "").toString()).isDirectory());
    side.setEnabled (lrTarget.getToggleState());
    const bool anyTarget = folderTarget.getToggleState() || lrTarget.getToggleState() || playbackTarget.getToggleState()
                           || liveTarget.getToggleState();
    process.setEnabled (e != nullptr && anyTarget);
    resized();
    repaint();
}

void ExportPanel::showStatus (const juce::String& text, bool isError)
{
    status.setText (text, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, isError ? Colours::error : Colours::ok);
}

void ExportPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText ("Exportar VS", r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText ("Stems, click e guia alinhados na mesma amostra, com a mesma duração e taxa: prontos para o palco."_u,
                r.removeFromTop (20), juce::Justification::centredLeft, true);
    if (rows.isEmpty())
    {
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("As pistas da música aparecem aqui."_u, trackView.getBounds(), juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (trackView.getBounds().toFloat().expanded (6.0f, 2.0f), 6.0f);
    }
}

void ExportPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    constexpr int captionW = 100;

    auto rp = r.removeFromTop (30);
    picker.setBounds (rp);
    r.removeFromTop (4);
    songInfo.setBounds (r.removeFromTop (22).withTrimmedLeft (captionW));
    r.removeFromTop (8);

    auto rt = r.removeFromTop (6 * 30 + 4);
    tracksLabel.setBounds (rt.removeFromLeft (captionW).removeFromTop (30));
    trackView.setBounds (rt.withWidth (juce::jmin (640, rt.getWidth())).reduced (6, 2));
    auto w = trackView.getWidth() - (rows.size() > 6 ? trackView.getScrollBarThickness() + 4 : 0);
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * 30, w, 30);
    trackList.setSize (w, juce::jmax (1, rows.size() * 30));
    r.removeFromTop (12);

    auto rf = r.removeFromTop (56);
    formatsLabel.setBounds (rf.removeFromLeft (captionW).removeFromTop (26));
    auto col1 = rf.removeFromLeft (juce::jmin (380, rf.getWidth() / 2));
    folderTarget.setBounds (col1.removeFromTop (26));
    col1.removeFromTop (4);
    lrTarget.setBounds (col1.removeFromTop (26));
    playbackTarget.setBounds (rf.removeFromTop (26));
    rf.removeFromTop (4);
    liveTarget.setBounds (rf.removeFromTop (26));
    r.removeFromTop (10);

    auto ro = r.removeFromTop (30);
    optionsLabel.setBounds (ro.removeFromLeft (captionW));
    countLabel.setBounds (ro.removeFromLeft (70));
    countIn.setBounds (ro.removeFromLeft (140));
    ro.removeFromLeft (16);
    rateLabel.setBounds (ro.removeFromLeft (40));
    rate.setBounds (ro.removeFromLeft (110));
    ro.removeFromLeft (16);
    sideLabel.setBounds (ro.removeFromLeft (62));
    side.setBounds (ro.removeFromLeft (130));
    r.removeFromTop (10);

    auto rd = r.removeFromTop (30);
    destLabel.setBounds (rd.removeFromLeft (captionW));
    destButton.setBounds (rd.removeFromLeft (100));
    rd.removeFromLeft (6);
    if (destReset.isVisible())
    {
        destReset.setBounds (rd.removeFromLeft (28));
        rd.removeFromLeft (6);
    }
    destInfo.setBounds (rd);
    r.removeFromTop (12);
    auto rb = r.removeFromTop (34).withTrimmedLeft (captionW);
    process.setBounds (rb.removeFromLeft (200));
    rb.removeFromLeft (14);
    status.setBounds (rb);
}

//==============================================================================
// "Exportar VS" in the action registry: tool page, Estúdio (Música) and the suggestion once the click exists.
static ActionRegistry::Registration registration ([] (ActionRegistry& registry, ActionHost& host)
{
    auto page = std::make_unique<ExportPanel> (host.getSettings(), host.getHistory(), host.getSession());
    auto* panel = page.get();
    auto* h = &host;

    panel->onProcess = [h, panel] (const juce::File& f, const juce::var& options)
    {
        panel->showStatus ({});
        h->submit ("vsexport", f, options);
    };

    Action a;
    a.id = "export_vs";
    a.label = "Exportar VS";
    a.description = "Stems, click e guia alinhados: pasta de WAVs, arquivo L/R, apps de playback ou Live"_u;
    a.icon = "export";
    a.colour = Colours::accent;
    a.group = "Montar o VS";
    a.order = 140;
    a.pageHeight = ExportPanel::preferredHeight;
    a.setPageFile = [panel] (const juce::File& f) { panel->setSongFile (f); };
    a.forSong = [] (const ActionContext& c) { return preferredStem (*c.song).existsAsFile(); };
    a.run = [h] (const ActionContext& c) { h->openPage ("export_vs", preferredStem (*c.song)); };
    a.suggest = [] (const ActionContext& c) -> juce::String
    {
        if (c.hasDerived ("click") && ! c.hasDerived ("vsexport") && preferredStem (*c.song).existsAsFile())
            return "Click e guias prontos. Exportar o VS com stems, click e guia alinhados?"_u;
        return {};
    };
    registry.add (std::move (a), std::move (page));
});

} // namespace sonidus
