#include "PluginEditor.h"
#include "I18n.h"
#include "StandaloneAudio.h"
#include "ui/SheetPanel.h"

using namespace sonidus;

namespace
{
    constexpr int pagePadding = Space::xxl - 4;
    constexpr int autoCollapseWidth = 1060; // below this the Actions panel shrinks to icons

    juce::String pageForLegacyTool (const juce::String& name, int index)
    {
        // Settings saved by the previous UI (a list of tools in a sidebar).
        // Names were stored in Portuguese by older versions, so both languages are accepted here.
        if (name == "Separar stems" || name == tr ("Separate stems") || (name.isEmpty() && index == 0)) return "tool:separate";
        if (name == "Bateria → MIDI" || name == tr ("Drums → MIDI") || (name.isEmpty() && index == 1)) return "tool:drums2midi";
        if (name == "Teclado & Baixo → MIDI" || name == "Notas → MIDI" || name == tr ("Keys & Bass → MIDI") || name == tr ("Notes → MIDI") || (name.isEmpty() && index == 2))
            return "tool:notes2midi";
        if (name == "Biblioteca" || name == "Library" || (name.isEmpty() && index == 3)) return "library";
        if (name == "Estúdio"_u || name == tr ("Studio") || (name.isEmpty() && index == 4)) return "studio";
        return "home";
    }
}

