#include "ExportPanel.h"
#include "I18n.h"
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
            { "Click", "Click" }, { "Guia", tr ("Guide (voice)") }, { "Drums", tr ("Drums") }, { "Bass", tr ("Bass") },
            { "Guitar", tr ("Guitar") }, { "Piano", tr ("Keys") }, { "Other", tr ("Other") }, { "Instrumental", "Playback" },
            { "Vocals", tr ("Vocals") }, { "Lead Vocals", tr ("Lead vocal") }, { "Backing Vocals", tr ("Backing vocals") } };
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

    mode.addItem (tr ("Include"), 1);
    mode.addItem (tr ("Muted"), 2);
    mode.addItem (tr ("Out"), 3);
    mode.setTooltip (tr ("Muted: the file is exported but does not play in the L/R file and arrives muted in Live (e.g. a live bassist). Out: not exported."));
    auto s = owner.trackSettings (label);
    auto m = s.getProperty ("mode", "on").toString();
    mode.setSelectedId (m == "mute" ? 2 : m == "off" ? 3 : 1, juce::dontSendNotification);
    mode.onChange = [this] { store(); repaint(); };
    addAndMakeVisible (mode);

    gain.setRange (-24.0, 6.0, 0.5);
    gain.setValue ((double) s.getProperty ("gain_db", 0.0), juce::dontSendNotification);
    gain.setDoubleClickReturnValue (true, 0.0);
    gain.setTooltip (tr ("This track's gain in the export (double-click resets to 0 dB)"));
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
      picker (h, tr ("Song"), [] (const HistoryStore& hs) { return librarySongs (hs); })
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

    styleCaption (tracksLabel, tr ("Tracks"));
    styleCaption (formatsLabel, tr ("Formats"));
    styleCaption (optionsLabel, tr ("Options"));
    styleCaption (destLabel, tr ("Save to"));
    styleCaption (destInfo, {});
    styleCaption (countLabel, tr ("Count-in"));
    styleCaption (rateLabel, tr ("Rate"));
    styleCaption (sideLabel, tr ("Click on"));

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
    liveTarget.setTooltip (tr ("Exports the WAV folder and creates one track per track in the open Live (no warp, at bar 1), the tempo and a marker per section. Needs the \"Sonidus\" Control Surface active."));
    playbackTarget.setTooltip (tr ("WAV 48 kHz / 24-bit with English names (Click, Guide, Drums…), tempo map in MIDI and markers in CSV, as multitrack playback apps expect."));

    countIn.addItem (tr ("No count-in"), 1);
    countIn.addItem (tr ("1 bar"), 2);
    countIn.addItem (tr ("2 bars"), 3);
    countIn.setSelectedId ((int) settings.getProperty ("vsCountIn", 1) + 1, juce::dontSendNotification);
    countIn.onChange = [this] { save ("vsCountIn", countIn.getSelectedId() - 1); };
    countIn.setTooltip (tr ("Bars of click before the song. The silence needed is added at the start of all tracks."));
    rate.addItem (tr ("Original"), 1);
    rate.addItem (tr ("44.1 kHz"), 2);
    rate.addItem (tr ("48 kHz"), 3);
    auto sr = (int) settings.getProperty ("vsRate", 0);
    rate.setSelectedId (sr == 44100 ? 2 : sr == 48000 ? 3 : 1, juce::dontSendNotification);
    rate.onChange = [this] { save ("vsRate", rate.getSelectedId() == 2 ? 44100 : rate.getSelectedId() == 3 ? 48000 : 0); };
    side.addItem (tr ("Left (L)"), 1);
    side.addItem (tr ("Right (R)"), 2);
    side.setSelectedId (settings.getProperty ("vsSide", "left").toString() == "right" ? 2 : 1, juce::dontSendNotification);
    side.onChange = [this] { save ("vsSide", side.getSelectedId() == 2 ? "right" : "left"); };
    side.setTooltip (tr ("Which side of the L/R file carries the click and the guide (the band goes on the other)"));

    destButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    destButton.onClick = [this] { chooseFolder(); };
    destReset.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    destReset.setTooltip (tr ("Back to the song folder"));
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
        showStatus (tr ("Files exported, but Live did not respond: activate the \"Sonidus\" Control Surface"), true);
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
            safe->showStatus (tr ("Live: ") + *failed, true);
        else if (*done > total)
            safe->showStatus (tr ("In Live: ") + juce::String (total) + tr (" tracks, tempo and markers"));
        else
            safe->showStatus (tr ("Sending to Live… ") + juce::String (*done) + "/" + juce::String (total + 1));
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
    chooser = std::make_unique<juce::FileChooser> (tr ("Where to save the exports"), destination());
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
        info = tr ("Choose a song separated into stems");
    else
    {
        auto* click = clickEntryOf (history, songId);
        info = e->title + "  ·  "_u
               + (click != nullptr ? tr ("click and sections from Click and guides")
                                   : tr ("no Click and guides yet: tempo and sections detected on export"));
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
    g.drawText (tr ("Export VS"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Stems, click and guide aligned to the same sample, with the same length and rate: ready for the stage."),
                r.removeFromTop (20), juce::Justification::centredLeft, true);
    if (rows.isEmpty())
    {
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (tr ("The song's tracks appear here."), trackView.getBounds(), juce::Justification::centredLeft);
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
// "Export VS" in the action registry: tool page, Studio (Song) and the suggestion once the click exists.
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
    a.label = tr ("Export VS");
    a.description = tr ("Stems, click and guide aligned: WAV folder, L/R file, playback apps or Live");
    a.icon = "export";
    a.colour = Colours::accent;
    a.group = tr ("Build the VS");
    a.order = 140;
    a.pageHeight = ExportPanel::preferredHeight;
    a.setPageFile = [panel] (const juce::File& f) { panel->setSongFile (f); };
    a.forSong = [] (const ActionContext& c) { return preferredStem (*c.song).existsAsFile(); };
    a.run = [h] (const ActionContext& c) { h->openPage ("export_vs", preferredStem (*c.song)); };
    a.suggest = [] (const ActionContext& c) -> juce::String
    {
        if (c.hasDerived ("click") && ! c.hasDerived ("vsexport") && preferredStem (*c.song).existsAsFile())
            return tr ("Click and guides ready. Export the VS with stems, click and guide aligned?");
        return {};
    };
    registry.add (std::move (a), std::move (page));
});

} // namespace sonidus
