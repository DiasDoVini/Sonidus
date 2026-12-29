#include "QueuePanel.h"
#include "I18n.h"
#include "DropZone.h"
#include "SeparatePanel.h"

namespace sonidus
{

namespace
{
    juce::String formatLength (double s)
    {
        if (s <= 0)
            return {};
        auto t = (int) std::round (s);
        return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
    }

    void iconButton (juce::TextButton& b, const char* icon, const juce::String& tip, const char* variant = "subtle")
    {
        b.getProperties().set ("icon", icon);
        b.getProperties().set ("variant", variant);
        b.setTooltip (tip);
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
        return Colours::textFaint;
    }

    juce::String stepIcon (const juce::String& id)
    {
        return id == "drums" ? "drums" : id == "keys" ? "keys" : id == "bass" ? "bass" : "midi";
    }

    constexpr int addBarHeight = 104, stagedFooter = 8, queueHeaderHeight = 34;
}

//==============================================================================
StagedRow::StagedRow()
{
    iconButton (up, "up", tr ("Up"));
    iconButton (down, "down", tr ("Down"));
    iconButton (remove, "close", tr ("Remove from list"));
    for (auto* b : { &up, &down, &remove })
        addAndMakeVisible (b);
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
    g.setColour (Colours::outline.withAlpha (0.6f));
    g.fillRect (getLocalBounds().removeFromBottom (1));
    g.setColour (Colours::textFaint);
    g.setFont (Type::small());
    g.drawText (juce::String (index + 1), r.removeFromLeft (28), juce::Justification::centred);
    g.drawText (formatLength (seconds), r.removeFromRight (46), juce::Justification::centredRight);
    g.setColour (Colours::text);
    g.setFont (Type::body());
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
    iconButton (up, "up", tr ("Process first"));
    iconButton (down, "down", tr ("Process later"));
    iconButton (cancel, "stop", tr ("Cancels what is left of this song (what already finished stays in the Library)"), "ghost");
    iconButton (retry, "refresh", tr ("Re-runs the steps that failed, were skipped or cancelled"), "ghost");
    iconButton (studio, "studio", tr ("Opens this song's stems and MIDIs in the Studio"), "primary");
    iconButton (folder, "folder", tr ("Opens the folder with the files"));
    iconButton (remove, "close", tr ("Remove from the queue (the files stay on disk)"));
    for (auto* b : { &up, &down, &cancel, &retry, &studio, &folder, &remove })
        addChildComponent (b);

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
        for (auto& st : song.steps)
            for (auto& o : st.outputs)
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

void SongRow::update (const BatchSong& s, const std::vector<JobState>& jobs, const SpeedTable& speeds, bool first, bool last)
{
    song = s;
    progress = songProgress (song, jobs, speeds);
    const auto& state = progress.state;

    int failed = 0, skipped = 0;
    for (auto& step : song.steps)
    {
        failed += step.status == "error" ? 1 : 0;
        skipped += step.status == "skipped" ? 1 : 0;
    }
    if (state == "running")
        statusText = (progress.activeLabel.isNotEmpty() ? progress.activeLabel + ": " + progress.activeMessage : juce::String (tr ("Between steps")))
                     + (progress.remaining >= 1 ? "   ·   "_u + formatEta (progress.remaining) : juce::String());
    else if (state == "waiting")
        statusText = tr ("Queued   ·   ") + formatEta (progress.remaining);
    else if (state == "done")
        statusText = juce::String (tr ("Done"))
                     + (skipped > 0 ? "   ·   "_u + juce::String (skipped) + (skipped == 1 ? tr (" step skipped") : tr (" steps skipped")) : juce::String());
    else if (state == "partial")
        statusText = tr ("Done with ") + juce::String (failed) + (failed == 1 ? tr (" error") : tr (" errors"));
    else if (state == "error")
        statusText = tr ("Failed");
    else
        statusText = tr ("Cancelled");

    pills.clear();
    for (auto& step : song.steps)
    {
        Pill p;
        juce::String suffix;
        if (step.status == "done")
            p.style = Chip::Style::ok, suffix = juce::String (" ✓"_u);
        else if (step.status == "active")
        {
            p.style = Chip::Style::accent;
            for (auto& j : jobs)
                if (j.localId == step.localId)
                    suffix = " " + juce::String (juce::roundToInt (j.progress * 100.0f)) + "%";
        }
        else if (step.status == "skipped")
            p.style = Chip::Style::neutral, suffix = tr (" · skipped");
        else if (step.status == "error")
            p.style = Chip::Style::warn, suffix = tr (" · error");
        else if (step.status == "cancelled")
            p.style = Chip::Style::neutral, suffix = tr (" · cancelled");
        else
            p.style = Chip::Style::outline;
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
    auto card = getLocalBounds().withTrimmedBottom (Space::sm);
    Paint::card (g, card.toFloat(), false, progress.state == "running" ? Colours::accent.withAlpha (0.55f) : Colours::outline);

    auto inner = card.reduced (Space::lg, Space::md);
    int buttonsLeft = inner.getRight();
    for (auto* c : getChildren())
        if (c->isVisible())
            buttonsLeft = juce::jmin (buttonsLeft, c->getX());
    inner.setRight (buttonsLeft - Space::lg);

    auto line1 = inner.removeFromTop (20);
    g.setColour (stateColour (progress.state));
    g.fillEllipse (line1.removeFromLeft (12).withSizeKeepingCentre (8, 8).toFloat());
    line1.removeFromLeft (Space::sm);
    g.setColour (Colours::text);
    g.setFont (Type::strong());
    auto name = song.file.getFileNameWithoutExtension();
    auto nameW = juce::jmin (Paint::textWidth (name, Type::strong()) + 6, line1.getWidth() / 2);
    g.drawText (name, line1.removeFromLeft (nameW), juce::Justification::centredLeft, true);
    g.setColour (Colours::textDim);
    g.setFont (Type::small());
    g.drawText (statusText, line1.withTrimmedLeft (Space::md), juce::Justification::centredRight, true);

    inner.removeFromTop (6);
    Paint::progress (g, inner.removeFromTop (5).toFloat(), progress.fraction,
                     stateColour (progress.state == "waiting" ? juce::String ("running") : progress.state));

    inner.removeFromTop (Space::sm);
    auto row = inner.removeFromTop (Chip::height);
    for (auto& p : pills)
    {
        auto w = Chip::idealWidth (p.text, false, false);
        if (w > row.getWidth())
            break;
        p.area = row.removeFromLeft (w);
        Chip::paintChip (g, p.area.toFloat(), p.text, p.style, false);
        row.removeFromLeft (6);
    }
}

void SongRow::resized()
{
    auto r = getLocalBounds().withTrimmedBottom (Space::sm).reduced (Space::lg, 0);
    r = r.withSizeKeepingCentre (r.getWidth(), 30);
    auto place = [&r] (juce::Button& b, int w)
    {
        if (! b.isVisible())
            return;
        b.setBounds (r.removeFromRight (w));
        r.removeFromRight (Space::xs + 2);
    };
    place (remove, 30);
    place (cancel, 104);
    place (retry, 136);
    place (folder, 30);
    place (studio, 96);
    place (down, 30);
    place (up, 30);
}

//==============================================================================
QueuePanel::QueuePanel (Session& s, juce::var& st) : session (s), settings (st)
{
    iconButton (addFilesButton, "plus", tr ("Choose one or more songs (Ctrl/Shift to select several)"), "ghost");
    iconButton (addFolderButton, "folder", tr ("All songs in a folder (and subfolders)"), "ghost");
    iconButton (clearStagedButton, "close", tr ("Empty the list"), "subtle");
    iconButton (startButton, "play", tr ("Queues the songs, in list order"), "primary");
    iconButton (clearDoneButton, "trash", tr ("Remove the songs that already finished from the list (the files stay)"), "subtle");
    iconButton (cancelAllButton, "stop", tr ("Cancels everything left in the queue"), "subtle");
    for (auto* b : { &addFilesButton, &addFolderButton, &clearStagedButton, &startButton, &clearDoneButton, &cancelAllButton })
        addAndMakeVisible (b);
    addFilesButton.onClick = [this] { chooseFiles (false); };
    addFolderButton.onClick = [this] { chooseFiles (true); };
    clearStagedButton.onClick = [this] { staged.clear(); rebuildStaged(); };
    startButton.onClick = [this] { start(); };
    clearDoneButton.onClick = [this] { session.clearFinishedSongs(); };
    cancelAllButton.onClick = [this] { session.cancelSong ({}); };

    stagedView.setViewedComponent (&stagedContent, false);
    stagedView.setScrollBarsShown (true, false);
    stagedView.setScrollBarThickness (8);
    addChildComponent (stagedView);

    queueView.setViewedComponent (&queueContent, false);
    queueView.setScrollBarsShown (true, false);
    queueView.setScrollBarThickness (8);
    addAndMakeVisible (queueView);

    for (auto& [id, label] : SeparatePanel::presetChoices())
    {
        modelIds.add (id);
        modelBox.addItem (label, modelIds.size());
    }
    auto saved = settings.getProperty ("separatePreset", "full6").toString();
    modelBox.setSelectedItemIndex (juce::jmax (0, modelIds.indexOf (saved)), juce::dontSendNotification);
    modelBox.setTooltip (tr ("Separation model used on each song"));
    modelBox.onChange = [this]
    {
        if (auto* o = settings.getDynamicObject())
            o->setProperty ("separatePreset", modelIds[juce::jmax (0, modelBox.getSelectedItemIndex())]);
    };
    addAndMakeVisible (modelBox);

    for (auto& t : followUpSteps())
    {
        auto* chip = stepChips.add (new Chip (t.name, Chip::Style::outline, stepIcon (t.id)));
        chip->setTooltip (t.description + tr ("  ·  stem ") + t.input.replace ("|", " / "));
        chip->onClick = [this, id = t.id]
        {
            auto steps = savedChainSteps (settings);
            if (steps.contains (id))
                steps.removeString (id);
            else
                steps.add (id);
            saveChainSteps (settings, steps);
            refreshStepChips();
        };
        addAndMakeVisible (chip);
    }
    refreshStepChips();

    rebuildStaged();
    refreshQueue();
    startTimerHz (4);
}

QueuePanel::~QueuePanel()
{
    stopTimer();
}

void QueuePanel::refreshStepChips()
{
    auto steps = savedChainSteps (settings);
    for (int i = 0; i < stepChips.size(); ++i)
        stepChips[i]->setStyle (steps.contains (followUpSteps()[(size_t) i].id) ? Chip::Style::accent : Chip::Style::outline);
}

void QueuePanel::start()
{
    if (staged.empty())
        return;
    juce::Array<juce::File> files;
    for (auto& s : staged)
        files.add (s.file);
    session.enqueue (files, buildChain (settings, modelIds[juce::jmax (0, modelBox.getSelectedItemIndex())], savedChainSteps (settings)));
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
    auto from = staged.empty() ? juce::File::getSpecialLocation (juce::File::userMusicDirectory) : staged.back().file.getParentDirectory();
    chooser = std::make_unique<juce::FileChooser> (folders ? tr ("Choose a folder with songs") : tr ("Choose the songs"), from,
                                                   folders ? juce::String() : juce::String ("*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.m4a"));
    auto chooserFlags = juce::FileBrowserComponent::openMode
                 | (folders ? juce::FileBrowserComponent::canSelectDirectories
                            : juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems);
    juce::Component::SafePointer<QueuePanel> safe (this);
    chooser->launchAsync (chooserFlags, [safe] (const juce::FileChooser& fc)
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
        stagedContent.addAndMakeVisible (stagedRows.add (new StagedRow()));
    for (int i = 0; i < (int) staged.size(); ++i)
    {
        auto* row = stagedRows[i];
        row->set (i, staged[(size_t) i].file, staged[(size_t) i].seconds, i == 0, i == (int) staged.size() - 1);
        auto safe = juce::Component::SafePointer<QueuePanel> (this);
        row->onMove = [this, safe, i] (int delta)
        {
            auto j = juce::jlimit (0, (int) staged.size() - 1, i + delta);
            std::swap (staged[(size_t) i], staged[(size_t) j]);
            juce::MessageManager::callAsync ([safe] { if (safe) safe->rebuildStaged(); });
        };
        row->onRemove = [this, safe, i]
        {
            staged.erase (staged.begin() + i);
            juce::MessageManager::callAsync ([safe] { if (safe) safe->rebuildStaged(); });
        };
    }
    auto n = (int) staged.size();
    startButton.setButtonText (n == 1 ? juce::String (tr ("Process 1 song")) : tr ("Process ") + juce::String (n) + tr (" songs"));
    startButton.setVisible (n > 0);
    clearStagedButton.setVisible (n > 0);
    stagedView.setVisible (n > 0);
    resized();
    repaint();
    if (onLayoutChanged)
        onLayoutChanged();
}

void QueuePanel::refreshQueue()
{
    auto songs = session.batchSnapshot();
    auto speeds = session.getSpeeds();
    auto jobs = session.snapshot();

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

    int done = 0, active = 0, failed = 0;
    double remaining = 0;
    for (int i = 0; i < (int) songs.size(); ++i)
    {
        auto& song = songs[(size_t) i];
        auto state = song.state();
        done += state == "done" || state == "partial" ? 1 : 0;
        active += state == "running" || state == "waiting" ? 1 : 0;
        failed += state == "error" ? 1 : 0;
        bool firstWaiting = i == 0 || songs[(size_t) i - 1].state() != "waiting";
        bool lastWaiting = i == (int) songs.size() - 1 || songs[(size_t) i + 1].state() != "waiting";
        songRows[i]->update (song, jobs, speeds, firstWaiting, lastWaiting);
        remaining += songProgress (song, jobs, speeds).remaining;
    }

    queueSummary = juce::String (done) + " de " + juce::String ((int) songs.size()) + tr (" done");
    if (failed > 0)
        queueSummary << "   ·   "_u << failed << tr (" with errors");
    if (active > 0 && remaining >= 1)
        queueSummary << "   ·   "_u << formatEta (remaining) << tr (" remaining");
    if (active > 0 && session.getEngine().getStatus() == EngineManager::Status::failed)
        queueSummary << tr ("    ·   paused: AI error");
    cancelAllButton.setEnabled (active > 0);
    clearDoneButton.setEnabled ((int) songs.size() > active);

    auto wanted = getPreferredHeight (100000);
    if (wanted != lastWanted)
    {
        lastWanted = wanted;
        if (onLayoutChanged)
            onLayoutChanged();
    }
    resized();
    repaint();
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

int QueuePanel::getPreferredHeight (int maxHeight) const
{
    auto h = addBarHeight;
    if (! staged.empty())
        h += juce::jmin ((int) staged.size(), 6) * StagedRow::height + stagedFooter;
    if (songRows.isEmpty())
        return juce::jmin (h, maxHeight);
    // Whole rows only (the rest scrolls), and always at least one.
    h += Space::lg + queueHeaderHeight;
    auto rows = juce::jlimit (1, songRows.size(), (maxHeight - h) / SongRow::height);
    return h + rows * SongRow::height;
}

void QueuePanel::paint (juce::Graphics& g)
{
    // The add card: choose songs, what to do with each, and the list to start.
    Paint::card (g, addCard.toFloat(), false, dragOver ? Colours::accent : Colours::outline);
    if (dragOver)
    {
        g.setColour (Colours::accent.withAlpha (0.08f));
        g.fillRoundedRectangle (addCard.toFloat(), Radius::lg);
    }
    auto inner = addCard.reduced (Space::lg, Space::md);
    auto row1 = inner.removeFromTop (32);
    row1.setLeft (addFolderButton.getRight() + Space::md);
    row1.setRight (modelBox.getX() - 100);
    g.setColour (Colours::textFaint);
    g.setFont (Type::small());
    g.drawText (dragOver ? juce::String (tr ("Drop it!")) : tr ("several at once, or drag songs and folders here"), row1,
                juce::Justification::centredLeft, true);
    g.setColour (Colours::textDim);
    g.drawText (tr ("Separate with"), modelBox.getBounds().translated (-100, 0).withWidth (92), juce::Justification::centredRight);
    inner.removeFromTop (Space::md);
    Paint::caption (g, tr ("Then, on each one"), inner.removeFromTop (Chip::height + 6).withWidth (150));

    if (! songRows.isEmpty())
    {
        Paint::caption (g, tr ("Songs in the queue"), queueHeader.withWidth (130));
        g.setColour (Colours::textDim);
        g.setFont (Type::small());
        g.drawText (queueSummary, queueHeader.withTrimmedLeft (134).withRight (clearDoneButton.getX() - Space::md),
                    juce::Justification::centredLeft, true);
    }
}

void QueuePanel::resized()
{
    auto r = getLocalBounds();
    auto addH = addBarHeight + (staged.empty() ? 0 : juce::jmin ((int) staged.size(), 6) * StagedRow::height + stagedFooter);
    addCard = r.removeFromTop (addH);
    auto inner = addCard.reduced (Space::lg, Space::md);

    auto row1 = inner.removeFromTop (32);
    addFilesButton.setBounds (row1.removeFromLeft (112));
    row1.removeFromLeft (Space::sm);
    addFolderButton.setBounds (row1.removeFromLeft (96));
    modelBox.setBounds (row1.removeFromRight (juce::jmin (220, row1.getWidth() / 3)));

    inner.removeFromTop (Space::md);
    auto row2 = inner.removeFromTop (Chip::height + 6);
    if (! staged.empty())
    {
        auto bw = Paint::textWidth (startButton.getButtonText(), Type::strong()) + 52;
        startButton.setBounds (row2.removeFromRight (bw).withSizeKeepingCentre (bw, 30));
        row2.removeFromRight (Space::xs);
        clearStagedButton.setBounds (row2.removeFromRight (84).withSizeKeepingCentre (84, 30));
        row2.removeFromRight (Space::md);
    }
    row2.removeFromLeft (154);
    for (auto* c : stepChips)
    {
        auto w = c->getIdealWidth();
        c->setVisible (w <= row2.getWidth());
        if (c->isVisible())
            c->setBounds (row2.removeFromLeft (w).withSizeKeepingCentre (w, Chip::height));
        row2.removeFromLeft (Space::sm);
    }

    if (! staged.empty())
    {
        inner.removeFromTop (Space::md);
        stagedView.setBounds (inner.removeFromTop (juce::jmin ((int) staged.size(), 6) * StagedRow::height));
        auto w = stagedView.getWidth() - ((int) staged.size() > 6 ? 10 : 0);
        stagedContent.setBounds (0, 0, w, (int) staged.size() * StagedRow::height);
        for (int i = 0; i < stagedRows.size(); ++i)
            stagedRows[i]->setBounds (0, i * StagedRow::height, w, StagedRow::height);
    }

    const bool hasSongs = ! songRows.isEmpty();
    clearDoneButton.setVisible (hasSongs);
    cancelAllButton.setVisible (hasSongs);
    queueView.setVisible (hasSongs);
    if (! hasSongs)
        return;
    r.removeFromTop (Space::lg);
    queueHeader = r.removeFromTop (queueHeaderHeight);
    auto qh = queueHeader;
    cancelAllButton.setBounds (qh.removeFromRight (128).withSizeKeepingCentre (128, 28));
    qh.removeFromRight (Space::xs);
    clearDoneButton.setBounds (qh.removeFromRight (156).withSizeKeepingCentre (156, 28));

    queueView.setBounds (r);
    auto contentHeight = songRows.size() * SongRow::height;
    auto w = r.getWidth() - (contentHeight > r.getHeight() ? 10 : 0);
    queueContent.setBounds (0, 0, w, contentHeight);
    for (int i = 0; i < songRows.size(); ++i)
        songRows[i]->setBounds (0, i * SongRow::height, w, SongRow::height);
}

} // namespace sonidus