SonidusEditor::SonidusEditor (SonidusProcessor& p)
    : AudioProcessorEditor (&p),
      sonidusProcessor (p),
      separatePanel (p.getUiSettings(), *history),
      drumsPanel (p.getUiSettings(), *history, [&p] { return p.getHostBpm(); }),
      notesPanel (p.getUiSettings(), *history, [&p] { return p.getHostBpm(); }),
      jobList (p.getSession()),
      queuePanel (p.getSession(), p.getUiSettings()),
      libraryPanel (*history),
      studioView (p.getPlayer(), *history),
      home (*history, p.getSession(), p.getUiSettings()),
      toolsView (actions),
      dock (p.getSession())
{
    SonidusLookAndFeel::installDefaultFont();
    setLookAndFeel (&lookAndFeel);

    // --- Actions: the built-in ones, then whatever feature code registered (ActionRegistry::Registration).
    {
        BuiltInPages pages;
        pages.separate = &separatePanel;
        pages.separateHeight = SeparatePanel::preferredHeight;
        pages.separateSetFile = [this] (const juce::File& f) { separatePanel.setFile (f); };
        pages.drums = &drumsPanel;
        pages.drumsHeight = DrumsPanel::preferredHeight;
        pages.drumsSetFile = [this] (const juce::File& f) { drumsPanel.setFile (f); };
        pages.notes = &notesPanel;
        pages.notesHeight = NotesPanel::preferredHeight;
        pages.notesSetFile = [this] (const juce::File& f) { notesPanel.setFile (f); };
        registerBuiltInActions (actions, *this, pages);
        for (auto& factory : ActionRegistry::factories())
            factory (actions, *this);
        for (auto& a : actions.all())
            if (a.page != nullptr)
                addChildComponent (a.page);
        toolsView.refresh();
    }

    separatePanel.onProcess = [this] (const juce::File& f, const juce::var& o) { submit ("separate", f, o); };
    drumsPanel.onProcess = [this] (const juce::File& f, const juce::var& o) { submit ("drums2midi", f, o); };
    notesPanel.onProcess = [this] (const juce::File& f, const juce::var& o) { submit ("notes2midi", f, o); };
    jobList.onOpenStudio = [this] (const juce::String& id, const juce::File& f) { openResult (id, f); };
    // Running queue jobs show in their song's row; once done they're listed with the other results.
    jobList.filter = [] (const JobState& j) { return j.group.isEmpty() || ! j.isActive(); };
    queuePanel.onOpenStudio = [this] (const juce::String& id, const juce::File& f) { openResult (id, f); };
    queuePanel.onLayoutChanged = [this] { if (page == "queue") resized(); };
    separatePanel.onManyFiles = [this] (const juce::Array<juce::File>& files)
    {
        queuePanel.addFiles (files);
        selectPage ("queue");
    };
    libraryPanel.onOpen = [this] (const juce::String& id) { openSong (id); };
    libraryPanel.onMakeScore = [this] (const juce::String& id) { SheetPanel::scoreOfEntry (*this, id); };
    libraryPanel.onOpenScore = [] (const juce::File& f) { SheetPanel::openScore (f); };
    libraryPanel.onBeforeDelete = [this] (const juce::String& id)
    {
        // Windows won't delete files that are open for playback.
        auto* e = history->find (id);
        if (studioView.getOpenId() == id || (e != nullptr && e->parent == studioView.getOpenId()))
            studioView.close();
    };

    // The lanes' own "→ MIDI" buttons run the same actions as the Actions panel.
    auto selectLaneWithFile = [this] (const juce::File& f)
    {
        for (int i = 0; i < studioView.getNumTracks(); ++i)
            if (studioView.getTrack (i)->file == f)
                studioView.selectTrack (i);
    };
    studioView.onConvertDrums = [this, selectLaneWithFile] (const juce::File& f) { selectLaneWithFile (f); runAction ("drums2midi"); };
    studioView.onConvertNotes = [this, selectLaneWithFile] (const juce::File& f, const juce::String&) { selectLaneWithFile (f); runAction ("notes2midi"); };
    studioView.onSelectionChanged = [this] { triggerAsyncUpdate(); };
    studioView.onLaneMenu = [this] (int track, juce::Component* anchor) { showLaneMenu (track, anchor); };

    // --- Shell.
    rail.setItems ({
        { "home", tr ("Home"), "home", tr ("Home: drop a song, recent songs (Ctrl+1)") },
        { "library", tr ("Library"), "library", tr ("All processed songs (Ctrl+2)") },
        { "studio", tr ("Studio"), "studio", tr ("The open song: tracks, actions and Live (Ctrl+3)") },
        { "queue", tr ("Queue"), "queue", tr ("Jobs and results (Ctrl+4)") },
        { "tools", tr ("Tools"), "tools", tr ("All tools (Ctrl+5)") },
    });
    rail.onSelect = [this] (const juce::String& id) { selectPage (id); };
    rail.onSettings = [this] (juce::Component* anchor) { showSettingsMenu (anchor); };
    addAndMakeVisible (rail);

    home.onNewSongs = [this] (const juce::Array<juce::File>& files, const juce::String& preset)
    {
        // Through the queue: the chosen chain (Home chips / Queue) runs on each song after the separation.
        auto steps = savedChainSteps (getSettings());
        getSession().enqueue (files, buildChain (getSettings(), preset, steps));
        notify (files.size() == 1 ? tr ("Separating \"") + files.getFirst().getFileNameWithoutExtension() + tr ("\" — follow progress in the bar below")
                                  : juce::String (files.size()) + tr (" songs queued — follow them in the Queue"));
    };
    home.onOpenSong = [this] (const juce::String& id) { openSong (id); };
    home.onOpenTool = [this] (const juce::String& id, const juce::File& f) { openPage (id, f); };
    home.onOpenLibrary = [this] { selectPage ("library"); };
    home.onOpenQueue = [this] { selectPage ("queue"); };
    home.onSearch = [this] { openPalette(); };
    home.onSongMenu = [this] (const juce::String& id, juce::Component* anchor) { showSongMenu (id, anchor); };
    addChildComponent (home);

    toolsView.onOpen = [this] (const juce::String& id) { openPage (id); };
    addChildComponent (toolsView);

    actionsPanel.onRun = [this] (const juce::String& id) { runAction (id); };
    actionsPanel.onAcceptSuggestion = [this] (const juce::String& id) { runAction (id, true); };
    actionsPanel.onDismiss = [this] (const juce::String& id)
    {
        dismissedSuggestions.add (studioView.getOpenId() + "/" + id);
        triggerAsyncUpdate();
    };
    actionsPanel.onCollapsedChanged = [this] (bool c)
    {
        inspectorPreference = c ? 1 : 0;
        if (auto* o = getSettings().getDynamicObject())
            o->setProperty ("inspector", inspectorPreference);
        resized();
    };
    inspectorPreference = (int) getSettings().getProperty ("inspector", -1);
    addChildComponent (actionsPanel);

    dock.onOpenQueue = [this] { selectPage ("queue"); };
    dock.onOpenResult = [this] (const juce::String& id, const juce::File& f) { openResult (id, f); };
    dock.onActiveCountChanged = [this] { rail.setBadge ("queue", dock.getActiveCount()); };
    rail.setBadge ("queue", dock.getActiveCount());
    addAndMakeVisible (dock);

    backButton.setButtonText (tr ("Back"));
    backButton.getProperties().set ("icon", "left");
    backButton.getProperties().set ("variant", "subtle");
    backButton.setTooltip ("Esc");
    backButton.onClick = [this] { goBack(); };
    addChildComponent (backButton);

    studioEmptyButton.setButtonText (tr ("View recent songs"));
    studioEmptyButton.getProperties().set ("variant", "primary");
    studioEmptyButton.getProperties().set ("icon", "home");
    studioEmptyButton.onClick = [this] { selectPage ("home"); };
    addChildComponent (studioEmptyButton);

    addChildComponent (jobList);
    addChildComponent (queuePanel);
    addChildComponent (libraryPanel);
    addChildComponent (studioView);
    addChildComponent (palette);
    addChildComponent (shortcutsSheet);

    history->addChangeListener (this);

    auto lastStudio = p.getUiSettings().getProperty ("studioEntry", "").toString();
    if (lastStudio.isNotEmpty() && history->find (lastStudio) != nullptr)
        studioView.open (lastStudio);

    // Where the user was. Older settings remember a tool of the previous sidebar instead.
    auto& ui = p.getUiSettings();
    auto saved = ui.getProperty ("page", "").toString();
    if (saved.isEmpty() && (ui.hasProperty ("toolName") || ui.hasProperty ("tool")))
        saved = pageForLegacyTool (ui.getProperty ("toolName", "").toString(), (int) ui.getProperty ("tool", 0));
    if (saved.startsWith ("tool:"))
    {
        toolId = saved.fromFirstOccurrenceOf (":", false, false);
        saved = actions.find (toolId) != nullptr && actions.find (toolId)->page != nullptr ? "tool" : "home";
    }
    selectPage (saved.isNotEmpty() ? saved : juce::String ("home"), false);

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
                safe->notify (problem, true);
            safe->refreshOutputs();
        });
    }

    // Opening the window is the signal that the user wants to work: warm the engine up now.
    p.getSession().getEngine().ensureRunning();
    setWantsKeyboardFocus (true);
    startTimerHz (4);

    setResizable (true, true);
    setResizeLimits (720, 500, 2600, 1800);
    setSize (1200, 800);
}

