#include "QueueDock.h"
#include "I18n.h"

namespace sonidus
{

QueueDock::QueueDock (Session& s) : session (s)
{
    lastChip.setStyle (Chip::Style::ok);
    lastChip.onClick = [this]
    {
        if (onOpenResult)
            onOpenResult (lastDone.engineId, lastDone.outputs.empty() ? juce::File() : lastDone.outputs.front().file);
    };
    lastChip.setTooltip (tr ("Open the result in the Studio"));
    addChildComponent (lastChip);

    queueButton.getProperties().set ("icon", "up");
    queueButton.getProperties().set ("variant", "subtle");
    queueButton.setTooltip (tr ("View the queue and all results (Ctrl+4)"));
    queueButton.onClick = [this] { if (onOpenQueue) onOpenQueue(); };
    addAndMakeVisible (queueButton);

    cancelSongButton.getProperties().set ("icon", "stop");
    cancelSongButton.getProperties().set ("variant", "subtle");
    cancelSongButton.setTooltip (tr ("Cancel what is left of this song (the others in the queue continue)"));
    cancelSongButton.onClick = [this] { if (current.group.isNotEmpty()) session.cancelSong (current.group); };
    addChildComponent (cancelSongButton);

    setMouseCursor (juce::MouseCursor::NormalCursor);
    refresh();
    startTimerHz (20);
}

void QueueDock::refresh()
{
    lastVersion = session.getVersion();
    auto jobs = session.snapshot(); // newest first

    int active = 0, waiting = 0;
    const JobState* running = nullptr;
    const JobState* done = nullptr;
    for (auto& j : jobs)
    {
        if (j.isActive())
        {
            ++active;
            // The oldest running job is the one the engine is working on; the rest wait.
            if (j.status == "running")
                running = &j;
        }
        else if (done == nullptr && j.status == "done")
        {
            done = &j;
        }
    }
    if (running == nullptr)
        for (auto it = jobs.rbegin(); it != jobs.rend(); ++it)
            if (it->isActive())
            {
                running = &*it;
                break;
            }
    waiting = juce::jmax (0, active - (running != nullptr ? 1 : 0));

    // Songs of the processing queue count as one item each (the queue sends one job at a time): the badge and
    // "+N na fila" count songs left, and a queue job shows its song, step and the queue's time left.
    songTitle.clear();
    songStep.clear();
    queueEta.clear();
    {
        auto songs = session.batchSnapshot();
        auto speeds = session.getSpeeds();
        int left = 0, position = 0, singleActive = 0;
        for (auto& j : jobs)
            singleActive += j.isActive() && j.group.isEmpty() ? 1 : 0;
        double remaining = 0;
        for (auto& s : songs)
        {
            auto st = s.state();
            if (st != "running" && st != "waiting")
                continue;
            ++left;
            auto p = songProgress (s, jobs, speeds);
            remaining += p.remaining;
            if (running != nullptr && running->group == s.id)
            {
                position = left;
                songTitle = s.file.getFileNameWithoutExtension();
                songStep = tr ("Song ") + juce::String (position) + " de {n}  ·  "_u + p.activeLabel;
            }
        }
        songStep = songStep.replace ("{n}", juce::String (left));
        active = singleActive + left;
        const bool runningIsSong = running != nullptr && running->group.isNotEmpty();
        waiting = juce::jmax (0, singleActive - (running != nullptr && ! runningIsSong ? 1 : 0)) + juce::jmax (0, left - (runningIsSong ? 1 : 0));
        queueEta = left > 0 ? formatEta (remaining) : juce::String();
    }

    hasCurrent = running != nullptr;
    if (hasCurrent)
    {
        if (current.localId != running->localId)
            shownProgress.snap (running->progress);
        current = *running;
        shownProgress.target = current.progress;
    }
    if (done != nullptr)
    {
        lastDone = *done;
        auto title = lastDone.title.upToFirstOccurrenceOf ("  ·  "_u, false, false);
        lastChip.setText (juce::String::fromUTF8 ("✓ ") + title + "  ·  "_u
                          + lastDone.title.fromFirstOccurrenceOf ("  ·  "_u, false, false));
    }
    hasLastDone = done != nullptr && lastDone.engineId.isNotEmpty();
    lastChip.setVisible (hasLastDone);

    waitingCount = waiting;
    cancelSongButton.setVisible (hasCurrent && current.group.isNotEmpty());
    if (active != activeCount)
    {
        activeCount = active;
        if (onActiveCountChanged)
            onActiveCountChanged();
    }
    resized();
    repaint();
}

void QueueDock::timerCallback()
{
    if (session.getVersion() != lastVersion)
        refresh();
    if (shownProgress.step (0.15f))
        repaint (currentArea);

    auto& engine = session.getEngine();
    auto info = engine.getInfo();
    juce::String text, detail;
    juce::Colour colour;
    switch (engine.getStatus())
    {
        case EngineManager::Status::online:
            text = info.device == "cuda" ? info.deviceName.replace ("NVIDIA GeForce ", "") : juce::String ("CPU");
            detail = tr ("Local AI ready · engine ") + info.version + " em 127.0.0.1:" + juce::String (engine.getClient().getPort());
            colour = Colours::ok;
            break;
        case EngineManager::Status::starting:
            text = tr ("Starting AI…");
            detail = tr ("Loading PyTorch/CUDA (a few seconds)");
            colour = Colours::warn;
            break;
        case EngineManager::Status::failed:
            text = tr ("AI error");
            detail = tr ("Click to try again. ") + engine.getLastError();
            colour = Colours::error;
            break;
        case EngineManager::Status::idle:
        default:
            text = tr ("AI on standby");
            detail = tr ("Starts by itself when processing");
            colour = Colours::textFaint;
            break;
    }
    auto ls = live->getStatus();
    if (text != engineText || colour != engineColour || ls != liveStatus)
    {
        engineText = text;
        engineDetail = detail;
        engineColour = colour;
        liveStatus = ls;
        resized();
        repaint();
    }
}

void QueueDock::resized()
{
    auto r = getLocalBounds().reduced (Space::md, 0);
    queueButton.setBounds (r.removeFromRight (66).withSizeKeepingCentre (66, 28));
    r.removeFromRight (Space::sm);
    if (cancelSongButton.isVisible())
    {
        cancelSongButton.setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 28));
        r.removeFromRight (Space::sm);
    }

    auto pillW = [] (const juce::String& t) { return Paint::textWidth (t, Type::small()) + 40; };
    enginePill = r.removeFromRight (pillW (engineText)).withSizeKeepingCentre (pillW (engineText), 26);
    r.removeFromRight (Space::sm);
    const juce::String liveText ("Live");
    livePill = r.getWidth() > 520 ? r.removeFromRight (pillW (liveText)).withSizeKeepingCentre (pillW (liveText), 26) : juce::Rectangle<int>();
    r.removeFromRight (Space::md);

    if (hasLastDone)
    {
        auto w = juce::jmin (lastChip.getIdealWidth(), juce::jmax (0, r.getWidth() - 360));
        lastChip.setVisible (w > 80);
        lastChip.setBounds (r.removeFromRight (w).withSizeKeepingCentre (w, Chip::height));
        r.removeFromRight (Space::md);
    }
    currentArea = r;
}

