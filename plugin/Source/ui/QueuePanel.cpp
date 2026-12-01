#include "QueuePanel.h"
#include "DropZone.h"

namespace sonidus
{

namespace
{
    // Mirrors SeparatePanel / engine separation.py PRESETS.
    struct Model { const char* id; juce::String label; };
    const std::vector<Model>& models()
    {
        static const std::vector<Model> list {
            { "full6", "Completo (6 stems)"_u },
            { "full6_bv", "Completo + backing vocals"_u },
            { "fast4", "Rápido (4 stems)"_u },
            { "vocals2", "Voz / Playback"_u },
        };
        return list;
    }

    juce::String formatLength (double s)
    {
        if (s <= 0)
            return {};
        auto t = (int) std::round (s);
        return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
    }

    juce::String formatEta (double s)
    {
        if (s < 1)
            return {};
        if (s < 60)
            return "~" + juce::String ((int) std::ceil (s / 5.0) * 5) + " s";
        if (s < 3600)
            return "~" + juce::String ((int) std::ceil (s / 60.0)) + " min";
        auto m = (int) std::ceil (s / 60.0);
        return "~" + juce::String (m / 60) + " h " + juce::String (m % 60).paddedLeft ('0', 2);
    }

    void styleSmall (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    }

    juce::Colour stateColour (const juce::String& state)
    {
        if (state == "done")
            return Colours::ok;
        if (state == "error")
            return Colours::error;
        if (state == "partial")
            return Colours::warn;
        if (state == "running")
            return Colours::accent;
        return Colours::textDim;
    }
}

//==============================================================================
StagedRow::StagedRow()
{
    for (auto* b : { &up, &down, &remove })
    {
        styleSmall (*b);
        addAndMakeVisible (b);
    }
    up.setTooltip ("Subir");
    down.setTooltip ("Descer");
    remove.setTooltip ("Tirar da lista");
    up.onClick = [this] { if (onMove) onMove (-1); };
    down.onClick = [this] { if (onMove) onMove (1); };
    remove.onClick = [this] { if (onRemove) onRemove(); };
}

void StagedRow::set (int i, const juce::File& f, double s, bool first, bool last)
{
    index = i;
    file = f;
    seconds = s;
    up.setEnabled (! first);
    down.setEnabled (! last);
    repaint();
}

void StagedRow::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().withTrimmedRight (3 * 30 + 8);
    g.setColour (Colours::outline.withAlpha (0.5f));
    g.fillRect (getLocalBounds().removeFromBottom (1));
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (juce::String (index + 1), r.removeFromLeft (28), juce::Justification::centred);
    g.drawText (formatLength (seconds), r.removeFromRight (46), juce::Justification::centredRight);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (file.getFileNameWithoutExtension(), r.withTrimmedRight (8), juce::Justification::centredLeft, true);
}

void StagedRow::resized()
{
    auto r = getLocalBounds().reduced (0, 3);
    remove.setBounds (r.removeFromRight (28));
    r.removeFromRight (2);
    down.setBounds (r.removeFromRight (28));
    r.removeFromRight (2);
    up.setBounds (r.removeFromRight (28));
}