SonidusEditor::~SonidusEditor()
{
    history->removeChangeListener (this);
    cancelPendingUpdate();
    for (auto& a : actions.all())
        if (a.page != nullptr)
            removeChildComponent (a.page);
    setLookAndFeel (nullptr);
}

//==============================================================================
void SonidusEditor::submit (const juce::String& type, const juce::File& input, const juce::var& options)
{
    sonidusProcessor.getSession().submit (type, input, options);
}

void SonidusEditor::notify (const juce::String& message, bool isError)
{
    if (page == "studio" && studioView.getOpenId().isNotEmpty())
    {
        studioView.notify (message, isError);
        return;
    }
    toast = message;
    toastIsError = isError;
    toastUntil = juce::Time::getMillisecondCounter() + 6000;
    repaint();
}

void SonidusEditor::openSong (const juce::String& entryId)
{
    openResult (entryId);
}

void SonidusEditor::openResult (const juce::String& entryId, const juce::File& anyOutput)
{
    if (anyOutput.hasFileExtension (".musicxml")) // sheet music opens in its own app, not in the Studio
        return SheetPanel::openScore (anyOutput);
    history->reload(); // the job may have finished a moment ago
    auto id = entryId;
    if (history->find (id) == nullptr && anyOutput != juce::File())
        if (auto* e = history->findByOutput (anyOutput))
            id = e->id;
    studioView.open (id);
    if (auto* o = getSettings().getDynamicObject())
        o->setProperty ("studioEntry", studioView.getOpenId());
    selectPage ("studio");
    studioView.grabKeyboardFocus();
}

