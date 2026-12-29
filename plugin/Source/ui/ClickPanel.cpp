#include "ClickPanel.h"
#include "I18n.h"
#include "Actions.h"

namespace sonidus
{

static void styleCaption (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, Colours::textDim);
    l.setFont (juce::FontOptions (13.0f));
}

std::vector<HistoryPicker::Item> librarySongs (const HistoryStore& h)
{
    std::vector<HistoryPicker::Item> items;
    for (auto* e : h.getEntries())
    {
        // Separations, and songs made from them (a transposed copy is a song of its own).
        if (e->isDerived() || (e->type != "separate" && e->type != "transpose"))
            continue;
        auto f = preferredStem (*e);
        if (f.existsAsFile())
            items.push_back ({ e->title + "  ·  "_u + juce::Time ((juce::int64) (e->finished * 1000.0)).formatted ("%d/%m %H:%M"), f });
    }
    return items;
}

juce::File preferredStem (const HistoryEntry& e)
{
    if (auto* d = e.findOutput ("Drums"); d != nullptr && d->file.existsAsFile())
        return d->file;
    for (auto& o : e.outputs)
        if (o.kind == "audio" && o.file.existsAsFile())
            return o.file;
    return {};
}

juce::var stemsOf (const HistoryEntry& e)
{
    auto* o = new juce::DynamicObject();
    for (auto& out : e.outputs)
        if (out.kind == "audio" && out.file.existsAsFile() && ! o->hasProperty (out.name))
            o->setProperty (out.name, out.file.getFullPathName());
    return juce::var (o);
}

const HistoryEntry* clickEntryOf (const HistoryStore& h, const juce::String& songId)
{
    for (auto* c : h.childrenOf (songId))
        if (c->type == "click")
            return c;
    return nullptr;
}

//==============================================================================
ClickPanel::ClickPanel (juce::var& s, HistoryStore& h)
    : settings (s), history (h),
      picker (h, tr ("From the library"), [] (const HistoryStore& hs) { return librarySongs (hs); })
{
    picker.onPick = [this] (const juce::File& f)
    {
        drop.setFile (f);
        save ("lastClickFile", f.getFullPathName());
        updateState();
    };
    addAndMakeVisible (picker);
    addAndMakeVisible (drop);
    drop.onFileChosen = [this] (const juce::File& f)
    {
        save ("lastClickFile", f.getFullPathName());
        updateState();
    };
    juce::File last (settings.getProperty ("lastClickFile", "").toString());
    if (DropZone::isAudioFile (last))
        drop.setFile (last);

    styleCaption (countLabel, tr ("Count-in"));
    countIn.addItem (tr ("No count-in"), 1);
    countIn.addItem (tr ("1 bar"), 2);
    countIn.addItem (tr ("2 bars"), 3);
    countIn.setSelectedId ((int) settings.getProperty ("clickCountIn", 1) + 1, juce::dontSendNotification);
    countIn.onChange = [this] { save ("clickCountIn", countIn.getSelectedId() - 1); updateState(); };
    countIn.setTooltip (tr ("Bars of click before the song starts. If there is no room before the first beat, Export VS adds the silence needed."));
    speakCount.setToggleState ((bool) settings.getProperty ("clickSpeakCount", true), juce::dontSendNotification);
    speakCount.onClick = [this] { save ("clickSpeakCount", speakCount.getToggleState()); };

    styleCaption (clickLabel, "Click");
    accent.setToggleState ((bool) settings.getProperty ("clickAccent", true), juce::dontSendNotification);
    accent.onClick = [this] { save ("clickAccent", accent.getToggleState()); };
    subdivide.setToggleState ((bool) settings.getProperty ("clickSubdivide", false), juce::dontSendNotification);
    subdivide.onClick = [this] { save ("clickSubdivide", subdivide.getToggleState()); };
    subdivide.setTooltip (tr ("A quieter click in the middle of each beat: helps with slow songs"));

    styleCaption (pulseLabel, tr ("Pulse"));
    pulse.addItem (tr ("As detected"), 1);
    pulse.addItem (tr ("Half (ballad counted double)"), 2);
    pulse.addItem (tr ("Double (counted in half)"), 3);
    auto scale = (double) settings.getProperty ("clickTempoScale", 1.0);
    pulse.setSelectedId (scale < 0.75 ? 2 : scale > 1.5 ? 3 : 1, juce::dontSendNotification);
    pulse.onChange = [this] { save ("clickTempoScale", pulse.getSelectedId() == 2 ? 0.5 : pulse.getSelectedId() == 3 ? 2.0 : 1.0); };
    pulse.setTooltip (tr ("If the click comes out at double (or half) the tempo the band feels, adjust here and generate again"));

    styleCaption (voiceLabel, tr ("Guide voice"));
    voice.addItem (tr ("Female Windows voice"), 1);
    voice.addItem (tr ("Male Windows voice"), 2);
    voice.setSelectedId (settings.getProperty ("clickVoice", "maria").toString() == "daniel" ? 2 : 1, juce::dontSendNotification);
    voice.onChange = [this] { save ("clickVoice", voice.getSelectedId() == 2 ? "daniel" : "maria"); };
    recordingsButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    recordingsButton.setTooltip (tr ("A folder with your recordings, one file per cue: Intro.wav, Verse.wav, Chorus.wav, 1.wav, 2.wav… (the Portuguese names such as Verso.wav and Refrão.wav also work). Each recording replaces the Windows voice for that cue."));
    recordingsButton.onClick = [this] { chooseRecordings(); };
    clearRecordings.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    clearRecordings.setTooltip (tr ("Use the Windows voice only"));
    clearRecordings.onClick = [this] { save ("clickRecordings", ""); updateState(); };
    styleCaption (recordingsInfo, {});

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        auto f = drop.getFile();
        if (! onProcess || ! DropZone::isAudioFile (f))
            return;
        auto* song = history.findByOutput (f);
        if (song != nullptr && song->isDerived())
            song = history.find (song->parent);
        onProcess (f, buildOptions (song), song != nullptr ? song->id : juce::String());
    };

    for (juce::Component* c : { (juce::Component*) &countLabel, (juce::Component*) &countIn, (juce::Component*) &speakCount,
                                (juce::Component*) &clickLabel, (juce::Component*) &accent, (juce::Component*) &subdivide,
                                (juce::Component*) &pulseLabel, (juce::Component*) &pulse, (juce::Component*) &voiceLabel,
                                (juce::Component*) &voice, (juce::Component*) &recordingsButton, (juce::Component*) &clearRecordings,
                                (juce::Component*) &recordingsInfo, (juce::Component*) &process })
        addAndMakeVisible (c);
    updateState();
}

