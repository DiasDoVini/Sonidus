#include "DrumsPanel.h"
#include "I18n.h"

namespace sonidus
{

static void styleCaption (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, Colours::textDim);
    l.setFont (juce::FontOptions (13.0f));
}

DrumsPanel::DrumsPanel (juce::var& s, HistoryStore& history, std::function<double()> bpmFn)
    : settings (s), hostBpm (std::move (bpmFn)),
      picker (history, tr ("From history"), [] (const HistoryStore& h)
      {
          // Every Drums stem the separation produced, newest first.
          std::vector<HistoryPicker::Item> items;
          for (auto& [entry, output] : h.findOutputs ("Drums"))
              items.push_back ({ entry->title + "  ·  "_u + juce::Time ((juce::int64) (entry->finished * 1000.0)).formatted ("%d/%m %H:%M"),
                                 output->file });
          return items;
      })
{
    picker.onPick = [this] (const juce::File& f)
    {
        drop.setFile (f);
        save ("lastDrumsFile", f.getFullPathName());
        source.setSelectedId (1); // it's already an isolated drum track
        updateState();
    };
    addAndMakeVisible (picker);

    addAndMakeVisible (drop);
    drop.onFileChosen = [this] (const juce::File& f)
    {
        save ("lastDrumsFile", f.getFullPathName());
        updateState();
    };
    juce::File last (settings.getProperty ("lastDrumsFile", "").toString());
    if (DropZone::isAudioFile (last))
        drop.setFile (last);

    styleCaption (sourceLabel, tr ("Input"));
    addAndMakeVisible (sourceLabel);
    source.addItem (tr ("Isolated drum track"), 1);
    source.addItem (tr ("Full song (isolates the drums first)"), 2);
    source.setSelectedId (settings.getProperty ("drumsSource", "drums").toString() == "mix" ? 2 : 1,
                          juce::dontSendNotification);
    source.onChange = [this] { save ("drumsSource", source.getSelectedId() == 2 ? "mix" : "drums"); };
    addAndMakeVisible (source);

    styleCaption (sensLabel, tr ("Sensitivity"));
    addAndMakeVisible (sensLabel);
    sensitivity.setRange (0.0, 1.0, 0.01);
    sensitivity.setValue ((double) settings.getProperty ("drumsSensitivity", 0.5), juce::dontSendNotification);
    sensitivity.onValueChange = [this]
    {
        save ("drumsSensitivity", sensitivity.getValue());
        updateState();
    };
    sensitivity.setTooltip (tr ("Higher catches ghost notes and light hits; lower ignores bleed between pieces."));
    addAndMakeVisible (sensitivity);
    styleCaption (sensValue, {});
    addAndMakeVisible (sensValue);

    styleCaption (bpmLabel, tr ("Tempo"));
    addAndMakeVisible (bpmLabel);
    useHostBpm.setToggleState ((bool) settings.getProperty ("drumsUseHostBpm", true), juce::dontSendNotification);
    useHostBpm.onClick = [this] { save ("drumsUseHostBpm", useHostBpm.getToggleState()); };
    addAndMakeVisible (useHostBpm);

    exportPieces.setToggleState ((bool) settings.getProperty ("drumsExportPieces", true), juce::dontSendNotification);
    exportPieces.onClick = [this] { save ("drumsExportPieces", exportPieces.getToggleState()); };
    addAndMakeVisible (exportPieces);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        if (! onProcess || ! DropZone::isAudioFile (drop.getFile()))
            return;
        auto* opts = new juce::DynamicObject();
        opts->setProperty ("source", source.getSelectedId() == 2 ? "mix" : "drums");
        opts->setProperty ("sensitivity", sensitivity.getValue());
        opts->setProperty ("export_pieces", exportPieces.getToggleState());
        auto bpm = hostBpm();
        opts->setProperty ("bpm", useHostBpm.getToggleState() && bpm > 0 ? bpm : 0.0);
        onProcess (drop.getFile(), juce::var (opts));
    };
    addAndMakeVisible (process);

    updateState();
    startTimerHz (2); // host tempo can change while the window is open
}

void DrumsPanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void DrumsPanel::timerCallback()
{
    updateState();
}

void DrumsPanel::updateState()
{
    auto bpm = hostBpm();
    auto text = bpm > 0 ? tr ("Use the project BPM (") + juce::String (bpm, 1) + ")"
                        : tr ("Use the project BPM (unavailable — it will be detected)");
    if (useHostBpm.getButtonText() != text)
        useHostBpm.setButtonText (text);

    auto v = sensitivity.getValue();
    sensValue.setText (v < 0.34 ? tr ("Conservative") : v < 0.67 ? tr ("Balanced") : tr ("Sensitive"), juce::dontSendNotification);
    process.setEnabled (DropZone::isAudioFile (drop.getFile()));
}

void DrumsPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("Drums → MIDI"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Splits kick, snare, toms, hi-hat, ride and crash and transcribes each hit with velocity (GM map)."),
                r.removeFromTop (20), juce::Justification::centredLeft);
}

void DrumsPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (96));
    r.removeFromTop (10);
    picker.setBounds (r.removeFromTop (30));
    r.removeFromTop (12);

    constexpr int captionW = 100;
    auto row1 = r.removeFromTop (32);
    sourceLabel.setBounds (row1.removeFromLeft (captionW));
    source.setBounds (row1.removeFromLeft (juce::jmin (300, row1.getWidth())));
    r.removeFromTop (8);

    auto row2 = r.removeFromTop (28);
    sensLabel.setBounds (row2.removeFromLeft (captionW));
    sensitivity.setBounds (row2.removeFromLeft (juce::jmin (220, row2.getWidth())));
    row2.removeFromLeft (10);
    sensValue.setBounds (row2.removeFromLeft (120));
    r.removeFromTop (6);

    auto row3 = r.removeFromTop (26);
    bpmLabel.setBounds (row3.removeFromLeft (captionW));
    useHostBpm.setBounds (row3);
    auto row4 = r.removeFromTop (26).withTrimmedLeft (captionW);
    exportPieces.setBounds (row4);

    r.removeFromTop (8);
    process.setBounds (r.removeFromTop (34).withTrimmedLeft (captionW).withWidth (190));
}

} // namespace sonidus
