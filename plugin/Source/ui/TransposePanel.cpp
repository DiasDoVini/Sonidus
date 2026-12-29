#include "TransposePanel.h"
#include "I18n.h"
#include "Actions.h"
#include "ClickPanel.h"
#include "../SongAnalysis.h"

namespace sonidus
{

namespace
{
    const juce::StringArray kitPieces { "Kick", "Snare", "Toms", "Hi-Hat", "Ride", "Crash" };

    /** "Bass MIDI (120 notas, …) [Tom D]" -> "Bass"; "Bass [Tom D]" -> "Bass". */
    juce::String baseLabel (const juce::String& outputName)
    {
        return outputName.upToFirstOccurrenceOf (" [", false, false)
                         .upToFirstOccurrenceOf (" MIDI", false, true).trim();
    }

    bool isDrumOrGuide (const juce::String& label)
    {
        return label.equalsIgnoreCase ("Drums") || kitPieces.contains (label) || label == "Click" || label == "Guia"
            || label == "Acordes" || label == tr ("Chords");
    }

    void styleLabel (juce::Label& l, const juce::String& text, bool dim = true)
    {
        l.setText (text, juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, dim ? Colours::textDim : Colours::text);
        l.setFont (juce::FontOptions (13.0f));
    }
}

juce::String TransposePanel::keyName (int pc, bool isMinor)
{
    static const char* major[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static const char* minorNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };
    pc = ((pc % 12) + 12) % 12;
    return isMinor ? juce::String (minorNames[pc]) + "m" : juce::String (major[pc]);
}

int TransposePanel::pitchClassOf (const juce::String& name)
{
    static const int letters[] = { 9, 11, 0, 2, 4, 5, 7 }; // A..G
    if (name.isEmpty())
        return -1;
    auto c = juce::CharacterFunctions::toUpperCase (name[0]);
    if (c < 'A' || c > 'G')
        return -1;
    int pc = letters[c - 'A'];
    for (int i = 1; i < juce::jmin (3, name.length()); ++i)
    {
        if (name[i] == '#') ++pc;
        else if (name[i] == 'b') --pc;
        else break;
    }
    return ((pc % 12) + 12) % 12;
}

juce::var TransposePanel::songFiles (const HistoryStore& h, const HistoryEntry& song)
{
    juce::Array<juce::var> files;
    juce::StringArray seen; // paths
    auto add = [&] (const JobOutput& o)
    {
        if (! o.file.existsAsFile() || seen.contains (o.file.getFullPathName()))
            return;
        seen.add (o.file.getFullPathName());
        auto* f = new juce::DynamicObject();
        f->setProperty ("kind", o.kind);
        f->setProperty ("name", o.name);
        f->setProperty ("path", o.file.getFullPathName());
        files.add (juce::var (f));
    };
    bool haveAnalysis = false, haveChords = false, haveGrid = false;
    for (auto& o : song.outputs)
    {
        if (o.kind == "audio" && kitPieces.contains (o.name))
            continue; // only useful for drum replacement, and Drums already has them
        if (o.kind == "audio" || o.kind == "midi" || o.kind == "analysis" || o.kind == "chords" || o.kind == "grid")
            add (o);
        haveAnalysis = haveAnalysis || o.kind == "analysis";
        haveChords = haveChords || o.kind == "chords";
        haveGrid = haveGrid || o.kind == "grid";
    }
    if (! haveGrid)
        if (auto* click = clickEntryOf (h, song.id))
            for (auto& o : click->outputs)
                if (o.kind == "grid" || (o.kind == "audio" && (o.name == "Click" || o.name == "Guia")))
                    add (o);
    for (auto* c : h.childrenOf (song.id)) // newest first
    {
        if (c->type == "drums2midi" || c->type == "notes2midi")
        {
            for (auto& o : c->outputs)
                if (o.kind == "midi")
                    add (o);
        }
        else if (SongAnalysis::isAnalysisType (c->type))
        {
            for (auto& o : c->outputs)
            {
                if (o.kind == "analysis" && ! haveAnalysis) { add (o); haveAnalysis = true; }
                if (o.kind == "chords" && ! haveChords)
                {
                    add (o);
                    haveChords = true;
                    for (auto& m : c->outputs) // its chord MIDI goes with it (the engine rewrites it)
                        if (m.kind == "midi")
                            add (m);
                }
            }
        }
    }
    return juce::var (files);
}

//==============================================================================
TransposePanel::TransposePanel (juce::var& s, HistoryStore& h)
    : settings (s), history (h),
      songPicker (h, tr ("Song"), [] (const HistoryStore& hs) { return librarySongs (hs); }),
      filePicker (h, tr ("From the library"), [] (const HistoryStore& hs)
      {
          // Stems and pitched MIDI: drums, click and guide have no key.
          std::vector<HistoryPicker::Item> items;
          for (auto* e : hs.getEntries())
              for (auto& o : e->outputs)
                  if ((o.kind == "audio" || o.kind == "midi") && o.file.existsAsFile() && ! isDrumOrGuide (baseLabel (o.name)))
                      items.push_back ({ e->title + "  ·  "_u + (o.kind == "midi" ? baseLabel (o.name) + " MIDI" : o.name) + "  ·  "_u
                                             + juce::Time ((juce::int64) (e->finished * 1000.0)).formatted ("%d/%m %H:%M"),
                                         o.file });
          return items;
      })
{
    songChip.onClick = [this] { setSongMode (true); };
    fileChip.onClick = [this] { setSongMode (false); };
    addAndMakeVisible (songChip);
    addAndMakeVisible (fileChip);

    songPicker.onPick = [this] (const juce::File& f)
    {
        if (auto* e = history.findByOutput (f))
            setSong (e->isDerived() ? e->parent : e->id);
    };
    filePicker.onPick = [this] (const juce::File& f) { setFile (f); };
    drop.setFileTypes ("*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.m4a;*.mid;*.midi",
                       ".wav;.mp3;.flac;.aif;.aiff;.ogg;.m4a;.mid;.midi", tr ("Choose a stem or a MIDI"));
    drop.onFileChosen = [this] (const juce::File& f) { setFile (f); };
    for (juce::Component* c : { (juce::Component*) &songPicker, (juce::Component*) &filePicker, (juce::Component*) &drop })
        addChildComponent (c);

    styleLabel (songInfo, {}, false);
    styleLabel (keyLabel, tr ("Current key"));
    styleLabel (targetLabel, tr ("New key"));
    styleLabel (shiftLabel, {}, false);
    shiftLabel.setJustificationType (juce::Justification::centred);
    for (auto* l : { &songInfo, &keyLabel, &targetLabel, &shiftLabel })
        addAndMakeVisible (l);

    fromKey.addItem (tr ("I don't know (semitones only)"), 100);
    for (int m = 0; m < 2; ++m)
        for (int pc = 0; pc < 12; ++pc)
            fromKey.addItem (keyName (pc, m == 1) + (m == 1 ? tr ("  (minor)") : tr ("  (major)")), 1 + pc + 12 * m);
    fromKey.setTooltip (tr ("The key the song is in. It comes from the BPM and key analysis when there is one; otherwise choose here to see the key names."));
    fromKey.onChange = [this]
    {
        auto id = fromKey.getSelectedId();
        fromPc = id == 100 || id == 0 ? -1 : (id - 1) % 12;
        minor = id != 100 && id > 12;
        keyFromAnalysis = false;
        updateState();
    };
    addAndMakeVisible (fromKey);

    for (int i = 0; i < 12; ++i)
    {
        auto* c = keyChips.add (new Chip ({}, Chip::Style::outline));
        c->onClick = [this, i]
        {
            if (fromPc < 0)
                return;
            int d = ((i - fromPc) % 12 + 12) % 12; // chip i is the key with tonic i
            setSemitones (d > 6 ? d - 12 : d);      // the nearest way: up to a tritone either side
        };
        addAndMakeVisible (c);
    }
    down.setTooltip (tr ("One semitone down"));
    up.setTooltip (tr ("One semitone up"));
    down.onClick = [this] { setSemitones (semitones - 1); };
    up.onClick = [this] { setSemitones (semitones + 1); };
    addAndMakeVisible (down);
    addAndMakeVisible (up);

    includeDrums.setToggleState ((bool) settings.getProperty ("transposeDrums", false), juce::dontSendNotification);
    includeDrums.setTooltip (tr ("Drums, click and guide have no key and are copied unchanged. Tick to tune the drums too (toms and snare follow the new key)."));
    includeDrums.onClick = [this] { save ("transposeDrums", includeDrums.getToggleState()); };
    addAndMakeVisible (includeDrums);

    note.setColour (juce::Label::textColourId, Colours::textDim);
    note.setFont (juce::FontOptions (12.5f));
    note.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (note);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        if (! onProcess || semitones == 0)
            return;
        auto* o = new juce::DynamicObject();
        o->setProperty ("semitones", semitones);
        if (fromPc >= 0)
        {
            o->setProperty ("from_key", keyName (fromPc, false));
            o->setProperty ("mode", minor ? "minor" : "major");
        }
        if (songMode)
        {
            auto* e = songEntry();
            if (e == nullptr)
                return;
            o->setProperty ("song", true);
            o->setProperty ("base", e->title);
            o->setProperty ("files", songFiles (history, *e));
            o->setProperty ("include_drums", includeDrums.getToggleState());
            onProcess (SongAnalysis::inputForEntry (*e), juce::var (o));
        }
        else
        {
            if (! file.existsAsFile())
                return;
            o->setProperty ("label", fileLabel());
            onProcess (file, juce::var (o));
        }
    };
    addAndMakeVisible (process);