void SonidusEditor::openPage (const juce::String& actionId, const juce::File& file)
{
    auto* a = actions.find (actionId);
    if (a == nullptr || a->page == nullptr)
    {
        if (a != nullptr && a->comingSoon)
            notify ("\"" + a->label + tr ("\" is coming soon"));
        return;
    }
    if (file != juce::File() && a->setPageFile)
        a->setPageFile (file);
    toolId = actionId;
    selectPage ("tool");
}

void SonidusEditor::goBack()
{
    selectPage (previousPage.isNotEmpty() && previousPage != "tool" ? previousPage : juce::String ("tools"));
}

void SonidusEditor::selectPage (const juce::String& newPage, bool remember)
{
    if (newPage != page && page.isNotEmpty())
        previousPage = page;
    page = newPage;
    const auto* tool = page == "tool" ? actions.find (toolId) : nullptr;
    if (page == "tool" && (tool == nullptr || tool->page == nullptr))
        page = "tools";

    juce::Component* shown = nullptr;
    auto show = [&shown] (juce::Component& c, bool visible)
    {
        if (visible && ! c.isVisible())
            shown = &c;
        c.setVisible (visible);
    };
    show (home, page == "home");
    show (libraryPanel, page == "library");
    show (studioView, page == "studio");
    show (toolsView, page == "tools");
    show (queuePanel, page == "queue");
    for (auto& a : actions.all())
        if (a.page != nullptr)
            show (*a.page, page == "tool" && a.id == toolId);
    actionsPanel.setVisible (page == "studio");
    backButton.setVisible (page == "tool");
    jobList.setVisible (page == "queue" || (page == "tool" && tool != nullptr && tool->pageHeight > 0));
    rail.setSelected (page == "tool" ? juce::String ("tools") : page);

    if (remember)
        if (auto* o = getSettings().getDynamicObject())
            o->setProperty ("page", page == "tool" ? "tool:" + toolId : page);

    resized();
    repaint();
    if (shown != nullptr && isShowing())
        fadeIn (*shown);
    if (page == "studio")
    {
        triggerAsyncUpdate();
        studioView.grabKeyboardFocus();
    }
    else if (isShowing())
    {
        grabKeyboardFocus();
    }
}

void SonidusEditor::refreshOutputs()
{
    outputChoices = listStandaloneOutputs();
    auto current = currentStandaloneOutput();
    studioView.setOutputInfo (current.name.isNotEmpty() ? current.name : juce::String ("nenhuma"));
}

//==============================================================================
ActionContext SonidusEditor::currentContext() const
{
    ActionContext ctx;
    ctx.song = history->find (studioView.getOpenId());
    if (ctx.song != nullptr)
        ctx.derived = history->childrenOf (ctx.song->id);
    ctx.laneIndex = studioView.getSelectedTrack();
    ctx.lane = studioView.getTrack (ctx.laneIndex);
    if (ctx.lane == nullptr)
        ctx.laneIndex = -1;
    return ctx;
}

juce::StringArray SonidusEditor::dismissedForOpenSong() const
{
    juce::StringArray ids;
    auto prefix = studioView.getOpenId() + "/";
    for (auto& d : dismissedSuggestions)
        if (d.startsWith (prefix))
            ids.add (d.fromFirstOccurrenceOf ("/", false, false));
    return ids;
}