//==============================================================================
SongRow::SongRow (Session& s) : session (s)
{
    for (auto* b : { &up, &down, &cancel, &retry, &folder, &remove })
    {
        styleSmall (*b);
        addChildComponent (b);
    }
    studio.setColour (juce::TextButton::buttonColourId, Colours::accent);
    addChildComponent (studio);

    up.setTooltip ("Processar antes");
    down.setTooltip ("Processar depois");
    cancel.setTooltip ("Cancela o que falta desta música (o que já terminou fica na Biblioteca)"_u);
    retry.setTooltip ("Roda de novo as etapas que falharam, foram puladas ou canceladas");
    studio.setTooltip ("Abre os stems e MIDIs desta música no Estúdio"_u);
    folder.setTooltip ("Abre a pasta com os arquivos");
    remove.setTooltip ("Tirar da fila (os arquivos continuam no disco)");

    up.onClick = [this] { session.moveSong (song.id, -1); };
    down.onClick = [this] { session.moveSong (song.id, 1); };
    cancel.onClick = [this] { session.cancelSong (song.id); };
    retry.onClick = [this] { session.retrySong (song.id); };
    studio.onClick = [this]
    {
        if (onOpenStudio && ! song.steps.empty() && ! song.steps.front().outputs.empty())
            onOpenStudio (song.rootEngineId(), song.steps.front().outputs.front().file);
    };
    folder.onClick = [this]
    {
        for (auto& s : song.steps)
            for (auto& o : s.outputs)
                if (o.file.existsAsFile())
                {
                    o.file.getParentDirectory().startAsProcess();
                    return;
                }
    };
    remove.onClick = [this]
    {
        auto id = song.id;
        auto* sess = &session;
        juce::MessageManager::callAsync ([sess, id] { sess->removeSong (id); }); // deletes this row
    };
}

void SongRow::update (const BatchSong& s, const std::map<juce::String, JobState>& jobsById, const SpeedTable& speeds,
                      bool first, bool last)
{
    song = s;
    state = song.state();

    auto progressOf = [&] (const BatchStep& step)
    {
        auto it = jobsById.find (step.localId);
        return it != jobsById.end() ? it->second.progress : 0.0f;
    };
    double total = 0;
    remaining = estimateRemaining (song, speeds, progressOf, &total);
    fraction = state == "waiting" ? 0.0f : total > 0 ? (float) juce::jlimit (0.0, 1.0, 1.0 - remaining / total) : 1.0f;

    // Status line: what runs now, or how it ended.
    int failed = 0, skipped = 0;
    juce::String activeMessage;
    for (auto& step : song.steps)
    {
        failed += step.status == "error" ? 1 : 0;
        skipped += step.status == "skipped" ? 1 : 0;
        if (step.status == "active")
            if (auto it = jobsById.find (step.localId); it != jobsById.end())
                activeMessage = step.label + ": " + it->second.message;
    }
    if (state == "running")
        statusText = (activeMessage.isNotEmpty() ? activeMessage : juce::String ("Entre etapas"))
                     + (remaining >= 1 ? "   ·   "_u + formatEta (remaining) : juce::String());
    else if (state == "waiting")
        statusText = "Na fila   ·   "_u + formatEta (remaining);
    else if (state == "done")
        statusText = "Concluída"_u + (skipped > 0 ? "   ·   "_u + juce::String (skipped) + " etapa(s) pulada(s)" : juce::String());
    else if (state == "partial")
        statusText = "Concluída com "_u + juce::String (failed) + " erro(s)"_u;
    else if (state == "error")
        statusText = "Falhou";
    else
        statusText = "Cancelada";

    // One pill per step.
    pills.clear();
    for (auto& step : song.steps)
    {
        Pill p;
        p.filled = step.status == "done" || step.status == "active";
        juce::String suffix;
        if (step.status == "done")
            p.colour = Colours::ok, suffix = juce::String (" ✓"_u);
        else if (step.status == "active")
        {
            p.colour = Colours::accent;
            suffix = " " + juce::String (juce::roundToInt (progressOf (step) * 100.0f)) + "%";
        }
        else if (step.status == "skipped")
            p.colour = Colours::textDim, suffix = " · pulada"_u;
        else if (step.status == "error")
            p.colour = Colours::error, suffix = " · erro"_u;
        else if (step.status == "cancelled")
            p.colour = Colours::textDim, suffix = " · cancelada"_u;
        else
            p.colour = Colours::textDim;
        p.text = step.label + suffix;
        p.tooltip = step.note.isNotEmpty() ? step.label + ": " + step.note : juce::String();
        pills.push_back (p);
    }

    const bool running = state == "running", waiting = state == "waiting";
    up.setVisible (waiting);
    down.setVisible (waiting);
    up.setEnabled (! first);
    down.setEnabled (! last);
    cancel.setVisible (running || waiting);
    retry.setVisible (state == "error" || state == "partial" || state == "cancelled" || (state == "done" && skipped > 0));
    studio.setVisible (song.rootEngineId().isNotEmpty() && ! running);
    folder.setVisible (! running && ! waiting && ! song.steps.empty() && ! song.steps.front().outputs.empty());
    remove.setVisible (! running);
    resized();
    repaint();
}