void ClickPanel::setFile (const juce::File& f)
{
    if (! DropZone::isAudioFile (f))
        return;
    drop.setFile (f);
    save ("lastClickFile", f.getFullPathName());
    updateState();
}

juce::var ClickPanel::buildOptions (const HistoryEntry* song) const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("count_in", countIn.getSelectedId() - 1);
    o->setProperty ("speak_count", speakCount.getToggleState());
    o->setProperty ("accent", accent.getToggleState());
    o->setProperty ("subdivide", subdivide.getToggleState());
    o->setProperty ("tempo_scale", settings.getProperty ("clickTempoScale", 1.0));
    o->setProperty ("voice", voice.getSelectedId() == 2 ? "daniel" : "maria");
    o->setProperty ("recordings", settings.getProperty ("clickRecordings", ""));
    if (song != nullptr)
    {
        o->setProperty ("stems", stemsOf (*song));
        o->setProperty ("title", song->title);
        // A new run rewrites the same Click/Guia files: it takes the previous run's place in the library.
        if (auto* previous = clickEntryOf (history, song->id))
            o->setProperty ("replaces", previous->id);
    }
    return juce::var (o);
}

void ClickPanel::chooseRecordings()
{
    chooser = std::make_unique<juce::FileChooser> (tr ("Folder with the guide recordings"),
                                                   juce::File (settings.getProperty ("clickRecordings", "").toString()));
    juce::Component::SafePointer<ClickPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;
        safe->save ("clickRecordings", fc.getResult().getFullPathName());
        safe->updateState();
    });
}

void ClickPanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void ClickPanel::updateState()
{
    juce::File rec (settings.getProperty ("clickRecordings", "").toString());
    const bool hasRec = rec.isDirectory();
    recordingsInfo.setText (hasRec ? rec.getFileName() + tr (" (replaces the voice when it has the cue)")
                                   : juce::String (tr ("None: everything in the Windows voice")),
                            juce::dontSendNotification);
    clearRecordings.setVisible (hasRec);
    speakCount.setEnabled (countIn.getSelectedId() > 1);
    process.setEnabled (DropZone::isAudioFile (drop.getFile()));
    resized();
}

void ClickPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("Click and guides"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Click at the song's real tempo (with the band's variations) and a voice announcing each part one bar ahead."),
                r.removeFromTop (20), juce::Justification::centredLeft, true);

    g.setFont (juce::FontOptions (12.5f));
    g.drawText (tr ("Then check the sections in the Studio: drag, rename and click Render guides."),
                process.getBounds().withX (process.getRight() + 14).withRight (getWidth()), juce::Justification::centredLeft, true);
}

void ClickPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (86));
    r.removeFromTop (8);
    picker.setBounds (r.removeFromTop (30));
    r.removeFromTop (14);

    constexpr int captionW = 100;
    auto row = [&r] (int h) { auto x = r.removeFromTop (h); r.removeFromTop (8); return x; };

    auto rc = row (30);
    countLabel.setBounds (rc.removeFromLeft (captionW));
    countIn.setBounds (rc.removeFromLeft (180));
    rc.removeFromLeft (14);
    speakCount.setBounds (rc.removeFromLeft (340));

    auto rk = row (26);
    clickLabel.setBounds (rk.removeFromLeft (captionW));
    accent.setBounds (rk.removeFromLeft (220));
    subdivide.setBounds (rk.removeFromLeft (240));

    auto rp = row (30);
    pulseLabel.setBounds (rp.removeFromLeft (captionW));
    pulse.setBounds (rp.removeFromLeft (300));

    auto rv = row (30);
    voiceLabel.setBounds (rv.removeFromLeft (captionW));
    voice.setBounds (rv.removeFromLeft (220));
    rv.removeFromLeft (10);
    recordingsButton.setBounds (rv.removeFromLeft (160));
    rv.removeFromLeft (6);
    if (clearRecordings.isVisible())
    {
        clearRecordings.setBounds (rv.removeFromLeft (28));
        rv.removeFromLeft (6);
    }
    recordingsInfo.setBounds (rv);

    r.removeFromTop (6);
    process.setBounds (r.removeFromTop (34).withTrimmedLeft (captionW).withWidth (200));
}

//==============================================================================
// "Click and guides" in the action registry: tool page, Studio (Song), suggestion, and the Studio's
// "Renderizar guias" button.
static ActionRegistry::Registration registration ([] (ActionRegistry& registry, ActionHost& host)
{
    auto page = std::make_unique<ClickPanel> (host.getSettings(), host.getHistory());
    auto* panel = page.get();
    auto* h = &host;

    panel->onProcess = [h] (const juce::File& f, const juce::var& options, const juce::String& songId)
    {
        h->getStudio().prepareForRender (songId); // it may be playing this song's Click/Guia
        h->submit ("click", f, options);
    };
    host.getStudio().onRenderGuides = [h] (const juce::File& f, const juce::var& options) { h->submit ("click", f, options); };

    Action a;
    a.id = "click_guides";
    a.label = tr ("Click and guides");
    a.description = tr ("Click at the song's real tempo and a guide voice announcing the parts");
    a.icon = "metronome";
    a.colour = Colours::warn;
    a.group = tr ("Build the VS");
    a.order = 120;
    a.pageHeight = ClickPanel::preferredHeight;
    a.setPageFile = [panel] (const juce::File& f) { panel->setFile (f); };
    a.forSong = [] (const ActionContext& c) { return preferredStem (*c.song).existsAsFile(); };
    a.contextLabel = tr ("Generate click and guides");
    a.run = [h, panel] (const ActionContext& c)
    {
        auto file = preferredStem (*c.song);
        if (! file.existsAsFile())
            return;
        const auto songId = c.song->id;
        auto options = panel->buildOptions (c.song);
        if (c.hasDerived ("click"))
            h->getStudio().prepareForRender (songId); // the new run rewrites the Click/Guia files it is playing
        h->submit ("click", file, options);
        h->notify (tr ("Generating click and guides: the Click and Guide tracks and the sections appear here when done"));
    };
    a.suggest = [] (const ActionContext& c) -> juce::String
    {
        if (preferredStem (*c.song).existsAsFile() && ! c.hasDerived ("click"))
            return tr ("Generate a click at the song's real tempo and a guide voice that announces each part?");
        return {};
    };
    a.suggestLabel = tr ("Generate click and guides");
    registry.add (std::move (a), std::move (page));
});

} // namespace sonidus