void SonidusEditor::runAction (const juce::String& id, bool asSuggestion)
{
    auto* a = actions.find (id);
    if (a == nullptr)
        return;
    if (a->comingSoon)
    {
        notify ("\"" + a->label + tr ("\" is coming soon"));
        return;
    }
    auto ctx = currentContext();
    if (asSuggestion)
    {
        ctx.lane = nullptr;
        ctx.laneIndex = -1;
    }
    if (a->run && ctx.song != nullptr)
    {
        a->run (ctx);
        if (asSuggestion)
            dismissedSuggestions.add (studioView.getOpenId() + "/" + id); // done: don't offer it again
        triggerAsyncUpdate();
        return;
    }
    if (a->page != nullptr)
        openPage (id, ctx.lane != nullptr ? ctx.lane->file : juce::File());
}

void SonidusEditor::handleAsyncUpdate()
{
    auto ctx = currentContext();
    auto suggestion = actions.suggestionFor (ctx, dismissedForOpenSong());
    actionsPanel.update (actions, ctx, suggestion);
}

void SonidusEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // A job finished (new lanes / new suggestions) or something was deleted.
    triggerAsyncUpdate();
    repaint();
}

void SonidusEditor::showLaneMenu (int track, juce::Component* anchor)
{
    studioView.selectTrack (track);
    auto ctx = currentContext();
    if (ctx.lane == nullptr)
        return;
    juce::PopupMenu menu;
    menu.addSectionHeader (ctx.lane->name);
    auto list = actions.forLane (ctx);
    for (int i = 0; i < (int) list.size(); ++i)
    {
        auto* a = list[(size_t) i];
        juce::PopupMenu::Item item (a->contextLabel.isNotEmpty() ? a->contextLabel : a->label);
        item.itemID = i + 1;
        item.isEnabled = ! a->comingSoon;
        item.shortcutKeyDescription = a->comingSoon ? juce::String (tr ("coming soon")) : ActionsPanel::shortcutText (a->key);
        menu.addItem (item);
    }
    std::vector<juce::String> ids;
    for (auto* a : list)
        ids.push_back (a->id);
    juce::Component::SafePointer<SonidusEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor), [safe, ids] (int r)
    {
        if (safe != nullptr && juce::isPositiveAndBelow (r - 1, (int) ids.size()))
            safe->runAction (ids[(size_t) r - 1]);
    });
}

void SonidusEditor::showSongMenu (const juce::String& entryId, juce::Component* anchor)
{
    auto* e = history->find (entryId);
    if (e == nullptr)
        return;
    juce::PopupMenu menu;
    menu.addItem (1, tr ("Open in Studio"));
    menu.addItem (2, tr ("Open folder"), e->folder().isDirectory());
    menu.addItem (3, tr ("Separate again (another model)…"), juce::File (e->source).existsAsFile());
    menu.addSeparator();
    menu.addItem (4, tr ("Manage in Library…"));
    auto id = e->id;
    auto folder = e->folder();
    auto source = juce::File (e->source);
    juce::Component::SafePointer<SonidusEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor), [safe, id, folder, source] (int r)
    {
        if (safe == nullptr)
            return;
        if (r == 1) safe->openSong (id);
        if (r == 2) folder.startAsProcess();
        if (r == 3) safe->openPage ("separate", source);
        if (r == 4) safe->selectPage ("library");
    });
}