    history.addChangeListener (this);
    const bool savedMode = (bool) settings.getProperty ("transposeSongMode", true);
    file = juce::File (settings.getProperty ("transposeFile", "").toString());
    drop.setFile (file.existsAsFile() ? file : juce::File());
    setSong (settings.getProperty ("transposeSong", "").toString());
    setSongMode (savedMode);
}

TransposePanel::~TransposePanel()
{
    history.removeChangeListener (this);
}

void TransposePanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (keyFromAnalysis || fromPc < 0)
        readKey(); // an analysis may have just finished
    updateState();
}

void TransposePanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

const HistoryEntry* TransposePanel::songEntry() const
{
    return songId.isNotEmpty() ? history.find (songId) : nullptr;
}

juce::String TransposePanel::fileLabel() const
{
    if (auto* e = history.findByOutput (file))
        for (auto& o : e->outputs)
            if (o.file == file)
                return baseLabel (o.name);
    return {};
}

void TransposePanel::setSongMode (bool s)
{
    songMode = s;
    save ("transposeSongMode", s);
    songChip.setStyle (s ? Chip::Style::accent : Chip::Style::outline);
    fileChip.setStyle (s ? Chip::Style::outline : Chip::Style::accent);
    songPicker.setVisible (s);
    includeDrums.setVisible (s);
    drop.setVisible (! s);
    filePicker.setVisible (! s);
    readKey();
    updateState();
}

