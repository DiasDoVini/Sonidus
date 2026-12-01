#include "EnhancePanel.h"

namespace sonidus
{

EnhancePanel::EnhancePanel (juce::var& s, HistoryStore& history)
    : settings (s),
      picker (history, "Do histórico"_u, [] (const HistoryStore& h)
      {
          // Every audio file in the library, newest first.
          std::vector<HistoryPicker::Item> items;
          for (auto* e : h.getEntries())
              for (auto& o : e->outputs)
                  if (o.kind == "audio" && o.file.existsAsFile())
                      items.push_back ({ e->title + "  ·  " + o.name + "  ·  "_u
                                             + juce::Time ((juce::int64) (e->finished * 1000.0)).formatted ("%d/%m %H:%M"),
                                         o.file });
          return items;
      })
{
    picker.onPick = [this] (const juce::File& f)
    {
        drop.setFile (f);
        save ("lastEnhanceFile", f.getFullPathName());
        updateState();
    };
    addAndMakeVisible (picker);

    drop.onFileChosen = [this] (const juce::File& f)
    {
        save ("lastEnhanceFile", f.getFullPathName());
        updateState();
    };
    addAndMakeVisible (drop);
    juce::File last (settings.getProperty ("lastEnhanceFile", "").toString());
    if (DropZone::isAudioFile (last))
        drop.setFile (last);

    struct Opt { juce::ToggleButton* b; const char* key; bool def; const char* tip; };
    for (auto o : { Opt { &denoise, "enhanceDenoise", true, "Remove ruído de fundo. Em vozes usa IA (DeepFilterNet, baixada na "
                                                            "primeira vez, 8 MB); nos instrumentos, redução espectral de ruído "
                                                            "constante. Escolha o método abaixo." },
                    Opt { &dereverb, "enhanceDereverb", false, "Atenua a cauda de reverberação e os ecos (processamento espectral)." },
                    Opt { &debleed, "enhanceDebleed", false, "Abaixa o que fica muito abaixo do instrumento principal: "
                                                            "sobras de outros instrumentos deixadas pela separação." },
                    Opt { &declick, "enhanceDeclick", false, "Detecta estalos curtos (vinil, cortes, erros de edição) e reconstrói o trecho." },
                    Opt { &normalize, "enhanceNormalize", false, "Ajusta o volume para o loudness escolhido (ITU-R BS.1770), "
                                                                "sem passar de -1 dBFS. Num stem, muda o equilíbrio com os outros." } })
    {
        o.b->setToggleState ((bool) settings.getProperty (o.key, o.def), juce::dontSendNotification);
        o.b->setTooltip (juce::String::fromUTF8 (o.tip));
        auto key = juce::Identifier (o.key);
        auto* b = o.b;
        o.b->onClick = [this, key, b]
        {
            save (key, b->getToggleState());
            updateState();
        };
        addAndMakeVisible (o.b);
    }

    strengthLabel.setText ("Intensidade", juce::dontSendNotification);
    targetLabel.setText ("Alvo", juce::dontSendNotification);
    engineLabel.setText ("Método"_u, juce::dontSendNotification);
    for (auto* l : { &strengthLabel, &targetLabel, &engineLabel })
    {
        l->setColour (juce::Label::textColourId, Colours::textDim);
        l->setFont (juce::FontOptions (13.0f));
        addAndMakeVisible (l);
    }
    strength.addItem ("Suave", 1);
    strength.addItem ("Média"_u, 2);
    strength.addItem ("Forte", 3);
    strength.setSelectedId ((int) settings.getProperty ("enhanceStrength", 2), juce::dontSendNotification);
    strength.onChange = [this] { save ("enhanceStrength", strength.getSelectedId()); };
    strength.setTooltip ("Quanto cada tratamento remove. Forte limpa mais, mas pode deixar artefatos."_u);
    addAndMakeVisible (strength);

    denoiseEngine.addItem ("Automático: IA em vozes, espectral nos instrumentos"_u, 1);
    denoiseEngine.addItem ("IA (DeepFilterNet), feita para voz"_u, 2);
    denoiseEngine.addItem ("Espectral, qualquer instrumento (só ruído constante)"_u, 3);
    denoiseEngine.setSelectedId ((int) settings.getProperty ("enhanceDenoiseEngine", 1), juce::dontSendNotification);
    denoiseEngine.onChange = [this] { save ("enhanceDenoiseEngine", denoiseEngine.getSelectedId()); };
    denoiseEngine.setTooltip ("A IA limpa muito mais (inclusive ruído que varia, como plateia ou ventilador), mas "
                              "também abaixa respirações e caudas e muda um pouco o timbre; em bateria, baixo ou "
                              "teclado ela apagaria o instrumento. O espectral é mais transparente, mas só tira "
                              "ruído constante. Sem internet, a IA cai para o espectral."_u);
    addAndMakeVisible (denoiseEngine);

    target.addItem ("-14 LUFS (streaming)", 14);
    target.addItem ("-16 LUFS (playback / VS)", 16);
    target.addItem ("-18 LUFS (stem com folga)", 18);
    target.addItem ("-23 LUFS (broadcast EBU R128)", 23);
    target.setSelectedId ((int) settings.getProperty ("enhanceTarget", 16), juce::dontSendNotification);
    target.onChange = [this] { save ("enhanceTarget", target.getSelectedId()); };
    addAndMakeVisible (target);

    note.setColour (juce::Label::textColourId, Colours::textDim);
    note.setFont (juce::FontOptions (12.5f));
    note.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (note);

    process.setColour (juce::TextButton::buttonColourId, Colours::accent);
    process.onClick = [this]
    {
        if (! onProcess || ! DropZone::isAudioFile (drop.getFile()))
            return;
        auto* opts = new juce::DynamicObject();
        opts->setProperty ("denoise", denoise.getToggleState());
        opts->setProperty ("denoise_engine", denoiseEngine.getSelectedId() == 2 ? "ai" : denoiseEngine.getSelectedId() == 3 ? "dsp" : "auto");
        opts->setProperty ("dereverb", dereverb.getToggleState());
        opts->setProperty ("debleed", debleed.getToggleState());
        opts->setProperty ("declick", declick.getToggleState());
        opts->setProperty ("normalize", normalize.getToggleState());
        opts->setProperty ("target_lufs", -(double) target.getSelectedId());
        opts->setProperty ("strength", strength.getSelectedId() == 1 ? 0.35 : strength.getSelectedId() == 3 ? 1.0 : 0.65);
        onProcess (drop.getFile(), juce::var (opts));
    };
    addAndMakeVisible (process);

    updateState();
}

void EnhancePanel::save (const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty (key, value);
}

void EnhancePanel::updateState()
{
    const bool any = denoise.getToggleState() || dereverb.getToggleState() || debleed.getToggleState()
                  || declick.getToggleState() || normalize.getToggleState();
    target.setEnabled (normalize.getToggleState());
    denoiseEngine.setEnabled (denoise.getToggleState());
    process.setEnabled (any && DropZone::isAudioFile (drop.getFile()));
    note.setText (any ? "O resultado é um arquivo novo ao lado do original. Vindo da Biblioteca, ele aparece no Estúdio como "
                        "pista derivada da música, pronto para \"+ Live\"."_u
                      : "Escolha pelo menos um tratamento."_u,
                  juce::dontSendNotification);
}

void EnhancePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText ("Tratamento de áudio"_u, r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText ("Limpa um stem ou uma gravação: ruído, reverb da sala, vazamento, cliques e volume. "
                "Para EQ, compressor e reverb use o botão FX das pistas no Estúdio."_u,
                r.removeFromTop (20), juce::Justification::centredLeft, true);
}

void EnhancePanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    drop.setBounds (r.removeFromTop (86));
    r.removeFromTop (10);
    picker.setBounds (r.removeFromTop (30));
    r.removeFromTop (12);

