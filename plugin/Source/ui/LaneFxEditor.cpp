#include "LaneFxEditor.h"

namespace sonidus
{

struct LaneFxEditor::Param
{
    juce::Label label;
    juce::Slider slider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft }; // value drawn over the bar
    std::function<float& (FxSettings&)> field;
};

struct LaneFxEditor::Section
{
    juce::ToggleButton toggle;
    juce::Label title;
    std::function<bool& (FxSettings&)> enabled; // empty: always on (no toggle)
    std::vector<Param*> params;
    juce::Rectangle<int> area;

    int height() const { return 26 + 25 * (int) params.size() + 6; }
};

class LaneFxEditor::Renderer : public juce::Thread
{
public:
    Renderer (juce::File in, juce::File out, FxSettings s)
        : juce::Thread ("Sonidus FX render"), input (std::move (in)), output (std::move (out)), settings (std::move (s)) {}

    ~Renderer() override { stopThread (10000); }

    void run() override
    {
        ok = renderFxToFile (input, output, settings, [this] (float p)
        {
            progress = p;
            return ! threadShouldExit();
        }, error);
        finished = true;
    }

    juce::File input, output;
    FxSettings settings;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finished { false };
    bool ok = false;
    juce::String error;
};

//==============================================================================
LaneFxEditor::LaneFxEditor (LaneFxStore& s, juce::File f, juce::String name)
    : store (s), stem (std::move (f)), laneName (std::move (name))
{
    settings = store.get (stem);

    auto& presets = FxSettings::presets();
    for (int i = 0; i < (int) presets.size(); ++i)
        preset.addItem (presets[(size_t) i].first, i + 1);
    preset.setTooltip ("Pontos de partida para stems de VS; ajuste à vontade depois"_u);
    preset.onChange = [this]
    {
        auto idx = preset.getSelectedItemIndex();
        auto& list = FxSettings::presets();
        if (! juce::isPositiveAndBelow (idx, (int) list.size()))
            return;
        const bool keepBypass = settings.bypass;
        settings = list[(size_t) idx].second;
        settings.bypass = keepBypass;
        changed (true);
    };
    addAndMakeVisible (preset);

    bypass.setTooltip ("Liga/desliga a cadeia inteira para comparar antes e depois"_u);
    bypass.onClick = [this]
    {
        settings.bypass = bypass.getToggleState();
        changed();
    };
    addAndMakeVisible (bypass);

    matchLoudness.setTooltip ("Compensa o ganho para a pista tratada ter o mesmo loudness do original (medido na música "
                              "inteira): o equilíbrio da mix não muda e o A/B fica justo"_u);
    matchLoudness.onClick = [this]
    {
        settings.matchLoudness = matchLoudness.getToggleState();
        changed();
    };
    addAndMakeVisible (matchLoudness);

    closeButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    resetButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    resetButton.setTooltip ("Desliga todos os efeitos desta pista"_u);
    resetButton.onClick = [this]
    {
        settings = FxSettings::presets().front().second;
        changed (true);
    };
    addAndMakeVisible (resetButton);

    renderButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    renderButton.setTooltip ("Grava este stem com os efeitos num arquivo novo, que entra na Biblioteca como pista derivada "
                             "(pronta para \"+ Live\")"_u);
    renderButton.onClick = [this] { startRender(); };
    addAndMakeVisible (renderButton);

    status.setColour (juce::Label::textColourId, Colours::textDim);
    status.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (status);

    // Columns: filters & output | EQ | dynamics | space.
    auto& hpS = addSection ("Passa-altas", [] (FxSettings& x) -> bool& { return x.hpOn; });
    addParam (hpS, "Corte", 20, 1000, 1, " Hz", [] (FxSettings& x) -> float& { return x.hpFreq; }, 120);
    auto& lpS = addSection ("Passa-baixas", [] (FxSettings& x) -> bool& { return x.lpOn; });
    addParam (lpS, "Corte", 1000, 20000, 10, " Hz", [] (FxSettings& x) -> float& { return x.lpFreq; }, 6000);
    auto& satS = addSection ("Saturação"_u, {});
    addParam (satS, "Drive", 0, 1, 0.01, "", [] (FxSettings& x) -> float& { return x.saturation; });
    auto& outS = addSection ("Saída"_u, {});
    addParam (outS, "Largura", 0, 2, 0.01, "x", [] (FxSettings& x) -> float& { return x.width; });
    addParam (outS, "Ganho", -24, 12, 0.1, " dB", [] (FxSettings& x) -> float& { return x.outputDb; });
    auto& limS = addSection ("Limitador"_u, [] (FxSettings& x) -> bool& { return x.limiterOn; });
    addParam (limS, "Teto", -12, 0, 0.1, " dB", [] (FxSettings& x) -> float& { return x.ceilingDb; });

    auto& eqS = addSection ("Equalizador", [] (FxSettings& x) -> bool& { return x.eqOn; });
    addParam (eqS, "Graves", -12, 12, 0.1, " dB", [] (FxSettings& x) -> float& { return x.low.gainDb; });
    addParam (eqS, "  freq.", 30, 400, 1, " Hz", [] (FxSettings& x) -> float& { return x.low.freq; }, 100);
    addParam (eqS, "Méd.-graves"_u, -12, 12, 0.1, " dB", [] (FxSettings& x) -> float& { return x.lowMid.gainDb; });
    addParam (eqS, "  freq.", 150, 1500, 1, " Hz", [] (FxSettings& x) -> float& { return x.lowMid.freq; }, 450);
    addParam (eqS, "Méd.-agudos"_u, -12, 12, 0.1, " dB", [] (FxSettings& x) -> float& { return x.highMid.gainDb; });
    addParam (eqS, "  freq.", 1000, 8000, 10, " Hz", [] (FxSettings& x) -> float& { return x.highMid.freq; }, 3000);
    addParam (eqS, "Agudos", -12, 12, 0.1, " dB", [] (FxSettings& x) -> float& { return x.high.gainDb; });
    addParam (eqS, "  freq.", 3000, 16000, 10, " Hz", [] (FxSettings& x) -> float& { return x.high.freq; }, 8000);

    auto& compS = addSection ("Compressor", [] (FxSettings& x) -> bool& { return x.compOn; });
    addParam (compS, "Limiar", -48, 0, 0.5, " dB", [] (FxSettings& x) -> float& { return x.compThreshold; });
    addParam (compS, "Taxa", 1, 20, 0.1, ":1", [] (FxSettings& x) -> float& { return x.compRatio; }, 4);
    addParam (compS, "Ataque", 0.5, 100, 0.5, " ms", [] (FxSettings& x) -> float& { return x.compAttack; }, 15);
    addParam (compS, "Release", 20, 1000, 1, " ms", [] (FxSettings& x) -> float& { return x.compRelease; }, 150);
    addParam (compS, "Ganho", 0, 18, 0.1, " dB", [] (FxSettings& x) -> float& { return x.compMakeup; });

    auto& delS = addSection ("Delay", [] (FxSettings& x) -> bool& { return x.delayOn; });
    addParam (delS, "Tempo", 20, 2000, 1, " ms", [] (FxSettings& x) -> float& { return x.delayMs; }, 350);
    addParam (delS, "Repetições"_u, 0, 0.9, 0.01, "", [] (FxSettings& x) -> float& { return x.delayFeedback; });
    addParam (delS, "Mix", 0, 1, 0.01, "", [] (FxSettings& x) -> float& { return x.delayMix; });
    auto& revS = addSection ("Reverb", [] (FxSettings& x) -> bool& { return x.reverbOn; });
    addParam (revS, "Tamanho", 0, 1, 0.01, "", [] (FxSettings& x) -> float& { return x.reverbSize; });
    addParam (revS, "Abafado", 0, 1, 0.01, "", [] (FxSettings& x) -> float& { return x.reverbDamping; });
    addParam (revS, "Mix", 0, 1, 0.01, "", [] (FxSettings& x) -> float& { return x.reverbMix; });

    refresh();
    setOpaque (true);
    startTimerHz (4);
}

