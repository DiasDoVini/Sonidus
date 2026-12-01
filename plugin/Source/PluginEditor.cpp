#include "PluginEditor.h"
#include "StandaloneAudio.h"

using namespace sonidus;

namespace
{
    constexpr int headerHeight = 58;
    constexpr int sidebarWidth = 196;
}

SonidusEditor::SonidusEditor (SonidusProcessor& p)
    : AudioProcessorEditor (&p),
      sonidusProcessor (p),
      separatePanel (p.getUiSettings(), *history),
      drumsPanel (p.getUiSettings(), *history, [&p] { return p.getHostBpm(); }),
      notesPanel (p.getUiSettings(), *history, [&p] { return p.getHostBpm(); }),
      jobList (p.getSession()),
      libraryPanel (*history),
      studioView (p.getPlayer(), *history),
      analysisPanel (p.getUiSettings(), *history, p.getSession())
{
    setLookAndFeel (&lookAndFeel);

    separatePanel.onProcess = [this] (const juce::File& f, const juce::var& o) { submit ("separate", f, o); };
    drumsPanel.onProcess = [this] (const juce::File& f, const juce::var& o) { submit ("drums2midi", f, o); };
    notesPanel.onProcess = [this] (const juce::File& f, const juce::var& o) { submit ("notes2midi", f, o); };
    analysisPanel.onProcess = [this] (const juce::String& type, const juce::File& f, const juce::var& o) { submit (type, f, o); };
    analysisPanel.onOpenStudio = [this] (const juce::String& id) { openInStudio (id); };
    studioView.onAnalyze = [this] (const HistoryEntry& e)
    {
        auto& ui = sonidusProcessor.getUiSettings();
        submit (AnalysisPanel::jobTypeFor (ui), SongAnalysis::inputForEntry (e), AnalysisPanel::optionsFor (ui, e));
    };
    jobList.onOpenStudio = [this] (const juce::String& id, const juce::File& f) { openInStudio (id, f); };
    libraryPanel.onOpen = [this] (const juce::String& id) { openInStudio (id); };
    libraryPanel.onBeforeDelete = [this] (const juce::String& id)
    {
        // Windows won't delete files that are open for playback.
        auto* e = history->find (id);
        if (studioView.getOpenId() == id || (e != nullptr && e->parent == studioView.getOpenId()))
            studioView.close();
    };
    studioView.onConvertDrums = [this] (const juce::File& f)
    {
        auto& ui = sonidusProcessor.getUiSettings();
        auto* opts = new juce::DynamicObject();
        opts->setProperty ("source", "drums");
        opts->setProperty ("sensitivity", ui.getProperty ("drumsSensitivity", 0.5));
        opts->setProperty ("export_pieces", ui.getProperty ("drumsExportPieces", true));
        opts->setProperty ("bpm", (bool) ui.getProperty ("drumsUseHostBpm", true) ? sonidusProcessor.getHostBpm() : 0.0);
        submit ("drums2midi", f, juce::var (opts));
        studioView.notify ("Transcrição iniciada — o MIDI aparece aqui como nova pista quando terminar"_u);
    };
    studioView.onConvertNotes = [this] (const juce::File& f, const juce::String& instrument)
    {
        submit ("notes2midi", f, NotesPanel::optionsFor (sonidusProcessor.getUiSettings(), instrument,
                                                        sonidusProcessor.getHostBpm()));
        studioView.notify ("Transcrição iniciada — o MIDI aparece aqui como nova pista quando terminar"_u);
    };
    addChildComponent (separatePanel);
    addChildComponent (drumsPanel);
    addChildComponent (notesPanel);
    addChildComponent (libraryPanel);
    addChildComponent (studioView);
    addChildComponent (analysisPanel);
    addAndMakeVisible (jobList);

    tools = {
        { "Separar stems", &separatePanel },
        { "Bateria → MIDI"_u, &drumsPanel },
        { "Teclado & Baixo → MIDI"_u, &notesPanel },
        { "Biblioteca", &libraryPanel, true },
        { "Estúdio"_u, &studioView, true },
        { "BPM e tom", &analysisPanel, true },
        { "Click e guias", nullptr },
        { "Exportar VS", nullptr },
    };
    for (int i = 0; i < (int) tools.size(); ++i)
    {
        auto* b = toolButtons.add (new juce::TextButton (tools[(size_t) i].name));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        b->setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        b->setColour (juce::TextButton::buttonOnColourId, Colours::accentDim);
        b->setEnabled (tools[(size_t) i].panel != nullptr);
        if (tools[(size_t) i].panel == nullptr)
            b->setTooltip ("Em breve");
        b->onClick = [this, i] { selectTool (i); };
        addAndMakeVisible (b);
    }

    auto lastStudio = p.getUiSettings().getProperty ("studioEntry", "").toString();
    if (lastStudio.isNotEmpty() && history->find (lastStudio) != nullptr)
        studioView.open (lastStudio);

    // Saved by name: indices shift when a tool is added. Older settings only have the index.
    auto saved = (int) p.getUiSettings().getProperty ("tool", 0);
    auto savedName = p.getUiSettings().getProperty ("toolName", "").toString();
    for (size_t i = 0; i < tools.size(); ++i)
        if (savedName.isNotEmpty() && tools[i].name == savedName)
            saved = (int) i;
    selectTool (juce::isPositiveAndBelow (saved, (int) tools.size()) && tools[(size_t) saved].panel ? saved : 0);

    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        // The window is created right after the audio device; check it once everything is up.
        juce::Component::SafePointer<SonidusEditor> safe (this);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr)
                return;
            juce::String problem;
            ensureStandaloneAudioOutput (problem);
            if (problem.isNotEmpty())
                safe->studioView.notify (problem, true);
            safe->refreshOutputs();
        });
    }

    outputSelector.setTooltip ("Onde o Estúdio toca (só no app standalone)"_u);
    outputSelector.onChange = [this]
    {
        auto idx = outputSelector.getSelectedItemIndex();
        if (! juce::isPositiveAndBelow (idx, (int) outputChoices.size()))
            return;
        juce::String error;
        if (! selectStandaloneOutput (outputChoices[(size_t) idx], error))
            studioView.notify ("Não consegui abrir essa saída: "_u + error, true);
        refreshOutputs();
    };
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        addAndMakeVisible (outputSelector);

    // Opening the window is the signal that the user wants to work: warm the engine up now.
    p.getSession().getEngine().ensureRunning();
    timerCallback();
    startTimerHz (2);

    setResizable (true, true);
    setResizeLimits (980, 680, 2400, 1600);
    setSize (1200, 800);
}