void TransposePanel::setSong (const juce::String& id)
{
    auto* e = history.find (id);
    if (e != nullptr && e->isDerived())
        e = history.find (e->parent);
    songId = e != nullptr ? e->id : juce::String();
    save ("transposeSong", songId);
    if (e != nullptr && ! songMode)
        setSongMode (true);
    readKey();
    updateState();
}

void TransposePanel::setFile (const juce::File& f)
{
    file = f;
    drop.setFile (f);
    save ("transposeFile", f.getFullPathName());
    if (songMode)
        setSongMode (false);
    readKey();
    updateState();
}

void TransposePanel::readKey()
{
    SongAnalysis a;
    if (songMode)
    {
        if (auto* e = songEntry())
            a = SongAnalysis::loadFor (history, *e);
    }
    else if (file != juce::File())
    {
        if (auto* e = history.findByOutput (file))
        {
            auto* root = e->isDerived() ? history.find (e->parent) : e;
            if (root != nullptr)
                a = SongAnalysis::loadFor (history, *root);
        }
        if (a.key.isEmpty())
            a = SongAnalysis::loadForSource (history, file);
    }
    auto pc = pitchClassOf (a.key);
    if (pc >= 0)
    {
        fromPc = pc;
        minor = a.mode == "minor";
        keyFromAnalysis = true;
    }
    else if (keyFromAnalysis)
    {
        fromPc = -1; // the song changed and this one has no analysis
        keyFromAnalysis = false;
    }
    fromKey.setSelectedId (fromPc < 0 ? 100 : 1 + fromPc + (minor ? 12 : 0), juce::dontSendNotification);
}