void QueueDock::paint (juce::Graphics& g)
{
    g.fillAll (Colours::sidebar);
    g.setColour (Colours::outline);
    g.fillRect (0, 0, getWidth(), 1);

    auto r = currentArea;
    Paint::caption (g, tr ("Queue"), r.removeFromLeft (40));

    if (! hasCurrent)
    {
        g.setColour (Colours::textFaint);
        g.setFont (Type::small());
        g.drawText (lastChip.isVisible() ? tr ("Nothing processing right now") : tr ("Nothing queued  ·  drop a song on Home to start"),
                    r, juce::Justification::centredLeft, true);
    }
    else
    {
        auto pct = juce::String (juce::roundToInt (shownProgress.current * 100.0f)) + "%";
        auto title = current.title.upToFirstOccurrenceOf ("  ·  "_u, false, false);
        auto what = current.status == "running" && current.message.isNotEmpty() ? current.message
                    : current.status == "running" ? juce::String (tr ("Processing…")) : juce::String (tr ("Waiting for the AI…"));
        if (songTitle.isNotEmpty())
        {
            title = songTitle;
            what = songStep + ": " + what;
        }

        g.setColour (Colours::accent);
        g.fillEllipse (r.removeFromLeft (8).withSizeKeepingCentre (8, 8).toFloat());
        r.removeFromLeft (Space::sm);

        auto tail = r.removeFromRight (juce::jmin (r.getWidth() / 2, 330));
        g.setColour (Colours::text);
        g.setFont (Type::small().withStyle ("Bold"));
        auto titleW = juce::jmin (Paint::textWidth (title, Type::small().withStyle ("Bold")) + 4, r.getWidth());
        g.drawText (title, r.removeFromLeft (titleW), juce::Justification::centredLeft, true);
        g.setColour (Colours::textDim);
        g.setFont (Type::small());
        g.drawText ("  ·  "_u + what, r, juce::Justification::centredLeft, true);

        auto waitText = waitingCount > 0 ? "+" + juce::String (waitingCount) + tr (" queued") : juce::String();
        if (songTitle.isNotEmpty() && queueEta.isNotEmpty())
            waitText = (waitText.isNotEmpty() ? waitText + "  ·  "_u : juce::String()) + queueEta;
        if (waitText.isNotEmpty())
        {
            g.setColour (Colours::textFaint);
            g.drawText (waitText, tail.removeFromRight (Paint::textWidth (waitText, Type::small()) + 4),
                        juce::Justification::centredRight);
            tail.removeFromRight (Space::md);
        }
        g.setColour (Colours::textDim);
        g.drawText (pct, tail.removeFromRight (40), juce::Justification::centredRight);
        tail.removeFromRight (Space::sm);
        Paint::progress (g, tail.withSizeKeepingCentre (tail.getWidth(), 6).toFloat(), shownProgress.current);
    }

    auto pill = [&g] (juce::Rectangle<int> area, juce::Colour dot, const juce::String& text)
    {
        if (area.isEmpty())
            return;
        auto f = area.toFloat();
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (f, f.getHeight() * 0.5f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (f.reduced (0.5f), f.getHeight() * 0.5f, 1.0f);
        g.setColour (dot);
        g.fillEllipse (f.removeFromLeft (24.0f).withSizeKeepingCentre (7.0f, 7.0f));
        g.setColour (Colours::text);
        g.setFont (Type::small());
        g.drawText (text, f.withTrimmedRight (8.0f), juce::Justification::centredLeft, true);
    };
    pill (livePill, liveStatus == LiveBridge::Status::connected ? Colours::ok : Colours::textFaint, "Live");
    pill (enginePill, engineColour, engineText);
}

void QueueDock::mouseMove (const juce::MouseEvent& e)
{
    auto overEngine = enginePill.contains (e.getPosition());
    auto overLive = livePill.contains (e.getPosition());
    setMouseCursor (overEngine || currentArea.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor
                                                                       : juce::MouseCursor::NormalCursor);
    // Tooltip follows what's under the mouse (this component has a single tooltip).
    juce::String tip = overEngine ? engineDetail
                     : overLive ? (liveStatus == LiveBridge::Status::connected ? juce::String (tr ("Ableton Live connected"))
                                   : tr ("Ableton not found. Activate the \"Sonidus\" Control Surface in Preferences → Link, Tempo & MIDI"))
                     : currentArea.contains (e.getPosition()) ? juce::String (tr ("View the queue")) : juce::String();
    setTooltip (tip);
}

void QueueDock::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked())
        return;
    if (enginePill.contains (e.getPosition()))
        session.getEngine().ensureRunning();
    else if (currentArea.contains (e.getPosition()) && onOpenQueue)
        onOpenQueue();
}

} // namespace sonidus