SonidusEditor::~SonidusEditor()
{
    setLookAndFeel (nullptr);
}

void SonidusEditor::submit (const juce::String& type, const juce::File& input, const juce::var& options)
{
    sonidusProcessor.getSession().submit (type, input, options);
}

void SonidusEditor::refreshOutputs()
{
    outputChoices = listStandaloneOutputs();
    auto current = currentStandaloneOutput();
    outputSelector.clear (juce::dontSendNotification);
    for (int i = 0; i < (int) outputChoices.size(); ++i)
    {
        outputSelector.addItem (outputChoices[(size_t) i].name + (outputChoices[(size_t) i].type == "Windows Audio" ? juce::String()
                                                              : "  [" + outputChoices[(size_t) i].type + "]"), i + 1);
        if (outputChoices[(size_t) i].type == current.type && outputChoices[(size_t) i].name == current.name)
            outputSelector.setSelectedItemIndex (i, juce::dontSendNotification);
    }
    outputSelector.setTextWhenNothingSelected ("Nenhuma saída"_u);
    studioView.setOutputInfo (current.name.isNotEmpty() ? current.name : juce::String ("nenhuma"));
    repaint();
}

void SonidusEditor::openInStudio (const juce::String& entryId, const juce::File& anyOutput)
{
    history->reload(); // the job may have finished a moment ago
    auto id = entryId;
    if (history->find (id) == nullptr && anyOutput != juce::File())
        if (auto* e = history->findByOutput (anyOutput))
            id = e->id;
    juce::Logger::writeToLog ("openInStudio id=" + entryId + " file=" + anyOutput.getFullPathName() + " -> " + id
                              + " found=" + juce::String (history->find (id) != nullptr ? 1 : 0)
                              + " entries=" + juce::String ((int) history->getEntries().size()));
    studioView.open (id);
    if (auto* o = sonidusProcessor.getUiSettings().getDynamicObject())
        o->setProperty ("studioEntry", studioView.getOpenId());
    for (size_t i = 0; i < tools.size(); ++i)
        if (tools[i].panel == &studioView)
            selectTool ((int) i);
    studioView.grabKeyboardFocus();
}

