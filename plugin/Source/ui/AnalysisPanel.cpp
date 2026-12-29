#include "AnalysisPanel.h"
#include "I18n.h"

namespace sonidus
{

juce::String AnalysisPanel::jobTypeFor (const juce::var& s)
{
    return (bool) s.getProperty ("analysisChords", true) ? "chords" : "analyze";
}

juce::var AnalysisPanel::optionsFor (const juce::var& s, const HistoryEntry& e)
{
    return SongAnalysis::optionsForEntry (e, jobTypeFor (s) == "chords", (bool) s.getProperty ("analysisSimplify", false));
}

void AnalysisPanel::analyzeEntry (ActionHost& host, const HistoryEntry& e)
{
    auto& s = host.getSettings();
    host.submit (jobTypeFor (s), SongAnalysis::inputForEntry (e), optionsFor (s, e));
    if (host.getStudio().getOpenId() == e.id)
        host.getStudio().setAnalysisPending (true);
}

AnalysisPanel::AnalysisPanel (ActionHost& h)
    : host (h), settings (h.getSettings()), history (h.getHistory()), session (h.getSession()),
      picker (h.getHistory(), tr ("From history"), [] (const HistoryStore& store)
      {
          // Songs already separated: their stems help (the Bass stem gives the chord roots).
          std::vector<HistoryPicker::Item> items;
          for (auto* e : store.getEntries())
          {
              if (e->type != "separate")
                  continue;
              auto input = SongAnalysis::inputForEntry (*e);
              if (input == juce::File())
                  continue;
              items.push_back ({ e->title + "  ·  "_u + juce::Time ((juce::int64) (e->finished * 1000.0)).formatted ("%d/%m %H:%M"),
                                 input });
          }
          return items;
      })
{
    addAndMakeVisible (drop);
    drop.onFileChosen = [this] (const juce::File& f) { setInput (f, {}); };

    picker.onPick = [this] (const juce::File& f)
    {
        auto* e = history.findByOutput (f);
        drop.setFile (f);
        setInput (f, e != nullptr ? e->id : juce::String());
    };
    addAndMakeVisible (picker);

    withChords.setToggleState ((bool) settings.getProperty ("analysisChords", true), juce::dontSendNotification);
    withChords.onClick = [this] { save ("analysisChords", withChords.getToggleState()); simplify.setEnabled (withChords.getToggleState()); };
    simplify.setToggleState ((bool) settings.getProperty ("analysisSimplify", false), juce::dontSendNotification);
    simplify.onClick = [this] { save ("analysisSimplify", simplify.getToggleState()); };
    simplify.setEnabled (withChords.getToggleState());
    simplify.setTooltip (tr ("Turns C7M, Am7, G7, Bm7(b5)… into C, Am, G, B° — easier to read on stage."));
    autoAfterSeparation.setToggleState (autoAnalyzeEnabled (settings), juce::dontSendNotification);
    autoAfterSeparation.onClick = [this] { save ("analysisAuto", autoAfterSeparation.getToggleState()); };
    autoAfterSeparation.setTooltip (tr ("When a separation finishes, finds its BPM, key and chords (takes a few seconds). Shown in the Studio, in a lane above the tracks."));
    for (auto* b : { &withChords, &simplify, &autoAfterSeparation })
        addAndMakeVisible (b);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        auto f = drop.getFile();
        if (! DropZone::isAudioFile (f))
            return;
        juce::var opts;
        if (auto* e = history.find (pickedEntryId))
            opts = optionsFor (settings, *e);
        else
        {
            auto* o = new juce::DynamicObject();
            if (jobTypeFor (settings) == "chords")
                o->setProperty ("simplify", (bool) settings.getProperty ("analysisSimplify", false));
            opts = juce::var (o);
        }
        host.submit (jobTypeFor (settings), f, opts);
        updateStatus();
    };
    addAndMakeVisible (process);