void SonidusEditor::showSettingsMenu (juce::Component* anchor)
{
    juce::PopupMenu menu;
    if (sonidusProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        refreshOutputs();
        auto current = currentStandaloneOutput();
        menu.addSectionHeader (tr ("Studio audio output"));
        for (int i = 0; i < (int) outputChoices.size(); ++i)
        {
            auto& c = outputChoices[(size_t) i];
            menu.addItem (100 + i, c.name + (c.type == "Windows Audio" ? juce::String() : "  [" + c.type + "]"), true,
                          c.type == current.type && c.name == current.name);
        }
        if (outputChoices.empty())
            menu.addItem (99, tr ("No output found"), false);
        menu.addSeparator();
    }
    menu.addItem (1, tr ("Keyboard shortcuts"), true, false);
    menu.addItem (2, tr ("Search (Ctrl+K)"), true, false);
    menu.addSeparator();
    menu.addSeparator();
    {
        juce::PopupMenu languages;
        languages.addItem (10, "English", true, currentLanguage() == Language::english);
        languages.addItem (11, "Português (Brasil)", true, currentLanguage() == Language::portugueseBrazil);
        menu.addSubMenu (tr ("Language (applies after restart)"), languages);
    }
    menu.addItem (3, tr ("Sonidus  ·  100% local, offline"), false);
    juce::Component::SafePointer<SonidusEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor), [safe] (int r)
    {
        if (safe == nullptr)
            return;
        if (r == 1)
        {
            safe->shortcutsSheet.setVisible (true);
            safe->shortcutsSheet.toFront (true);
            safe->shortcutsSheet.grabKeyboardFocus();
        }
        if (r == 2)
            safe->openPalette();
        if (r == 10 || r == 11)
        {
            saveLanguage (r == 11 ? Language::portugueseBrazil : Language::english);
            safe->notify (tr ("Language saved. Restart Sonidus to apply it."), false);
        }
        auto idx = r - 100;
        if (juce::isPositiveAndBelow (idx, (int) safe->outputChoices.size()))
        {
            juce::String error;
            if (! selectStandaloneOutput (safe->outputChoices[(size_t) idx], error))
                safe->notify (tr ("Could not open that output: ") + error, true);
            safe->refreshOutputs();
        }
    });
}

void SonidusEditor::openPalette()
{
    std::vector<CommandPalette::Item> items;
    auto add = [&items] (juce::String section, juce::String label, juce::String detail, juce::String icon, juce::Colour colour,
                         juce::String shortcut, bool enabled, std::function<void()> run)
    {
        items.push_back ({ std::move (section), std::move (label), std::move (detail), std::move (icon), std::move (shortcut),
                           colour, enabled, std::move (run) });
    };

    auto ctx = currentContext();
    if (ctx.song != nullptr)
    {
        // Coming-soon actions are listed once, under Ferramentas.
        for (auto* a : actions.forLane (ctx))
            if (! a->comingSoon)
            add (tr ("Track"), a->contextLabel.isNotEmpty() ? a->contextLabel : a->label, ctx.lane->name, a->icon, a->colour,
                 ActionsPanel::shortcutText (a->key), ! a->comingSoon, [this, id = a->id] { selectPage ("studio"); runAction (id); });
        for (auto* a : actions.forSong (ctx))
            if (! a->comingSoon)
            add (tr ("Song"), a->contextLabel.isNotEmpty() ? a->contextLabel : a->label, ctx.song->title, a->icon, a->colour,
                 ActionsPanel::shortcutText (a->key), ! a->comingSoon, [this, id = a->id] { selectPage ("studio"); runAction (id); });
    }
    add (tr ("Go to"), tr ("Home"), {}, "home", Colours::textDim, "Ctrl+1", true, [this] { selectPage ("home"); });
    add (tr ("Go to"), tr ("Library"), {}, "library", Colours::textDim, "Ctrl+2", true, [this] { selectPage ("library"); });
    add (tr ("Go to"), tr ("Studio"), ctx.song != nullptr ? ctx.song->title : juce::String(), "studio", Colours::textDim, "Ctrl+3", true,
         [this] { selectPage ("studio"); });
    add (tr ("Go to"), tr ("Queue"), {}, "queue", Colours::textDim, "Ctrl+4", true, [this] { selectPage ("queue"); });
    add (tr ("Go to"), tr ("Tools"), {}, "tools", Colours::textDim, "Ctrl+5", true, [this] { selectPage ("tools"); });
    add (tr ("Go to"), tr ("Choose a song to separate…"), {}, "upload", Colours::accent, "Ctrl+O", true,
         [this] { selectPage ("home"); home.chooseFile(); });
    add (tr ("Go to"), tr ("Process several songs…"), tr ("Queue"), "queue", Colours::accent, {}, true,
         [this] { selectPage ("queue"); queuePanel.chooseFiles (false); });
    for (auto* a : actions.tools())
        add (tr ("Tools"), a->label, a->comingSoon ? juce::String (tr ("coming soon")) : a->description, a->icon, a->colour, {},
             ! a->comingSoon, [this, id = a->id] { openPage (id); });

    juce::StringArray seen;
    for (auto* e : history->getEntries())
    {
        if ((e->isDerived() && history->find (e->parent) != nullptr) || seen.contains (e->title))
            continue;
        seen.add (e->title);
        add (tr ("Songs"), e->title, friendlyDate (e->finished), "studio", Colours::accent, {}, true,
             [this, id = e->id] { openSong (id); });
    }
    add (tr ("Help"), tr ("Keyboard shortcuts"), {}, "keyboard", Colours::textDim, "?", true, [this]
    {
        shortcutsSheet.setVisible (true);
        shortcutsSheet.toFront (true);
        shortcutsSheet.grabKeyboardFocus();
    });
    palette.open (std::move (items));
}