juce::String SongRow::getTooltip()
{
    auto pos = getMouseXYRelative();
    for (auto& p : pills)
        if (p.area.contains (pos))
            return p.tooltip;
    return song.file.getFullPathName();
}

void SongRow::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (0, 3);
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (state == "running" ? Colours::accentDim : Colours::outline);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);

    auto inner = r.reduced (14, 8);
    auto buttonsWidth = 0;
    for (auto* c : getChildren())
        if (c->isVisible())
            buttonsWidth = juce::jmax (buttonsWidth, inner.getRight() - c->getX());
    inner.removeFromRight (buttonsWidth + 10);

    auto line1 = inner.removeFromTop (20);
    g.setColour (stateColour (state));
    g.fillEllipse (line1.removeFromLeft (14).withSizeKeepingCentre (8, 8).toFloat());
    line1.removeFromLeft (4);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (14.5f).withStyle ("Bold"));
    auto nameWidth = juce::jmin (line1.getWidth() / 2, 320);
    g.drawText (song.file.getFileNameWithoutExtension(), line1.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (statusText, line1.withTrimmedLeft (10), juce::Justification::centredRight, true);

    inner.removeFromTop (6);
    auto bar = inner.removeFromTop (5).toFloat();
    g.setColour (Colours::panelHi);
    g.fillRoundedRectangle (bar, 2.5f);
    if (fraction > 0)
    {
        g.setColour (stateColour (state == "waiting" ? "running" : state));
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (5.0f, bar.getWidth() * fraction)), 2.5f);
    }

    inner.removeFromTop (8);
    auto pillRow = inner.removeFromTop (22);
    g.setFont (juce::FontOptions (12.0f));
    for (auto& p : pills)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (juce::FontOptions (12.0f), p.text, 0, 0);
        auto w = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth()) + 20;
        if (w > pillRow.getWidth())
            break;
        p.area = pillRow.removeFromLeft (w);
        pillRow.removeFromLeft (6);
        auto pr = p.area.toFloat().reduced (0.5f);
        g.setColour (p.filled ? p.colour.withAlpha (0.18f) : Colours::panelHi);
        g.fillRoundedRectangle (pr, pr.getHeight() * 0.5f);
        g.setColour (p.colour.withAlpha (p.filled ? 0.9f : 0.5f));
        g.drawRoundedRectangle (pr, pr.getHeight() * 0.5f, 1.0f);
        g.setColour (p.filled ? Colours::text : Colours::textDim);
        g.drawText (p.text, p.area, juce::Justification::centred);
    }
}

void SongRow::resized()
{
    auto r = getLocalBounds().reduced (14, 3).withSizeKeepingCentre (getWidth() - 28, 28);
    auto place = [&r] (juce::Button& b, int w)
    {
        if (! b.isVisible())
            return;
        b.setBounds (r.removeFromRight (w));
        r.removeFromRight (6);
    };
    place (remove, 28);
    place (cancel, 80);
    place (retry, 112);
    place (folder, 56);
    place (studio, 72);
    place (down, 28);
    place (up, 28);
}

