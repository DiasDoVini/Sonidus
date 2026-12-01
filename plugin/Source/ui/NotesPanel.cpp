#include "NotesPanel.h"

namespace sonidus
{

static void styleCaption (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, Colours::textDim);
    l.setFont (juce::FontOptions (13.0f));
}

juce::var NotesPanel::optionsFor (const juce::var& s, const juce::String& inst, double bpm)
{
    auto* opts = new juce::DynamicObject();
    opts->setProperty ("instrument", inst);
    opts->setProperty ("model", s.getProperty ("notesModel", "piano"));
    opts->setProperty ("source", "stem");
    opts->setProperty ("sensitivity", s.getProperty ("notesSensitivity", 0.5));
    opts->setProperty ("pedal", s.getProperty ("notesPedal", true));
    opts->setProperty ("bpm", (bool) s.getProperty ("notesUseHostBpm", true) && bpm > 0 ? bpm : 0.0);
    return juce::var (opts);
}

NotesPanel::NotesPanel (juce::var& s, HistoryStore& history, std::function<double()> bpmFn)
    : settings (s), hostBpm (std::move (bpmFn)),
      picker (history, "Do histórico"_u, [this] (const HistoryStore& h)
      {
          // Stems of this instrument from earlier separations, newest first. Synth / organ parts often land in "Other".
          // Reads the saved choice, not the combo: the picker is built (and lists once) before the combo exists.
          juce::StringArray names;
          if (settings.getProperty ("notesInstrument", "keys").toString() == "bass")
              names.add ("Bass");
          else
              names.addArray ({ "Piano", "Other" });
          std::vector<HistoryPicker::Item> items;
          for (auto& name : names)
              for (auto& [entry, output] : h.findOutputs (name))
                  items.push_back ({ entry->title + "  ·  "_u + name + "  ·  "_u
                                         + juce::Time ((juce::int64) (entry->finished * 1000.0)).formatted ("%d/%m %H:%M"),
                                     output->file });
          return items;
      })
{
    styleCaption (instrumentLabel, "Instrumento");
    addAndMakeVisible (instrumentLabel);
    instrument.addItem ("Teclado / piano", 1);
    instrument.addItem ("Baixo", 2);
    instrument.setSelectedId (settings.getProperty ("notesInstrument", "keys").toString() == "bass" ? 2 : 1,
                              juce::dontSendNotification);
    instrument.onChange = [this]
    {
        save ("notesInstrument", isBass() ? "bass" : "keys");
        picker.refresh();
        updateState();
    };
    addAndMakeVisible (instrument);

    picker.onPick = [this] (const juce::File& f)
    {
        drop.setFile (f);
        save ("lastNotesFile", f.getFullPathName());
        source.setSelectedId (1); // it's already an isolated stem
        updateState();
    };
    picker.refresh(); // the list depends on the instrument chosen above
    addAndMakeVisible (picker);

    addAndMakeVisible (drop);
    drop.onFileChosen = [this] (const juce::File& f)
    {
        save ("lastNotesFile", f.getFullPathName());
        updateState();
    };
    juce::File last (settings.getProperty ("lastNotesFile", "").toString());
    if (DropZone::isAudioFile (last))
        drop.setFile (last);

    styleCaption (modelLabel, "Modelo");
    addAndMakeVisible (modelLabel);
    model.addItem ("Piano acústico (Transkun)"_u, 1);
    model.addItem ("Elétrico, synth, órgão (genérico)"_u, 2);
    model.setSelectedId (settings.getProperty ("notesModel", "piano").toString() == "generic" ? 2 : 1,
                         juce::dontSendNotification);
    model.onChange = [this]
    {
        save ("notesModel", model.getSelectedId() == 2 ? "generic" : "piano");
        updateState();
    };
    model.setTooltip ("Transkun é especializado em piano acústico (com velocity e pedal). Para Rhodes, Wurlitzer, synth, "
                      "órgão ou pads, o genérico costuma pegar muito mais notas."_u);
    addAndMakeVisible (model);
    styleCaption (modelHint, {});
    addAndMakeVisible (modelHint);

    styleCaption (sourceLabel, "Entrada"_u);
    addAndMakeVisible (sourceLabel);
    source.addItem ("Faixa isolada (stem)", 1);
    source.addItem ("Música completa (isola o instrumento antes)"_u, 2);
    source.setSelectedId (settings.getProperty ("notesSource", "stem").toString() == "mix" ? 2 : 1, juce::dontSendNotification);
    source.onChange = [this] { save ("notesSource", source.getSelectedId() == 2 ? "mix" : "stem"); };
    addAndMakeVisible (source);

    styleCaption (sensLabel, "Sensibilidade"_u);
    addAndMakeVisible (sensLabel);
    sensitivity.setRange (0.0, 1.0, 0.01);
    sensitivity.setValue ((double) settings.getProperty ("notesSensitivity", 0.5), juce::dontSendNotification);
    sensitivity.onValueChange = [this]
    {
        save ("notesSensitivity", sensitivity.getValue());
        updateState();
    };
    sensitivity.setTooltip ("Mais alto pega notas suaves e rápidas; mais baixo ignora vazamento de outros instrumentos."_u);
    addAndMakeVisible (sensitivity);
    styleCaption (sensValue, {});
    addAndMakeVisible (sensValue);

    styleCaption (bpmLabel, "Tempo"_u);
    addAndMakeVisible (bpmLabel);
    useHostBpm.setToggleState ((bool) settings.getProperty ("notesUseHostBpm", true), juce::dontSendNotification);
    useHostBpm.onClick = [this] { save ("notesUseHostBpm", useHostBpm.getToggleState()); };
    addAndMakeVisible (useHostBpm);

    pedal.setToggleState ((bool) settings.getProperty ("notesPedal", true), juce::dontSendNotification);
    pedal.onClick = [this] { save ("notesPedal", pedal.getToggleState()); };
    pedal.setTooltip ("Grava o pedal como CC64 no arquivo. No \"+ Live\" ele vira duração das notas."_u);
    addAndMakeVisible (pedal);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        if (! onProcess || ! DropZone::isAudioFile (drop.getFile()))
            return;
        auto opts = optionsFor (settings, isBass() ? "bass" : "keys", hostBpm());
        if (auto* o = opts.getDynamicObject())
            o->setProperty ("source", source.getSelectedId() == 2 ? "mix" : "stem");
        onProcess (drop.getFile(), opts);
    };
    addAndMakeVisible (process);

    updateState();
    startTimerHz (2); // host tempo can change while the window is open
}

void NotesPanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void NotesPanel::timerCallback()
{
    updateState();
}

void NotesPanel::updateState()
{
    auto bpm = hostBpm();
    auto text = bpm > 0 ? "Usar o BPM do projeto ("_u + juce::String (bpm, 1) + ")"
                        : "Usar o BPM do projeto (indisponível — será detectado)"_u;
    if (useHostBpm.getButtonText() != text)
        useHostBpm.setButtonText (text);

    const bool bass = isBass();
    const bool piano = ! bass && model.getSelectedId() == 1;
    model.setVisible (! bass);
    modelHint.setText (bass ? "Genérico, uma nota por vez (linha de baixo)"_u : juce::String(), juce::dontSendNotification);
    modelHint.setVisible (bass);
    pedal.setVisible (piano);

    auto v = sensitivity.getValue();
    sensValue.setText (v < 0.34 ? "Conservadora"_u : v < 0.67 ? "Equilibrada"_u : "Sensível"_u, juce::dontSendNotification);
    process.setEnabled (DropZone::isAudioFile (drop.getFile()));
}

void NotesPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText ("Teclado & Baixo → MIDI"_u, r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText ("Transcreve as notas com duração e velocity, no tempo do projeto, prontas para um instrumento no Live."_u,
                r.removeFromTop (20), juce::Justification::centredLeft);
}

void NotesPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (96));
    r.removeFromTop (10);

    constexpr int captionW = 100;
    auto rowInst = r.removeFromTop (32);
    instrumentLabel.setBounds (rowInst.removeFromLeft (captionW));
    instrument.setBounds (rowInst.removeFromLeft (juce::jmin (300, rowInst.getWidth())));
    r.removeFromTop (8);

    picker.setBounds (r.removeFromTop (30));
    r.removeFromTop (12);

    auto rowModel = r.removeFromTop (32);
    modelLabel.setBounds (rowModel.removeFromLeft (captionW));
    auto modelArea = rowModel.removeFromLeft (juce::jmin (300, rowModel.getWidth()));
    model.setBounds (modelArea);
    modelHint.setBounds (modelArea);
    r.removeFromTop (8);

    auto rowSource = r.removeFromTop (32);
    sourceLabel.setBounds (rowSource.removeFromLeft (captionW));
    source.setBounds (rowSource.removeFromLeft (juce::jmin (300, rowSource.getWidth())));
    r.removeFromTop (8);

    auto rowSens = r.removeFromTop (28);
    sensLabel.setBounds (rowSens.removeFromLeft (captionW));
    sensitivity.setBounds (rowSens.removeFromLeft (juce::jmin (220, rowSens.getWidth())));
    rowSens.removeFromLeft (10);
    sensValue.setBounds (rowSens.removeFromLeft (120));
    r.removeFromTop (6);

    auto rowBpm = r.removeFromTop (26);
    bpmLabel.setBounds (rowBpm.removeFromLeft (captionW));
    useHostBpm.setBounds (rowBpm);
    pedal.setBounds (r.removeFromTop (26).withTrimmedLeft (captionW));

    r.removeFromTop (8);
    process.setBounds (r.removeFromTop (34).withTrimmedLeft (captionW).withWidth (190));
}

} // namespace sonidus