//==============================================================================
bool SonidusEditor::keyPressed (const juce::KeyPress& k)
{
    auto mods = k.getModifiers();
    auto code = k.getKeyCode();
    if (mods.isCommandDown() && ! mods.isShiftDown())
    {
        if (code == 'K') { openPalette(); return true; }
        if (code == 'O') { selectPage ("home"); home.chooseFile(); return true; }
        static const char* pages[] = { "home", "library", "studio", "queue", "tools" };
        if (code >= '1' && code <= '5')
        {
            selectPage (pages[code - '1']);
            return true;
        }
        return false;
    }
    if (k.getTextCharacter() == '?' || code == juce::KeyPress::F1Key)
    {
        shortcutsSheet.setVisible (true);
        shortcutsSheet.toFront (true);
        shortcutsSheet.grabKeyboardFocus();
        return true;
    }
    if (code == juce::KeyPress::escapeKey && page == "tool")
    {
        goBack();
        return true;
    }
    if (page == "studio" && ! mods.isCommandDown() && ! mods.isAltDown())
    {
        if (code == 'A' && ! mods.isShiftDown())
        {
            actionsPanel.setCollapsed (! inspectorCollapsed());
            actionsPanel.onCollapsedChanged (actionsPanel.isCollapsed());
            return true;
        }
        auto ctx = currentContext();
        auto matches = [&k] (const Action* a)
        {
            return a->key.isValid() && ! a->comingSoon
                   && juce::CharacterFunctions::toUpperCase (a->key.getTextCharacter() != 0 ? a->key.getTextCharacter() : (juce::juce_wchar) a->key.getKeyCode())
                          == juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) k.getKeyCode())
                   && a->key.getModifiers().isShiftDown() == k.getModifiers().isShiftDown();
        };
        for (auto* a : actions.forLane (ctx))
            if (matches (a))
            {
                runAction (a->id);
                return true;
            }
        for (auto* a : actions.forSong (ctx))
            if (matches (a))
            {
                runAction (a->id);
                return true;
            }
    }
    return false;
}

bool SonidusEditor::inspectorCollapsed() const
{
    return inspectorPreference == 1 || (inspectorPreference == -1 && getWidth() < autoCollapseWidth);
}

//==============================================================================
void SonidusEditor::timerCallback()
{
    if (toastUntil != 0 && juce::Time::getMillisecondCounter() > toastUntil)
    {
        toastUntil = 0;
        repaint();
    }
}

void SonidusEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto main = getLocalBounds().withTrimmedLeft (NavRail::width).withTrimmedBottom (QueueDock::height);

    if (page == "queue")
    {
        auto r = main.reduced (pagePadding, 0);
        g.setColour (Colours::text);
        g.setFont (Type::headline());
        g.drawText (tr ("Queue and results"), r.removeFromTop (Space::xl + 40).withTrimmedTop (Space::xl), juce::Justification::centredLeft);
        g.setColour (Colours::textDim);
        g.setFont (Type::body());
        g.drawText (tr ("Several songs at once, each with the steps you choose. Keeps going with the window closed; drag the results straight into Live."),
                    r.removeFromTop (24), juce::Justification::centredLeft, true);
    }
    if (page == "studio" && ! studioView.hasContent())
    {
        auto area = main.withTrimmedRight (actionsPanel.getWidth());
        Paint::emptyState (g, area.withTrimmedBottom (60), "studio", tr ("No song open"),
                           tr ("Open a song from Home or the Library to see its tracks, listen to the stems together or solo, and apply the tools to it."));
    }
}