//==============================================================================
QueuePanel::QueuePanel (Session& s, juce::var& st) : session (s), settings (st)
{
    for (auto* b : { &addFilesButton, &addFolderButton, &clearStagedButton, &clearDoneButton, &cancelAllButton })
    {
        styleSmall (*b);
        addAndMakeVisible (b);
    }
    addFilesButton.setTooltip ("Escolher uma ou várias músicas (Ctrl/Shift para selecionar várias)"_u);
    addFolderButton.setTooltip ("Todas as músicas de uma pasta (e subpastas)"_u);
    addFilesButton.onClick = [this] { chooseFiles (false); };
    addFolderButton.onClick = [this] { chooseFiles (true); };
    clearStagedButton.onClick = [this] { staged.clear(); rebuildStaged(); };
    clearDoneButton.onClick = [this] { session.clearFinishedSongs(); };
    cancelAllButton.setTooltip ("Cancela tudo o que falta na fila"_u);
    cancelAllButton.onClick = [this] { session.cancelSong ({}); };

    stagedView.setViewedComponent (&stagedContent, false);
    stagedView.setScrollBarsShown (true, false);
    addAndMakeVisible (stagedView);

    queueView.setViewedComponent (&queueContent, false);
    queueView.setScrollBarsShown (true, false);
    addAndMakeVisible (queueView);

    for (auto* l : { &modelLabel, &presetLabel })
    {
        l->setColour (juce::Label::textColourId, Colours::textDim);
        l->setFont (juce::FontOptions (13.0f));
        addAndMakeVisible (l);
    }
    modelLabel.setText ("Separar com", juce::dontSendNotification);
    presetLabel.setText ("Etapas", juce::dontSendNotification);

    for (int i = 0; i < (int) models().size(); ++i)
        modelBox.addItem (models()[(size_t) i].label, i + 1);
    modelBox.setSelectedItemIndex (0, juce::dontSendNotification);
    auto savedModel = settings.getProperty ("queueModel", settings.getProperty ("separatePreset", "full6")).toString();
    for (int i = 0; i < (int) models().size(); ++i)
        if (savedModel == models()[(size_t) i].id)
            modelBox.setSelectedItemIndex (i, juce::dontSendNotification);
    modelBox.onChange = [this] { saveChoices(); };
    addAndMakeVisible (modelBox);

    for (int i = 0; i < (int) chainPresets().size(); ++i)
        presetBox.addItem (chainPresets()[(size_t) i].name, i + 1);
    presetBox.addItem ("Personalizado", 100);
    presetBox.onChange = [this]
    {
        auto idx = presetBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow (idx, (int) chainPresets().size()))
            applyPreset (chainPresets()[(size_t) idx].id);
        saveChoices();
    };
    addAndMakeVisible (presetBox);

    for (auto& t : followUpSteps())
    {
        auto* toggle = stepToggles.add (new juce::ToggleButton ("+ " + t.name + "   (stem " + t.input.replace ("|", "/") + ")"));
        toggle->setTooltip (t.description);
        toggle->setColour (juce::ToggleButton::textColourId, Colours::text);
        toggle->onClick = [this] { syncPresetToToggles(); saveChoices(); };
        addAndMakeVisible (toggle);
    }
    auto savedSteps = juce::StringArray::fromTokens (settings.getProperty ("queueSteps", "drums,keys,bass").toString(), ",", "");
    for (int i = 0; i < (int) followUpSteps().size(); ++i)
        stepToggles[i]->setToggleState (savedSteps.contains (followUpSteps()[(size_t) i].id), juce::dontSendNotification);
    syncPresetToToggles();

    startButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    startButton.onClick = [this] { start(); };
    addAndMakeVisible (startButton);

    rebuildStaged();
    refreshQueue();
    startTimerHz (3);
}

QueuePanel::~QueuePanel()
{
    stopTimer();
}

void QueuePanel::applyPreset (const juce::String& id)
{
    for (auto& p : chainPresets())
        if (p.id == id)
            for (int i = 0; i < (int) followUpSteps().size(); ++i)
                stepToggles[i]->setToggleState (p.steps.contains (followUpSteps()[(size_t) i].id), juce::dontSendNotification);
}