void SonidusEditor::selectTool (int index)
{
    currentTool = index;
    for (int i = 0; i < (int) tools.size(); ++i)
    {
        toolButtons[i]->setToggleState (i == index, juce::dontSendNotification);
        if (auto* panel = tools[(size_t) i].panel)
            panel->setVisible (i == index);
    }
    if (auto* o = sonidusProcessor.getUiSettings().getDynamicObject())
    {
        o->setProperty ("tool", index);
        o->setProperty ("toolName", tools[(size_t) index].name);
    }
    resized();
}

void SonidusEditor::autoAnalyzeSeparations()
{
    // "Analisar automaticamente cada música separada": a separation that finishes in this window gets its
    // BPM, key and chords right away. Separations finished before the window opened are left alone.
    auto jobs = sonidusProcessor.getSession().snapshot();
    if (! separationsSeeded)
    {
        for (auto& j : jobs)
            if (j.type == "separate" && ! j.isActive())
                separationsSeen.insert (j.localId);
        separationsSeeded = true;
        return;
    }
    auto& ui = sonidusProcessor.getUiSettings();
    for (auto& j : jobs)
    {
        if (j.type != "separate" || j.isActive() || separationsSeen.count (j.localId) > 0)
            continue;
        if (j.status != "done" || j.outputs.empty() || ! AnalysisPanel::autoAnalyzeEnabled (ui))
        {
            separationsSeen.insert (j.localId);
            continue;
        }
        history->reload();
        auto* e = history->find (j.engineId);
        if (e == nullptr)
            continue; // the engine hasn't written the library yet: next tick
        separationsSeen.insert (j.localId);
        submit (AnalysisPanel::jobTypeFor (ui), SongAnalysis::inputForEntry (*e), AnalysisPanel::optionsFor (ui, *e));
        if (studioView.getOpenId() == e->id)
            studioView.setAnalysisPending (true);
    }
}

void SonidusEditor::timerCallback()
{
    autoAnalyzeSeparations();

    auto& engine = sonidusProcessor.getSession().getEngine();
    auto info = engine.getInfo();
    juce::String text, detail;
    juce::Colour colour;

    switch (engine.getStatus())
    {
        case EngineManager::Status::online:
            text = "IA local  ·  "_u + (info.device == "cuda" ? info.deviceName : juce::String ("CPU"));
            detail = "Engine " + info.version + " em 127.0.0.1:" + juce::String (engine.getClient().getPort());
            colour = Colours::ok;
            break;
        case EngineManager::Status::starting:
            text = "Iniciando engine de IA…"_u;
            detail = "Carregando PyTorch/CUDA (alguns segundos)";
            colour = Colours::warn;
            break;
        case EngineManager::Status::failed:
            text = "Engine com erro (clique para tentar de novo)";
            detail = engine.getLastError();
            colour = Colours::error;
            break;
        case EngineManager::Status::idle:
        default:
            text = "Engine em espera";
            detail = "Inicia sozinha ao processar";
            colour = Colours::textDim;
            break;
    }

    if (text != statusText || detail != statusDetail || colour != statusColour)
    {
        statusText = text;
        statusDetail = detail;
        statusColour = colour;
        repaint (0, 0, getWidth(), headerHeight);
    }
}

void SonidusEditor::mouseUp (const juce::MouseEvent& e)
{
    if (statusArea.contains (e.getPosition()))
        sonidusProcessor.getSession().getEngine().ensureRunning();
}

void SonidusEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop (headerHeight);
    g.setColour (Colours::sidebar);
    g.fillRect (header);
    g.setColour (Colours::outline);
    g.fillRect (header.removeFromBottom (1));

    // Wordmark.
    auto logo = header.reduced (20, 0).removeFromLeft (300);
    g.setColour (Colours::accent);
    g.fillEllipse (logo.removeFromLeft (16).withSizeKeepingCentre (12, 12).toFloat());
    logo.removeFromLeft (10);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (21.0f).withStyle ("Bold"));
    g.drawText ("SONIDUS", logo.removeFromLeft (110), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("canivete suíço para VS"_u, logo, juce::Justification::centredLeft);

    // Engine status pill.
    g.setFont (juce::FontOptions (13.0f));
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::FontOptions (13.0f), statusText, 0, 0);
    auto textW = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth());
    statusArea = juce::Rectangle<int> (getWidth() - 20 - (textW + 40), (headerHeight - 30) / 2, textW + 40, 30);
    g.setColour (Colours::panelHi);
    g.fillRoundedRectangle (statusArea.toFloat(), 15.0f);
    g.setColour (statusColour);
    g.fillEllipse (statusArea.toFloat().removeFromLeft (30).withSizeKeepingCentre (9, 9));
    g.setColour (Colours::text);
    g.drawText (statusText, statusArea.withTrimmedLeft (28).withTrimmedRight (12), juce::Justification::centredLeft);

    // Sidebar.
    auto side = bounds.removeFromLeft (sidebarWidth);
    g.setColour (Colours::sidebar);
    g.fillRect (side);
    g.setColour (Colours::outline);
    g.fillRect (side.removeFromRight (1));
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
    g.drawText ("FERRAMENTAS", side.reduced (18, 0).removeFromTop (44), juce::Justification::bottomLeft);
    g.drawText ("EM BREVE", juce::Rectangle<int> (18, toolButtons[firstComingSoon]->getY() - 28, sidebarWidth - 36, 22),
                juce::Justification::bottomLeft);

    if (outputSelector.isVisible())
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
        g.drawText ("SAÍDA DE ÁUDIO"_u, outputSelector.getBounds().translated (0, -24).withHeight (20).withTrimmedLeft (6),
                    juce::Justification::bottomLeft);
    }

    auto foot = getLocalBounds().removeFromBottom (36).removeFromLeft (sidebarWidth).reduced (18, 0);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText ("100% local  ·  offline"_u, foot, juce::Justification::centredLeft);
}

void SonidusEditor::resized()
{
    auto bounds = getLocalBounds();
    bounds.removeFromTop (headerHeight);

    auto side = bounds.removeFromLeft (sidebarWidth).reduced (12, 0);
    outputSelector.setBounds (side.getX(), side.getBottom() - 36 - 32, side.getWidth(), 30);
    side.removeFromTop (52);
    for (int i = 0; i < toolButtons.size(); ++i)
    {
        if (i == firstComingSoon)
            side.removeFromTop (40);
        toolButtons[i]->setBounds (side.removeFromTop (38));
        side.removeFromTop (4);
    }

    auto main = bounds.reduced (28, 22);
    auto& tool = tools[(size_t) currentTool];
    if (tool.fullPage)
    {
        jobList.setVisible (false);
        if (tool.panel == &studioView)
            studioView.setBounds (bounds.reduced (16, 10)); // lanes want every pixel
        else
            tool.panel->setBounds (main);
        return;
    }

    // Each tool gets exactly the height its controls need; the results list takes the rest.
    jobList.setVisible (true);
    auto panelHeight = tool.panel == &drumsPanel ? DrumsPanel::preferredHeight
                     : tool.panel == &notesPanel ? NotesPanel::preferredHeight
                                                 : SeparatePanel::preferredHeight;
    auto panelArea = main.removeFromTop (panelHeight);
    separatePanel.setBounds (panelArea);
    drumsPanel.setBounds (panelArea);
    notesPanel.setBounds (panelArea);
    main.removeFromTop (12);
    jobList.setBounds (main);
}