LaneFxEditor::~LaneFxEditor()
{
    stopTimer();
    if (renderer != nullptr)
    {
        renderer->signalThreadShouldExit();
        renderer.reset(); // joins; a cancelled render deletes its partial file
    }
}

LaneFxEditor::Section& LaneFxEditor::addSection (const juce::String& title, std::function<bool& (FxSettings&)> enabled)
{
    auto* s = sections.add (new Section());
    s->enabled = std::move (enabled);
    if (s->enabled)
    {
        s->toggle.setButtonText (title);
        s->toggle.onClick = [this, s]
        {
            s->enabled (settings) = s->toggle.getToggleState();
            changed();
        };
        addAndMakeVisible (s->toggle);
    }
    else
    {
        s->title.setText (title, juce::dontSendNotification);
        s->title.setFont (juce::FontOptions (13.5f).withStyle ("Bold"));
        s->title.setColour (juce::Label::textColourId, Colours::text);
        addAndMakeVisible (s->title);
    }
    return *s;
}

LaneFxEditor::Param& LaneFxEditor::addParam (Section& section, const juce::String& label, double min, double max, double step,
                                             const juce::String& suffix, std::function<float& (FxSettings&)> field,
                                             double skewCentre)
{
    auto* p = params.add (new Param());
    p->field = std::move (field);
    p->label.setText (label, juce::dontSendNotification);
    p->label.setFont (juce::FontOptions (12.5f));
    p->label.setColour (juce::Label::textColourId, Colours::textDim);
    p->slider.setRange (min, max, step);
    if (skewCentre > 0.0)
        p->slider.setSkewFactorFromMidPoint (skewCentre);
    p->slider.setTextValueSuffix (suffix);
    p->slider.setNumDecimalPlacesToDisplay (step >= 1.0 ? 0 : step >= 0.1 ? 1 : 2);
    p->slider.setColour (juce::Slider::trackColourId, Colours::accentDim.withAlpha (0.85f));
    p->slider.setColour (juce::Slider::backgroundColourId, Colours::panelHi);
    p->slider.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    p->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    p->slider.onValueChange = [this, p]
    {
        p->field (settings) = (float) p->slider.getValue();
        changed();
    };
    addAndMakeVisible (p->label);
    addAndMakeVisible (p->slider);
    section.params.push_back (p);
    return *p;
}