void QueuePanel::syncPresetToToggles()
{
    juce::StringArray on;
    for (int i = 0; i < (int) followUpSteps().size(); ++i)
        if (stepToggles[i]->getToggleState())
            on.add (followUpSteps()[(size_t) i].id);
    for (int i = 0; i < (int) chainPresets().size(); ++i)
    {
        auto steps = chainPresets()[(size_t) i].steps;
        if (steps.size() == on.size() && std::all_of (on.begin(), on.end(), [&] (auto& id) { return steps.contains (id); }))
        {
            presetBox.setSelectedItemIndex (i, juce::dontSendNotification);
            return;
        }
    }
    presetBox.setSelectedId (100, juce::dontSendNotification);
}

void QueuePanel::saveChoices()
{
    auto* o = settings.getDynamicObject();
    if (o == nullptr)
        return;
    o->setProperty ("queueModel", models()[(size_t) juce::jmax (0, modelBox.getSelectedItemIndex())].id);
    juce::StringArray on;
    for (int i = 0; i < (int) followUpSteps().size(); ++i)
        if (stepToggles[i]->getToggleState())
            on.add (followUpSteps()[(size_t) i].id);
    o->setProperty ("queueSteps", on.joinIntoString (","));
}

std::vector<ChainStep> QueuePanel::buildChain() const
{
    auto* sepOptions = new juce::DynamicObject();
    sepOptions->setProperty ("preset", models()[(size_t) juce::jmax (0, modelBox.getSelectedItemIndex())].id);
    std::vector<ChainStep> chain { { "separate", {}, "Stems", juce::var (sepOptions) } };
    for (int i = 0; i < (int) followUpSteps().size(); ++i)
        if (stepToggles[i]->getToggleState())
            chain.push_back (followUpSteps()[(size_t) i].make (settings));
    return chain;
}

void QueuePanel::start()
{
    if (staged.empty())
        return;
    juce::Array<juce::File> files;
    for (auto& s : staged)
        files.add (s.file);
    session.enqueue (files, buildChain());
    staged.clear();
    rebuildStaged();
}

void QueuePanel::addFiles (const juce::Array<juce::File>& files)
{
    for (auto& f : files)
    {
        bool known = false;
        for (auto& s : staged)
            known |= s.file == f;
        if (! known)
            staged.push_back ({ f, audioFileSeconds (f) });
    }
    rebuildStaged();
}

void QueuePanel::chooseFiles (bool folders)
{
    auto start = staged.empty() ? juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                                : staged.back().file.getParentDirectory();
    chooser = std::make_unique<juce::FileChooser> (folders ? "Escolha uma pasta com músicas"_u : "Escolha as músicas"_u,
                                                   start, folders ? juce::String() : juce::String ("*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.m4a"));
    auto flags = juce::FileBrowserComponent::openMode
                 | (folders ? juce::FileBrowserComponent::canSelectDirectories
                            : juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems);
    juce::Component::SafePointer<QueuePanel> safe (this);
    chooser->launchAsync (flags, [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        juce::StringArray paths;
        for (auto& f : fc.getResults())
            paths.add (f.getFullPathName());
        safe->addFiles (collectAudioFiles (paths));
    });
}

bool QueuePanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).isDirectory() || DropZone::isAudioFile (juce::File (f)))
            return true;
    return false;
}

void QueuePanel::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    addFiles (collectAudioFiles (files));
    repaint();
}

void QueuePanel::rebuildStaged()
{
    while (stagedRows.size() > (int) staged.size())
        stagedRows.removeLast();
    while (stagedRows.size() < (int) staged.size())
    {
        auto* row = stagedRows.add (new StagedRow());
        stagedContent.addAndMakeVisible (row);
    }
    double total = 0;
    for (int i = 0; i < (int) staged.size(); ++i)
    {
        auto* row = stagedRows[i];
        row->set (i, staged[(size_t) i].file, staged[(size_t) i].seconds, i == 0, i == (int) staged.size() - 1);
        row->onMove = [this, i] (int delta)
        {
            auto j = juce::jlimit (0, (int) staged.size() - 1, i + delta);
            std::swap (staged[(size_t) i], staged[(size_t) j]);
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<QueuePanel> (this)]
                                             { if (safe) safe->rebuildStaged(); });
        };
        row->onRemove = [this, i]
        {
            staged.erase (staged.begin() + i);
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<QueuePanel> (this)]
                                             { if (safe) safe->rebuildStaged(); });
        };
        total += staged[(size_t) i].seconds;
    }
    auto n = (int) staged.size();
    startButton.setButtonText (n == 0 ? juce::String ("Processar")
                               : n == 1 ? juce::String ("Processar 1 música"_u)
                                        : "Processar " + juce::String (n) + " músicas"_u);
    startButton.setEnabled (n > 0);
    clearStagedButton.setEnabled (n > 0);
    resized();
    repaint();
}