void TransposePanel::setSemitones (int s)
{
    semitones = juce::jlimit (-12, 12, s);
    updateState();
}

void TransposePanel::updateState()
{
    // Song / file line.
    if (songMode)
    {
        auto* e = songEntry();
        songInfo.setText (e == nullptr ? juce::String (tr ("Choose a song from the library (it needs stems)"))
                                       : e->title + "  ·  "_u + juce::String (songFiles (history, *e).size()) + tr (" files"),
                          juce::dontSendNotification);
    }
    else
    {
        auto label = fileLabel();
        songInfo.setText (! file.existsAsFile() ? juce::String (tr ("Choose a stem or a MIDI"))
                                                 : (label.isNotEmpty() ? label + "  ·  "_u : juce::String()) + file.getFileName(),
                          juce::dontSendNotification);
    }

    // Key chips: the tonic of each target key, in the song's mode.
    const int target = fromPc >= 0 ? ((fromPc + semitones) % 12 + 12) % 12 : -1;
    for (int i = 0; i < keyChips.size(); ++i)
    {
        auto* c = keyChips[i];
        c->setText (keyName (i, minor));
        c->setVisible (fromPc >= 0);
        c->setStyle (i == target && semitones != 0 ? Chip::Style::accent
                     : i == fromPc ? Chip::Style::neutral : Chip::Style::outline);
        c->setTooltip (i == fromPc ? tr ("Current key") : juce::String());
    }

    juce::String shift = semitones == 0 ? juce::String (tr ("No change"))
                       : (semitones > 0 ? "+" : "") + juce::String (semitones)
                             + (std::abs (semitones) == 1 ? tr (" semitone") : tr (" semitones"))
                             + (semitones > 0 ? tr (" (up)") : tr (" (down)"));
    if (target >= 0 && semitones != 0)
        shift = keyName (fromPc, minor) + " → "_u + keyName (target, minor) + "   ·   "_u + shift;
    shiftLabel.setText (shift, juce::dontSendNotification);
    down.setEnabled (semitones > -12);
    up.setEnabled (semitones < 12);

    const bool hasInput = songMode ? songEntry() != nullptr : file.existsAsFile();
    process.setEnabled (hasInput && semitones != 0);
    process.setButtonText (target >= 0 && semitones != 0 ? tr ("Transpose to ") + keyName (target, minor) : juce::String (tr ("Transpose")));

    juce::String text;
    if (songMode)
        text = tr ("Creates a new song in the Library, \"(Key X)\", with the stems and MIDIs in the new key and the chords rewritten. Drums, click and guide go along unchanged. Open it in the Studio to listen or send to Live.");
    else
        text = tr ("The result shows up in the Studio as a new track of the song (muted, to compare with the original). In MIDI only the notes change; in audio the length and tempo stay the same.");
    if (std::abs (semitones) > 4)
        text += tr ("\nAbove 4 semitones the voice starts to sound different (higher or lower than natural).");
    note.setText (text, juce::dontSendNotification);
    resized();
}

void TransposePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("Transpose key"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Changes the key of a whole song (stems, MIDI and chords) or of one track, without changing the tempo."),
                r.removeFromTop (20), juce::Justification::centredLeft, true);
}

void TransposePanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    {
        auto row = r.removeFromTop (Chip::height);
        songChip.setBounds (row.removeFromLeft (songChip.getIdealWidth()));
        row.removeFromLeft (8);
        fileChip.setBounds (row.removeFromLeft (fileChip.getIdealWidth()));
    }
    r.removeFromTop (12);
    if (songMode)
    {
        songPicker.setBounds (r.removeFromTop (30));
        r.removeFromTop (6);
        songInfo.setBounds (r.removeFromTop (22));
    }
    else
    {
        drop.setBounds (r.removeFromTop (70));
        r.removeFromTop (8);
        filePicker.setBounds (r.removeFromTop (30));
        r.removeFromTop (4);
        songInfo.setBounds (r.removeFromTop (22));
    }
    r.removeFromTop (12);

    constexpr int captionW = 100;
    {
        auto row = r.removeFromTop (30);
        keyLabel.setBounds (row.removeFromLeft (captionW));
        fromKey.setBounds (row.removeFromLeft (220).reduced (0, 2));
    }
    r.removeFromTop (10);
    if (fromPc >= 0) // key known: pick the new key by name, fine-tune with -/+
    {
        auto row = r.removeFromTop (Chip::height);
        targetLabel.setBounds (row.removeFromLeft (captionW));
        const int w = juce::jmin (52, (row.getWidth() - 11 * 6) / 12);
        for (auto* c : keyChips)
        {
            c->setBounds (row.removeFromLeft (w));
            row.removeFromLeft (6);
        }
        r.removeFromTop (10);
    }
    {
        auto row = r.removeFromTop (30);
        if (fromPc < 0) // key unknown: semitones only
            targetLabel.setBounds (row.removeFromLeft (captionW));
        else
            row.removeFromLeft (captionW);
        down.setBounds (row.removeFromLeft (34));
        shiftLabel.setBounds (row.removeFromLeft (360));
        up.setBounds (row.removeFromLeft (34));
    }
    r.removeFromTop (10);
    if (songMode)
        includeDrums.setBounds (r.removeFromTop (26).withTrimmedLeft (captionW));
    r.removeFromTop (8);
    auto row = r.removeFromTop (34);
    process.setBounds (row.removeFromLeft (captionW + 200).withTrimmedLeft (captionW));
    r.removeFromTop (8);
    note.setBounds (r.removeFromTop (56).withTrimmedLeft (captionW));
}

//==============================================================================
// Tool page + Studio actions.
static ActionRegistry::Registration transposeRegistration ([] (ActionRegistry& r, ActionHost& host)
{
    auto* h = &host;
    auto page = std::make_unique<TransposePanel> (host.getSettings(), host.getHistory());
    auto* p = page.get();
    p->onProcess = [h] (const juce::File& f, const juce::var& o) { h->submit ("transpose", f, o); };

    {
        Action a;
        a.id = "transpose";
        a.label = tr ("Transpose key");
        a.description = tr ("Changes the song's key (stems, MIDI and chords) or one track's");
        a.icon = "sharp";
        a.colour = Colours::midi;
        a.group = tr ("Build the VS");
        a.order = 115; // after BPM, tom e acordes (110): the key it finds is what this starts from
        a.contextLabel = tr ("Transpose this track");
        a.forLane = [] (const ActionContext& c)
        {
            return c.hasLane() && c.lane->file.existsAsFile() && ! (c.lane->isMidi && c.lane->midiKind == "drums")
                && ! isDrumOrGuide (baseLabel (c.lane->name));
        };
        a.run = [h, p] (const ActionContext& c)
        {
            if (c.hasLane())
                p->setFile (c.lane->file);
            h->openPage ("transpose");
        };
        a.pageHeight = TransposePanel::preferredHeight;
        a.setPageFile = [p] (const juce::File& f) { p->setFile (f); };
        r.add (std::move (a), std::move (page));
    }
    {
        Action a;
        a.id = "transpose_song";
        a.label = tr ("Transpose the song");
        a.description = tr ("A copy of the song in another key: stems, MIDI and chords");
        a.icon = "sharp";
        a.colour = Colours::midi;
        a.order = 45;
        a.key = juce::KeyPress ('t');
        a.forSong = [] (const ActionContext& c) { return SongAnalysis::inputForEntry (*c.song).existsAsFile(); };
        a.run = [h, p] (const ActionContext& c)
        {
            p->setSong (c.song->id);
            h->openPage ("transpose");
        };
        r.add (std::move (a));
    }
});

} // namespace sonidus