    for (auto* b : { &openStudio, &openChart, &revealButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Colours::panelHi);
        addChildComponent (b);
    }
    openStudio.onClick = [this]
    {
        auto id = result.chordsId.isNotEmpty() ? result.chordsId : result.entryId;
        if (id.isNotEmpty())
            host.openSong (id);
    };
    openChart.onClick = [this] { if (result.chartFile.existsAsFile()) result.chartFile.startAsProcess(); };
    revealButton.onClick = [this]
    {
        auto f = result.chartFile.existsAsFile() ? result.chartFile : result.analysisFile;
        if (f.existsAsFile())
            f.revealToUser();
    };

    chart.setMultiLine (true, false);
    chart.setReadOnly (true);
    chart.setScrollbarsShown (true);
    chart.setCaretVisible (false);
    chart.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.5f, juce::Font::plain));
    chart.setColour (juce::TextEditor::backgroundColourId, Colours::panel);
    chart.setColour (juce::TextEditor::textColourId, Colours::text);
    chart.setColour (juce::TextEditor::outlineColourId, Colours::outline);
    chart.setColour (juce::TextEditor::focusedOutlineColourId, Colours::outline);
    addChildComponent (chart);

    juce::File last (settings.getProperty ("lastAnalysisFile", "").toString());
    if (DropZone::isAudioFile (last))
    {
        drop.setFile (last);
        auto* e = history.findByOutput (last);
        pickedEntryId = e != nullptr && e->type == "separate" ? e->id : juce::String();
    }

    history.addChangeListener (this);
    reloadResult();
    autoAnalyzeSeparations(); // seeds: what is already finished is not analysed again
    updateStatus();
    startTimerHz (2);
}

AnalysisPanel::~AnalysisPanel()
{
    history.removeChangeListener (this);
}

void AnalysisPanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void AnalysisPanel::setFile (const juce::File& f)
{
    if (! DropZone::isAudioFile (f))
        return;
    drop.setFile (f);
    setInput (f, {});
}

void AnalysisPanel::autoAnalyzeSeparations()
{
    auto jobs = session.snapshot();
    if (! separationsSeeded)
    {
        for (auto& j : jobs)
            if (j.type == "separate" && ! j.isActive())
                separationsSeen.insert (j.localId);
        separationsSeeded = true;
        return;
    }
    for (auto& j : jobs)
    {
        if (j.type != "separate" || j.isActive() || separationsSeen.count (j.localId) > 0)
            continue;
        if (j.status != "done" || j.outputs.empty() || ! autoAnalyzeEnabled (settings))
        {
            separationsSeen.insert (j.localId);
            continue;
        }
        history.reload();
        auto* e = history.find (j.engineId);
        if (e == nullptr)
            continue; // the engine hasn't written the library yet: next tick
        separationsSeen.insert (j.localId);
        analyzeEntry (host, *e);
    }
}

void AnalysisPanel::setInput (const juce::File& f, const juce::String& entryId)
{
    save ("lastAnalysisFile", f.getFullPathName());
    pickedEntryId = entryId;
    if (pickedEntryId.isEmpty())
        if (auto* e = history.findByOutput (f); e != nullptr && e->type == "separate")
            pickedEntryId = e->id; // a stem dropped from the library's folder
    reloadResult();
    updateStatus();
}

void AnalysisPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    reloadResult();
}

void AnalysisPanel::reloadResult()
{
    auto f = drop.getFile();
    result = SongAnalysis::loadForSource (history, f);
    // A stem of an analysed separation: the analysis belongs to the whole song.
    if (auto* e = history.findByOutput (f))
    {
        auto* song = e->isDerived() ? history.find (e->parent) : e;
        if (song != nullptr)
            result.mergeFrom (SongAnalysis::loadFor (history, *song));
    }

    const bool has = result.hasRhythm() || result.hasChords();
    chart.setVisible (result.hasChords());
    openStudio.setVisible (has);
    openChart.setVisible (result.chartFile.existsAsFile());
    revealButton.setVisible (has);
    resized();
    repaint();
}