void LaneFxEditor::changed (bool fromPreset)
{
    if (! fromPreset && settings.preset.isNotEmpty() && ! settings.preset.endsWith ("*"))
        settings.preset << " *"; // edited from a preset
    store.set (stem, settings);
    refresh();
}

void LaneFxEditor::refresh()
{
    bypass.setToggleState (settings.bypass, juce::dontSendNotification);
    matchLoudness.setToggleState (settings.matchLoudness, juce::dontSendNotification);
    for (auto* s : sections)
    {
        if (s->enabled)
            s->toggle.setToggleState (s->enabled (settings), juce::dontSendNotification);
        const bool on = ! s->enabled || s->enabled (settings);
        for (auto* p : s->params)
        {
            p->slider.setValue (p->field (settings), juce::dontSendNotification);
            p->slider.setAlpha (on ? 1.0f : 0.45f);
            p->label.setAlpha (on ? 1.0f : 0.45f);
        }
    }

    int found = 0;
    auto& list = FxSettings::presets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].first == settings.preset)
            found = i + 1;
    if (found > 0)
        preset.setSelectedId (found, juce::dontSendNotification);
    else
        preset.setText (settings.preset.isNotEmpty() ? settings.preset : juce::String ("Personalizado"), juce::dontSendNotification);

    const bool rendering = renderer != nullptr;
    FxSettings audible = settings;
    audible.bypass = false;
    renderButton.setEnabled (! rendering && ! audible.isNeutral());
    updateStatus();
    repaint();
}

void LaneFxEditor::updateStatus()
{
    if (renderer != nullptr)
        return;
    FxSettings audible = settings;
    audible.bypass = false;
    juce::String text = settings.bypass ? "Bypass: você está ouvindo o original"_u
                      : audible.isNeutral() ? "Nenhum efeito ligado"_u
                                            : "Ativo: "_u + audible.summary();
    if (! audible.isNeutral() && settings.matchLoudness)
        text << "   ·   " << (store.isMeasuring (stem) ? "medindo volume…"_u
                                                     : "volume compensado: "_u + juce::String (store.getAutoGainDb (stem), 1) + " dB");
    if (status.getText() != text)
        status.setText (text, juce::dontSendNotification);
}