    constexpr int captionW = 100;
    denoise.setBounds (r.removeFromTop (26).withTrimmedLeft (captionW));
    {
        auto er = r.removeFromTop (30).withTrimmedLeft (captionW + 26);
        engineLabel.setBounds (er.removeFromLeft (60));
        denoiseEngine.setBounds (er.removeFromLeft (juce::jmin (400, er.getWidth())).reduced (0, 2));
        r.removeFromTop (2);
    }
    for (auto* b : { &dereverb, &debleed, &declick })
        b->setBounds (r.removeFromTop (26).withTrimmedLeft (captionW));
    auto row = r.removeFromTop (30).withTrimmedLeft (captionW);
    normalize.setBounds (row.removeFromLeft (200));
    targetLabel.setBounds (row.removeFromLeft (40));
    target.setBounds (row.removeFromLeft (juce::jmin (260, row.getWidth())).reduced (0, 2));
    r.removeFromTop (8);

    auto row2 = r.removeFromTop (30);
    strengthLabel.setBounds (row2.removeFromLeft (captionW));
    strength.setBounds (row2.removeFromLeft (160).reduced (0, 1));
    r.removeFromTop (10);

    auto row3 = r.removeFromTop (34);
    process.setBounds (row3.removeFromLeft (captionW + 160).withTrimmedLeft (captionW));
    row3.removeFromLeft (16);
    note.setBounds (row3.withHeight (40));
}

} // namespace sonidus