void SonidusEditor::paintOverChildren (juce::Graphics& g)
{
    if (toastUntil == 0 || toast.isEmpty())
        return;
    auto main = getLocalBounds().withTrimmedLeft (NavRail::width).withTrimmedBottom (QueueDock::height);
    auto w = juce::jmin (main.getWidth() - 40, Paint::textWidth (toast, Type::body()) + 44);
    auto r = juce::Rectangle<int> (main.getCentreX() - w / 2, main.getBottom() - 56, w, 38);
    juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 16, { 0, 4 }).drawForRectangle (g, r);
    g.setColour (toastIsError ? Colours::error.darker (0.6f) : Colours::panelHi);
    g.fillRoundedRectangle (r.toFloat(), Radius::lg);
    g.setColour (toastIsError ? Colours::error : Colours::accent.withAlpha (0.7f));
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), Radius::lg, 1.0f);
    g.setColour (Colours::text);
    g.setFont (Type::body());
    g.drawText (toast, r.reduced (16, 0), juce::Justification::centred, true);
}

void SonidusEditor::resized()
{
    auto bounds = getLocalBounds();
    palette.setBounds (bounds);
    shortcutsSheet.setBounds (bounds);
    rail.setBounds (bounds.removeFromLeft (NavRail::width));
    dock.setBounds (bounds.removeFromBottom (QueueDock::height));
    auto main = bounds;

    if (page == "home")
        home.setBounds (main);
    else if (page == "tools")
        toolsView.setBounds (main);
    else if (page == "library")
        libraryPanel.setBounds (main.reduced (pagePadding, 0).withTrimmedTop (Space::xl).withTrimmedBottom (Space::lg));
    else if (page == "queue")
    {
        auto r = main.reduced (pagePadding, 0).withTrimmedTop (Space::xl + 40 + 24 + Space::md).withTrimmedBottom (Space::lg);
        // The queue takes what it needs; the results list keeps at least ~2 rows.
        queuePanel.setBounds (r.removeFromTop (queuePanel.getPreferredHeight (juce::jmax (120, r.getHeight() - 200))));
        r.removeFromTop (Space::lg);
        jobList.setBounds (r);
    }
    else if (page == "studio")
    {
        auto collapsed = inspectorCollapsed();
        if (actionsPanel.isCollapsed() != collapsed)
            actionsPanel.setCollapsed (collapsed);
        actionsPanel.setBounds (main.removeFromRight (collapsed ? ActionsPanel::collapsedWidth : ActionsPanel::expandedWidth));
        studioView.setBounds (main.reduced (Space::md, Space::sm));
        studioView.setVisible (studioView.hasContent());
        studioEmptyButton.setBounds (main.withTrimmedBottom (60).withSizeKeepingCentre (220, 38).translated (0, 130));
    }
    else if (page == "tool")
    {
        if (auto* a = actions.find (toolId); a != nullptr && a->page != nullptr)
        {
            auto r = main.reduced (pagePadding, 0);
            backButton.setBounds (r.removeFromTop (48).removeFromLeft (96).withSizeKeepingCentre (96, 30).withX (r.getX() - 10));
            if (a->pageHeight > 0)
            {
                a->page->setBounds (r.removeFromTop (juce::jmin (a->pageHeight, r.getHeight() - 140)));
                r.removeFromTop (Space::md);
                jobList.setBounds (r.withTrimmedBottom (Space::lg));
            }
            else
            {
                a->page->setBounds (r.withTrimmedBottom (Space::lg));
            }
        }
    }
    studioEmptyButton.setVisible (page == "studio" && ! studioView.hasContent());
}
