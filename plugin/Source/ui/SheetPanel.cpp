#include "SheetPanel.h"
#include "I18n.h"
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

    // Engine ids, in the order of the combo boxes (item id = index + 1).
    const char* instrumentIds[] = { "auto", "piano", "keys", "bass", "guitar", "acoustic", "vocals", "drums" };
    const char* rhythmIds[] = { "auto", "16", "8" };
    const char* meterIds[] = { "auto", "4/4", "3/4", "6/8", "12/8" };

    int indexOf (const char* const* ids, int n, const juce::String& id)
    {
        for (int i = 0; i < n; ++i)
            if (id == ids[i])
                return i;
        return 0;
    }

    /** "Song - Artist - Piano (2)" -> ("Song - Artist", "Piano"). */
    std::pair<juce::String, juce::String> splitName (const juce::File& f)
    {
        auto stem = f.getFileNameWithoutExtension();
        if (! stem.contains (" - "))
            return { stem, {} };
        auto base = stem.upToLastOccurrenceOf (" - ", false, false);
        auto label = stem.fromLastOccurrenceOf (" - ", false, false).trim();
        if (label.endsWithChar (')') && label.containsChar ('('))
            label = label.upToLastOccurrenceOf ("(", false, false).trim();
        return { base, label };
    }
}

juce::var SheetPanel::optionsFor (const juce::var& s, const juce::String& inst, const juce::Array<juce::File>& parts)
{
    auto* opts = new juce::DynamicObject();
    opts->setProperty ("instrument", inst);
    opts->setProperty ("quantize", s.getProperty ("sheetRhythm", "auto"));
    opts->setProperty ("time_signature", s.getProperty ("sheetMeter", "auto"));
    if (! parts.isEmpty())
    {
        juce::Array<juce::var> list;
        for (auto& f : parts)
            list.add (f.getFullPathName());
        opts->setProperty ("parts", list);
    }
    return juce::var (opts);
}

juce::Array<juce::File> SheetPanel::songMidis (const juce::File& midi)
{
    auto [base, label] = splitName (midi);
    juce::Array<juce::File> out;
    if (label.isEmpty())
        return out;
    std::map<juce::String, juce::File> newest; // per part label
    for (auto& f : midi.getParentDirectory().findChildFiles (juce::File::findFiles, false, "*.mid"))
    {
        auto [b, l] = splitName (f);
        if (b != base || l.isEmpty() || l.equalsIgnoreCase (label) || f == midi)
            continue;
        auto key = l.toLowerCase();
        auto it = newest.find (key);
        if (it == newest.end() || f.getLastModificationTime() > it->second.getLastModificationTime())
            newest[key] = f;
    }
    for (auto& [k, f] : newest)
        out.add (f);
    return out;
}

juce::File SheetPanel::bandScoreFor (const juce::File& midi)
{
    auto base = splitName (midi).first;
    return midi.getSiblingFile (base + " - Partitura.musicxml");
}

void SheetPanel::setFile (const juce::File& f)
{
    if (! drop.accepts (f))
        return;
    drop.setFile (f);
    save ("lastSheetFile", f.getFullPathName());
    updateState();
}

void SheetPanel::openScore (const juce::File& score)
{
    if (score.existsAsFile() && ! score.startAsProcess())
        score.revealToUser(); // no app for .musicxml: at least show where it is
}