void AnalysisPanel::updateChart()
{
    if (! result.hasChords())
        return;
    juce::GlyphArrangement ga;
    ga.addLineOfText (chart.getFont(), "0000000000", 0, 0);
    auto charW = juce::jmax (1.0f, ga.getBoundingBox (0, -1, true).getWidth() / 10.0f);
    auto columns = (int) ((float) (chart.getWidth() - 24) / charW);
    auto text = formatChart (result, juce::jmax (20, columns));
    if (text != chart.getText())
        chart.setText (text, false);
}

juce::String AnalysisPanel::formatChart (const SongAnalysis& a, int columns)
{
    auto timeText = [] (double t) { return juce::String::formatted ("%d:%02d", (int) t / 60, (int) t % 60); };
    auto labelAt = [&a] (double t)
    {
        auto i = a.chordAt (t + 0.05);
        return i >= 0 && a.chords[(size_t) i].isChord() ? a.chords[(size_t) i].label : juce::String ("-");
    };

    juce::String out;
    if (a.downbeats.size() < 2 || a.beats.size() < 2)
    {
        for (auto& c : a.chords)
            if (c.isChord())
                out << timeText (c.start) << "  " << c.label << "\n";
        return out;
    }

    // Bars: downbeat to downbeat; beats before the first downbeat are a pickup bar.
    std::vector<double> starts;
    if (a.beats.front() < a.downbeats.front() - 0.1)
        starts.push_back (a.beats.front());
    starts.insert (starts.end(), a.downbeats.begin(), a.downbeats.end());
    std::vector<std::pair<double, juce::StringArray>> bars;
    int cellW = 2;
    for (size_t i = 0; i < starts.size(); ++i)
    {
        auto end = i + 1 < starts.size() ? starts[i + 1] : a.beats.back() + 1e-3;
        juce::StringArray cells;
        juce::String prev;
        for (auto t : a.beats)
        {
            if (t < starts[i] - 0.02 || t >= end - 0.02)
                continue;
            auto label = labelAt (t);
            cells.add (cells.isEmpty() || label != prev ? label : juce::String ("."));
            prev = label;
            cellW = juce::jmax (cellW, label.length() + 1);
        }
        if (cells.isEmpty())
            cells.add (labelAt (starts[i]));
        bars.push_back ({ starts[i], cells });
    }

    const int barChars = cellW * a.beatsPerBar + 2;
    const int perLine = juce::jlimit (1, 8, (columns - 7) / juce::jmax (1, barChars));
    for (size_t i = 0; i < bars.size(); i += (size_t) perLine)
    {
        auto line = timeText (bars[i].first).paddedLeft (' ', 5) + "  |";
        for (size_t k = i; k < juce::jmin (bars.size(), i + (size_t) perLine); ++k)
        {
            for (auto& c : bars[k].second)
                line << " " << c.paddedRight (' ', cellW - 1);
            line << " |";
        }
        out << line.trimEnd() << "\n";
    }
    return out;
}

void AnalysisPanel::timerCallback()
{
    autoAnalyzeSeparations();
    updateStatus();
}

void AnalysisPanel::updateStatus()
{
    auto f = drop.getFile();
    juce::String text;
    juce::Colour colour = Colours::textDim;
    bool running = false;
    for (auto& j : session.snapshot()) // newest first
    {
        if (! SongAnalysis::isAnalysisType (j.type) || j.input != f)
            continue;
        if (j.isActive())
        {
            running = true;
            text = (j.message.isNotEmpty() ? j.message : juce::String (tr ("Analysing"))) + "…  "_u
                   + juce::String (juce::roundToInt (j.progress * 100.0f)) + "%";
            colour = Colours::warn;
        }
        else if (j.status == "error")
        {
            text = tr ("Error: ") + (j.error.isNotEmpty() ? j.error : j.message);
            colour = Colours::error;
        }
        break;
    }
    process.setEnabled (DropZone::isAudioFile (f) && ! running);
    if (text != status || colour != statusColour)
    {
        status = text;
        statusColour = colour;
        repaint();
    }
}

void AnalysisPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("BPM, key and chords"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Finds the tempo, the bar grid, the key and the chords — for the click, the guides and the band's chart."),
                r.removeFromTop (20), juce::Justification::centredLeft);

    if (status.isNotEmpty())
    {
        g.setColour (statusColour);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (status, process.getBounds().withX (process.getRight() + 14).withRight (getWidth()),
                    juce::Justification::centredLeft, true);
    }

    // Results card.
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (resultArea.toFloat(), 10.0f);
    const bool has = result.hasRhythm() || result.hasChords();
    if (! has)
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText (drop.getFile() == juce::File()
                              ? tr ("Choose a song to see its BPM, key, time signature and chords.")
                              : tr ("This song has not been analysed yet. Click Analyse (takes a few seconds)."),
                          resultArea.reduced (30), juce::Justification::centred, 3);
        return;
    }

    // Tiles: BPM / Tom / Compasso.
    auto tiles = tilesArea;
    auto tile = [&g] (juce::Rectangle<int> area, const juce::String& caption, const juce::String& value,
                      const juce::String& detail)
    {
        g.setColour (Colours::panelHi);
        g.fillRoundedRectangle (area.toFloat(), 8.0f);
        auto in = area.reduced (14, 8);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
        g.drawText (caption, in.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (30.0f).withStyle ("Bold"));
        g.drawText (value, in.removeFromTop (38), juce::Justification::centredLeft, true);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (detail, in, juce::Justification::topLeft, true);
    };
    const int th = (tiles.getHeight() - 20) / 3;
    if (result.hasRhythm())
    {
        auto bpmText = juce::String (result.bpm, result.bpm == std::round (result.bpm) ? 0 : 1);
        tile (tiles.removeFromTop (th), "BPM", bpmText, juce::String ((int) result.downbeats.size()) + tr (" bars"));
        tiles.removeFromTop (10);
        auto conf = result.keyConfidence >= 0.75 ? tr ("high confidence") : result.keyConfidence >= 0.5 ? tr ("medium confidence")
                                                                                               : tr ("low confidence — double-check");
        tile (tiles.removeFromTop (th), tr ("KEY"), result.keyShort(),
              result.key + " " + result.modeText() + "  ·  " + juce::String (conf));
        tiles.removeFromTop (10);
        tile (tiles.removeFromTop (th), tr ("TIME SIG"), juce::String (result.beatsPerBar) + "/" + juce::String (result.beatUnit),
              result.beatsPerBar == 3 ? tr ("ternary") : result.beatsPerBar == 4 ? tr ("quaternary") : juce::String());
    }

    if (! chart.isVisible())
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (13.5f));
        g.drawFittedText (tr ("Chords not analysed — tick \"Find the chords\" and analyse again."),
                          resultArea.withTrimmedLeft (tilesArea.getRight() - resultArea.getX()).reduced (24),
                          juce::Justification::centred, 2);
    }
}

void AnalysisPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (76));
    r.removeFromTop (10);
    picker.setBounds (r.removeFromTop (30).withWidth (juce::jmin (r.getWidth(), 620)));
    r.removeFromTop (10);

    auto opts = r.removeFromTop (26);
    withChords.setBounds (opts.removeFromLeft (200));
    simplify.setBounds (opts.removeFromLeft (330));
    autoAfterSeparation.setBounds (r.removeFromTop (26).withWidth (juce::jmin (r.getWidth(), 460)));
    r.removeFromTop (10);
    process.setBounds (r.removeFromTop (34).withWidth (150));
    r.removeFromTop (14);

    resultArea = r;
    auto inner = r.reduced (14);
    auto buttons = inner.removeFromBottom (30);
    inner.removeFromBottom (10);
    tilesArea = inner.removeFromLeft (juce::jmin (230, inner.getWidth() / 3));
    inner.removeFromLeft (14);
    chart.setBounds (inner);
    updateChart();
    openStudio.setBounds (buttons.removeFromLeft (150));
    buttons.removeFromLeft (8);
    if (openChart.isVisible())
    {
        openChart.setBounds (buttons.removeFromLeft (150));
        buttons.removeFromLeft (8);
    }
    revealButton.setBounds (buttons.removeFromLeft (150));
}

} // namespace sonidus