void QueuePanel::refreshQueue()
{
    auto songs = session.batchSnapshot();
    auto speeds = session.getSpeeds();
    std::map<juce::String, JobState> jobsById;
    for (auto& j : session.snapshot())
        if (j.group.isNotEmpty())
            jobsById[j.localId] = j;

    // Rows are kept per song id, in queue order.
    bool sameOrder = songRows.size() == (int) songs.size();
    for (int i = 0; sameOrder && i < (int) songs.size(); ++i)
        sameOrder = songRows[i]->getSongId() == songs[(size_t) i].id;
    if (! sameOrder)
    {
        songRows.clear();
        for (size_t i = 0; i < songs.size(); ++i)
        {
            auto* row = songRows.add (new SongRow (session));
            row->onOpenStudio = [this] (const juce::String& id, const juce::File& f) { if (onOpenStudio) onOpenStudio (id, f); };
            queueContent.addAndMakeVisible (row);
        }
    }

    int done = 0, running = 0, waiting = 0, failed = 0;
    double remaining = 0;
    for (int i = 0; i < (int) songs.size(); ++i)
    {
        auto& song = songs[(size_t) i];
        auto state = song.state();
        done += state == "done" || state == "partial" ? 1 : 0;
        running += state == "running" ? 1 : 0;
        waiting += state == "waiting" ? 1 : 0;
        failed += state == "error" ? 1 : 0;
        remaining += estimateRemaining (song, speeds, [&] (const BatchStep& st)
        {
            auto it = jobsById.find (st.localId);
            return it != jobsById.end() ? it->second.progress : 0.0f;
        });
        bool firstWaiting = i == 0 || songs[(size_t) i - 1].state() != "waiting";
        bool lastWaiting = i == (int) songs.size() - 1 || songs[(size_t) i + 1].state() != "waiting";
        songRows[i]->update (song, jobsById, speeds, firstWaiting, lastWaiting);
    }

    if (songs.empty())
        queueSummary = "FILA";
    else
    {
        queueSummary = "FILA   ·   "_u + juce::String (done) + " de " + juce::String ((int) songs.size()) + " prontas";
        if (failed > 0)
            queueSummary << "   ·   "_u << failed << " com erro";
        if (running + waiting > 0 && remaining >= 1)
            queueSummary << "   ·   "_u << formatEta (remaining) << " restantes";
        if (running + waiting > 0 && session.getEngine().getStatus() == EngineManager::Status::failed)
            queueSummary << "   ·   pausada: engine com erro"_u;
    }
    cancelAllButton.setEnabled (running + waiting > 0);
    clearDoneButton.setEnabled ((int) songs.size() > running + waiting);
    resized();
    repaint (queueHeaderArea);
}

void QueuePanel::timerCallback()
{
    // Progress moves the session version on every poll; when idle nothing changes and nothing is redrawn.
    auto v = session.getVersion();
    if (v == lastVersion)
        return;
    lastVersion = v;
    refreshQueue();
}

void QueuePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText ("Fila de processamento", r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText ("Várias músicas de uma vez: separa cada uma e já roda as etapas seguintes nos stems. "
                "Continua com a janela fechada; tudo entra na Biblioteca."_u,
                r.removeFromTop (20), juce::Justification::centredLeft);

    // Songs to add.
    auto list = stagedArea.withTrimmedTop (34);
    g.setColour (dragOver ? Colours::accentDim.withAlpha (0.35f) : Colours::panel);
    g.fillRoundedRectangle (list.toFloat(), 8.0f);
    g.setColour (dragOver ? Colours::accent : Colours::outline);
    g.drawRoundedRectangle (list.toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
    g.drawText ("MÚSICAS"_u + (staged.empty() ? juce::String() : "  (" + juce::String ((int) staged.size()) + ")"),
                stagedArea.removeFromTop (28), juce::Justification::centredLeft);
    if (staged.empty())
    {
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText ("Arraste músicas ou pastas aqui (do Explorer ou do navegador do Live)\n"
                          "ou use + Músicas / + Pasta"_u, list.reduced (16), juce::Justification::centred, 3);
    }

    // Chain.
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
    g.drawText ("O QUE FAZER EM CADA UMA", chainArea.withHeight (28), juce::Justification::centredLeft);

    // Queue header.
    g.setColour (Colours::outline);
    g.fillRect (queueHeaderArea.withHeight (1));
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
    g.drawText (queueSummary, queueHeaderArea.withTrimmedTop (1), juce::Justification::centredLeft);

    if (songRows.isEmpty())
    {
        g.setFont (juce::FontOptions (13.5f));
        g.drawText ("Nada na fila.", queueView.getBounds().withHeight (40), juce::Justification::centredLeft);
    }
}

void QueuePanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (62);

    auto top = r.removeFromTop (246);
    chainArea = top.removeFromRight (juce::jmin (380, top.getWidth() / 2));
    top.removeFromRight (24);
    stagedArea = top;

    auto head = stagedArea.withHeight (28);
    clearStagedButton.setBounds (head.removeFromRight (64).withSizeKeepingCentre (64, 26));
    head.removeFromRight (6);
    addFolderButton.setBounds (head.removeFromRight (86).withSizeKeepingCentre (86, 26));
    head.removeFromRight (6);
    addFilesButton.setBounds (head.removeFromRight (100).withSizeKeepingCentre (100, 26));

    auto list = stagedArea.withTrimmedTop (34).reduced (8, 4);
    stagedView.setBounds (list);
    stagedContent.setBounds (0, 0, list.getWidth() - (staged.size() * 32 > (size_t) list.getHeight() ? 10 : 0),
                             (int) staged.size() * 32);
    for (int i = 0; i < stagedRows.size(); ++i)
        stagedRows[i]->setBounds (0, i * 32, stagedContent.getWidth(), 32);

    auto c = chainArea.withTrimmedTop (32);
    auto row = c.removeFromTop (30);
    modelLabel.setBounds (row.removeFromLeft (86));
    modelBox.setBounds (row);
    c.removeFromTop (8);
    row = c.removeFromTop (30);
    presetLabel.setBounds (row.removeFromLeft (86));
    presetBox.setBounds (row);
    c.removeFromTop (6);
    for (auto* t : stepToggles)
        t->setBounds (c.removeFromTop (26).withTrimmedLeft (82));
    startButton.setBounds (c.removeFromBottom (36));

    r.removeFromTop (18);
    queueHeaderArea = r.removeFromTop (34);
    auto qh = queueHeaderArea.withTrimmedTop (4);
    cancelAllButton.setBounds (qh.removeFromRight (110).withSizeKeepingCentre (110, 26));
    qh.removeFromRight (6);
    clearDoneButton.setBounds (qh.removeFromRight (140).withSizeKeepingCentre (140, 26));

    r.removeFromTop (4);
    queueView.setBounds (r);
    auto contentHeight = songRows.size() * SongRow::height;
    auto w = r.getWidth() - (contentHeight > r.getHeight() ? 10 : 0);
    queueContent.setBounds (0, 0, w, contentHeight);
    for (int i = 0; i < songRows.size(); ++i)
        songRows[i]->setBounds (0, i * SongRow::height, w, SongRow::height);
}

} // namespace sonidus