void LaneFxEditor::startRender()
{
    if (renderer != nullptr || ! stem.existsAsFile())
        return;
    auto tmp = stem.getParentDirectory().getNonexistentChildFile (stem.getFileNameWithoutExtension() + " FX.render", ".tmp.wav", false);
    renderer = std::make_unique<Renderer> (stem, tmp, settings);
    renderer->startThread (juce::Thread::Priority::low);
    status.setText ("Renderizando…"_u, juce::dontSendNotification);
    renderButton.setEnabled (false);
}

void LaneFxEditor::timerCallback()
{
    if (renderer == nullptr)
    {
        updateStatus();
        return;
    }
    if (! renderer->finished.load())
    {
        status.setText ("Renderizando… "_u + juce::String (juce::roundToInt (renderer->progress.load() * 100.0f)) + "%",
                        juce::dontSendNotification);
        return;
    }
    auto r = std::move (renderer);
    r->stopThread (1000);
    if (r->ok)
    {
        status.setText ("Pronto — registrando a nova pista na Biblioteca…"_u, juce::dontSendNotification);
        if (onRendered)
            onRendered (stem, r->output, r->settings);
    }
    else
    {
        status.setText ("Falhou: "_u + r->error, juce::dontSendNotification);
        if (onMessage)
            onMessage ("Não consegui renderizar: "_u + r->error, true);
    }
    renderButton.setEnabled (true);
}

void LaneFxEditor::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (Colours::accent.withAlpha (0.7f));
    g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (17.0f).withStyle ("Bold"));
    g.drawText ("Tratamento  ·  "_u + laneName, 18, 10, getWidth() - 200, 26, juce::Justification::centredLeft, true);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Ouça em tempo real no Estúdio; \"Aplicar\" grava um novo arquivo com o mesmo efeito."_u,
                18, 34, getWidth() - 200, 18, juce::Justification::centredLeft, true);

    for (auto* s : sections)
    {
        g.setColour (Colours::panelHi.withAlpha (0.55f));
        g.fillRoundedRectangle (s->area.toFloat(), 6.0f);
    }
    // Empty part of each value bar (the look-and-feel only draws the filled part).
    g.setColour (Colours::background.withAlpha (0.7f));
    for (auto* p : params)
        g.fillRoundedRectangle (p->slider.getBounds().toFloat(), 3.0f);
}

void LaneFxEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    auto top = r.removeFromTop (44);
    closeButton.setBounds (top.removeFromRight (80).withSizeKeepingCentre (80, 28));

    r.removeFromTop (4);
    auto bar = r.removeFromTop (30);
    preset.setBounds (bar.removeFromLeft (230));
    bar.removeFromLeft (14);
    bypass.setBounds (bar.removeFromLeft (180));
    matchLoudness.setBounds (bar.removeFromLeft (210));
    resetButton.setBounds (bar.removeFromRight (70));
    r.removeFromTop (12);

    auto footer = r.removeFromBottom (34);
    renderButton.setBounds (footer.removeFromRight (230));
    footer.removeFromRight (12);
    status.setBounds (footer);
    r.removeFromBottom (10);

    // Four columns; sections stack inside them.
    const int columns[] = { 5, 1, 1, 2 }; // sections per column, in creation order
    const int gap = 10;
    const int colW = (r.getWidth() - gap * 3) / 4;
    int si = 0;
    for (int c = 0; c < 4; ++c)
    {
        auto col = r.removeFromLeft (colW);
        r.removeFromLeft (gap);
        for (int k = 0; k < columns[c] && si < sections.size(); ++k, ++si)
        {
            auto* s = sections[si];
            auto area = col.removeFromTop (s->height());
            col.removeFromTop (6);
            s->area = area;
            auto inner = area.reduced (8, 4);
            auto head = inner.removeFromTop (24);
            (s->enabled ? (juce::Component&) s->toggle : (juce::Component&) s->title).setBounds (head);
            for (auto* p : s->params)
            {
                auto row = inner.removeFromTop (25).reduced (0, 2);
                p->label.setBounds (row.removeFromLeft (78));
                p->slider.setBounds (row);
            }
        }
    }
}

} // namespace sonidus