SheetPanel::SheetPanel (juce::var& s, HistoryStore& history)
    : settings (s),
      picker (history, tr ("From history"), [] (const HistoryStore& h)
      {
          std::vector<HistoryPicker::Item> items;
          for (auto* entry : h.getEntries())
              for (auto& o : entry->outputs)
                  if (o.kind == "midi" && o.file.existsAsFile())
                      items.push_back ({ entry->title + "  ·  "_u + o.name.upToFirstOccurrenceOf (" (", false, false)
                                             + "  ·  "_u
                                             + juce::Time ((juce::int64) (entry->finished * 1000.0)).formatted ("%d/%m %H:%M"),
                                         o.file });
          return items;
      })
{
    drop.setFileTypes ("*.mid;*.midi", ".mid;.midi", tr ("Choose a MIDI file"));
    addAndMakeVisible (drop);
    drop.onFileChosen = [this] (const juce::File& f)
    {
        save ("lastSheetFile", f.getFullPathName());
        updateState();
    };
    juce::File last (settings.getProperty ("lastSheetFile", "").toString());
    if (drop.accepts (last))
        drop.setFile (last);

    picker.onPick = [this] (const juce::File& f)
    {
        drop.setFile (f);
        save ("lastSheetFile", f.getFullPathName());
        updateState();
    };
    addAndMakeVisible (picker);

    styleCaption (titleLabel, tr ("Title"));
    addAndMakeVisible (titleLabel);
    title.setTextToShowWhenEmpty (tr ("From the file name"), Colours::textDim);
    title.setFont (juce::FontOptions (14.0f));
    title.setIndents (8, 7);
    addAndMakeVisible (title);

    styleCaption (instrumentLabel, tr ("Instrument"));
    addAndMakeVisible (instrumentLabel);
    juce::StringArray instNames { tr ("Automatic (from the file)"), tr ("Piano (grand staff)"), tr ("Keys / synth / organ"),
                                  tr ("Bass (bass clef)"), tr ("Guitar (treble 8vb)"), tr ("Acoustic guitar (treble 8vb)"), tr ("Vocals / melody"),
                                  tr ("Drums (percussion staff)") };
    instrument.addItemList (instNames, 1);
    instrument.setSelectedItemIndex (indexOf (instrumentIds, 8, settings.getProperty ("sheetInstrument", "auto")),
                                     juce::dontSendNotification);
    instrument.onChange = [this] { save ("sheetInstrument", instrumentId()); };
    addAndMakeVisible (instrument);

    styleCaption (rhythmLabel, tr ("Rhythm"));
    addAndMakeVisible (rhythmLabel);
    rhythm.addItemList ({ tr ("Automatic: sixteenths and triplets where they exist"), tr ("Sixteenths, no triplets"),
                          tr ("Eighths (simpler to read)") }, 1);
    rhythm.setSelectedItemIndex (indexOf (rhythmIds, 3, settings.getProperty ("sheetRhythm", "auto")),
                                 juce::dontSendNotification);
    rhythm.onChange = [this] { save ("sheetRhythm", rhythmIds[juce::jmax (0, rhythm.getSelectedItemIndex())]); };
    rhythm.setTooltip (tr ("Quantisation: the grid the notes snap to. Automatic picks per beat and keeps triplets and swing only where they really exist."));
    addAndMakeVisible (rhythm);

    styleCaption (meterLabel, tr ("Time signature"));
    addAndMakeVisible (meterLabel);
    meter.addItemList ({ tr ("Automatic (detect)"), "4/4", "3/4", "6/8", "12/8" }, 1);
    meter.setSelectedItemIndex (indexOf (meterIds, 5, settings.getProperty ("sheetMeter", "auto")),
                                juce::dontSendNotification);
    meter.onChange = [this] { save ("sheetMeter", meterIds[juce::jmax (0, meter.getSelectedItemIndex())]); };
    addAndMakeVisible (meter);

    band.setToggleState ((bool) settings.getProperty ("sheetBand", false), juce::dontSendNotification);
    band.onClick = [this] { save ("sheetBand", band.getToggleState()); updateState(); };
    band.setTooltip (tr ("A single score, with one staff per instrument (drums, bass, keys...) and the same bars."));
    addAndMakeVisible (band);
    styleCaption (bandHint, {});
    addAndMakeVisible (bandHint);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        auto f = drop.getFile();
        if (! onProcess || ! drop.accepts (f))
            return;
        auto parts = band.getToggleState() ? songMidis (f) : juce::Array<juce::File>();
        auto opts = optionsFor (settings, instrumentId(), parts);
        if (auto* o = opts.getDynamicObject())
            if (title.getText().trim().isNotEmpty())
                o->setProperty ("title", title.getText().trim());
        onProcess (f, opts);
    };
    addAndMakeVisible (process);

    updateState();
}

juce::String SheetPanel::instrumentId() const
{
    return instrumentIds[juce::jlimit (0, 7, instrument.getSelectedItemIndex())];
}

void SheetPanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void SheetPanel::updateState()
{
    auto f = drop.getFile();
    const bool ok = drop.accepts (f);
    process.setEnabled (ok);
    auto others = ok ? songMidis (f) : juce::Array<juce::File>();
    juce::StringArray names;
    for (auto& o : others)
        names.add (o.getFileNameWithoutExtension().fromLastOccurrenceOf (" - ", false, false));
    band.setEnabled (! others.isEmpty());
    bandHint.setText (others.isEmpty() ? (ok ? tr ("No other part of this song in the folder") : juce::String())
                                       : "+ " + names.joinIntoString (", "),
                      juce::dontSendNotification);
}

void SheetPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("MIDI → Sheet music"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Generates MusicXML sheet music (MuseScore, Finale, Sibelius, Dorico): bars, key, a staff for each instrument and readable rhythm."),
                r.removeFromTop (20), juce::Justification::centredLeft);
}

void SheetPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (96));
    r.removeFromTop (10);
    picker.setBounds (r.removeFromTop (30));
    r.removeFromTop (12);

    constexpr int captionW = 100;
    auto row = [&] (juce::Label& label, juce::Component& c, int w)
    {
        auto line = r.removeFromTop (32);
        label.setBounds (line.removeFromLeft (captionW));
        c.setBounds (line.removeFromLeft (juce::jmin (w, line.getWidth())));
        r.removeFromTop (8);
    };
    row (titleLabel, title, 380);
    row (instrumentLabel, instrument, 300);
    row (rhythmLabel, rhythm, 380);
    row (meterLabel, meter, 220);

    auto bandRow = r.removeFromTop (26).withTrimmedLeft (captionW);
    band.setBounds (bandRow.removeFromLeft (juce::jmin (430, bandRow.getWidth())));
    bandHint.setBounds (bandRow);
    r.removeFromTop (10);
    process.setBounds (r.removeFromTop (34).withTrimmedLeft (captionW).withWidth (190));
}

} // namespace sonidus
