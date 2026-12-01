#include "SeparatePanel.h"

namespace sonidus
{

namespace
{
    struct PresetInfo
    {
        const char* id;
        juce::String label, description;
    };

    // Mirrors engine/sonidus_engine/separation.py PRESETS.
    const std::vector<PresetInfo>& presets()
    {
        static const std::vector<PresetInfo> list {
            { "full6", "Completo (6 stems)"_u, "Voz, bateria, baixo, guitarra, piano e outros  ·  BS-Roformer SW"_u },
            { "full6_bv", "Completo + backing vocals"_u, "6 stems com a voz dividida em voz principal e backing vocals"_u },
            { "fast4", "Rápido (4 stems)"_u, "Voz, bateria, baixo e outros  ·  Demucs v4 fine-tuned"_u },
            { "vocals2", "Voz / Playback"_u, "Só a voz e o instrumental  ·  BS-Roformer"_u },
        };
        return list;
    }
}

std::vector<std::pair<juce::String, juce::String>> SeparatePanel::presetChoices()
{
    std::vector<std::pair<juce::String, juce::String>> list;
    for (auto& p : presets())
        list.emplace_back (p.id, p.label);
    return list;
}

SeparatePanel::SeparatePanel (juce::var& s, HistoryStore& history)
    : settings (s),
      picker (history, "Recentes", [] (const HistoryStore& h)
      {
          // Songs already separated (to try another model) - each original file once.
          std::vector<HistoryPicker::Item> items;
          juce::StringArray seen;
          for (auto* e : h.getEntries())
          {
              juce::File src (e->source);
              if (e->type != "separate" || e->source.isEmpty() || ! src.existsAsFile() || seen.contains (src.getFullPathName()))
                  continue;
              seen.add (src.getFullPathName());
              items.push_back ({ src.getFileName(), src });
          }
          return items;
      })
{
    picker.onPick = [this] (const juce::File& f)
    {
        drop.setFile (f);
        settings.getDynamicObject()->setProperty ("lastSeparateFile", f.getFullPathName());
        updateState();
    };
    addAndMakeVisible (picker);

    addAndMakeVisible (drop);
    drop.onMultipleFiles = [this] (const juce::Array<juce::File>& files) { if (onManyFiles) onManyFiles (files); };
    many.setTooltip ("Abre a fila: várias músicas (ou uma pasta) de uma vez, com MIDI e outras etapas em seguida"_u);
    many.getProperties().set ("variant", "ghost");
    many.getProperties().set ("icon", "queue");
    many.onClick = [this] { if (onManyFiles) onManyFiles ({}); };
    addAndMakeVisible (many);
    drop.onFileChosen = [this] (const juce::File& f)
    {
        settings.getDynamicObject()->setProperty ("lastSeparateFile", f.getFullPathName());
        updateState();
    };
    juce::File last (settings.getProperty ("lastSeparateFile", "").toString());
    if (DropZone::isAudioFile (last))
        drop.setFile (last);

    presetLabel.setText ("Modelo", juce::dontSendNotification);
    presetLabel.setColour (juce::Label::textColourId, Colours::textDim);
    presetLabel.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (presetLabel);

    for (int i = 0; i < (int) presets().size(); ++i)
        preset.addItem (presets()[(size_t) i].label, i + 1);
    auto savedId = settings.getProperty ("separatePreset", "full6").toString();
    preset.setSelectedItemIndex (0, juce::dontSendNotification);
    for (int i = 0; i < (int) presets().size(); ++i)
        if (savedId == presets()[(size_t) i].id)
            preset.setSelectedItemIndex (i, juce::dontSendNotification);
    preset.onChange = [this]
    {
        settings.getDynamicObject()->setProperty ("separatePreset", presets()[(size_t) preset.getSelectedItemIndex()].id);
        updateState();
    };
    addAndMakeVisible (preset);

    presetDescription.setColour (juce::Label::textColourId, Colours::textDim);
    presetDescription.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (presetDescription);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        if (! onProcess || ! DropZone::isAudioFile (drop.getFile()))
            return;
        auto* opts = new juce::DynamicObject();
        opts->setProperty ("preset", presets()[(size_t) preset.getSelectedItemIndex()].id);
        onProcess (drop.getFile(), juce::var (opts));
    };
    addAndMakeVisible (process);

    updateState();
}

void SeparatePanel::updateState()
{
    auto idx = juce::jlimit (0, (int) presets().size() - 1, preset.getSelectedItemIndex());
    presetDescription.setText (presets()[(size_t) idx].description, juce::dontSendNotification);
    process.setEnabled (DropZone::isAudioFile (drop.getFile()));
}

void SeparatePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText ("Separar instrumentos", r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText ("Gera uma faixa por instrumento, alinhadas sample a sample com a original — pronto para montar o VS."_u,
                r.removeFromTop (20), juce::Justification::centredLeft);
}

void SeparatePanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (96));
    r.removeFromTop (10);
    picker.setBounds (r.removeFromTop (30));
    r.removeFromTop (12);

    auto row = r.removeFromTop (34);
    presetLabel.setBounds (row.removeFromLeft (60));
    process.setBounds (row.removeFromRight (170));
    row.removeFromRight (8);
    many.setBounds (row.removeFromRight (130));
    row.removeFromRight (12);
    preset.setBounds (row.removeFromLeft (juce::jmin (280, row.getWidth())));
    r.removeFromTop (4);
    presetDescription.setBounds (r.removeFromTop (20).withTrimmedLeft (60));
}

} // namespace sonidus
