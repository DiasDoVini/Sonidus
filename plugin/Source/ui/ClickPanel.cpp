#include "ClickPanel.h"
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
      picker (h, "Da biblioteca", [] (const HistoryStore& hs) { return librarySongs (hs); })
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

    styleCaption (countLabel, "Contagem");
    countIn.addItem ("Sem contagem", 1);
    countIn.addItem ("1 compasso", 2);
    countIn.addItem ("2 compassos", 3);
    countIn.setSelectedId ((int) settings.getProperty ("clickCountIn", 1) + 1, juce::dontSendNotification);
    countIn.onChange = [this] { save ("clickCountIn", countIn.getSelectedId() - 1); updateState(); };
    countIn.setTooltip ("Compassos de click antes da música começar. Se não houver espaço antes do primeiro tempo, "
                        "o Exportar VS adiciona o silêncio necessário."_u);
    speakCount.setToggleState ((bool) settings.getProperty ("clickSpeakCount", true), juce::dontSendNotification);
    speakCount.onClick = [this] { save ("clickSpeakCount", speakCount.getToggleState()); };

    styleCaption (clickLabel, "Click");
    accent.setToggleState ((bool) settings.getProperty ("clickAccent", true), juce::dontSendNotification);
    accent.onClick = [this] { save ("clickAccent", accent.getToggleState()); };
    subdivide.setToggleState ((bool) settings.getProperty ("clickSubdivide", false), juce::dontSendNotification);
    subdivide.onClick = [this] { save ("clickSubdivide", subdivide.getToggleState()); };
    subdivide.setTooltip ("Um click mais baixo no meio de cada tempo: ajuda em músicas lentas"_u);

    styleCaption (pulseLabel, "Pulso");
    pulse.addItem ("Como detectado", 1);
    pulse.addItem ("Metade (balada contada em dobro)", 2);
    pulse.addItem ("Dobro (contado na metade)", 3);
    auto scale = (double) settings.getProperty ("clickTempoScale", 1.0);
    pulse.setSelectedId (scale < 0.75 ? 2 : scale > 1.5 ? 3 : 1, juce::dontSendNotification);
    pulse.onChange = [this] { save ("clickTempoScale", pulse.getSelectedId() == 2 ? 0.5 : pulse.getSelectedId() == 3 ? 2.0 : 1.0); };
    pulse.setTooltip ("Se o click sair no dobro (ou na metade) do andamento que a banda sente, ajuste aqui e gere de novo"_u);

    styleCaption (voiceLabel, "Voz guia");
    voice.addItem ("Maria (voz do Windows)", 1);
    voice.addItem ("Daniel (voz do Windows)", 2);
    voice.setSelectedId (settings.getProperty ("clickVoice", "maria").toString() == "daniel" ? 2 : 1, juce::dontSendNotification);
    voice.onChange = [this] { save ("clickVoice", voice.getSelectedId() == 2 ? "daniel" : "maria"); };
    recordingsButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    recordingsButton.setTooltip ("Uma pasta com suas gravações, um arquivo por fala: Intro.wav, Verso.wav, Refrão.wav, "
                                 "1.wav, 2.wav… Cada gravação substitui a voz do Windows naquela fala."_u);
    recordingsButton.onClick = [this] { chooseRecordings(); };
    clearRecordings.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    clearRecordings.setTooltip ("Usar só a voz do Windows"_u);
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
    chooser = std::make_unique<juce::FileChooser> ("Pasta com as gravações da guia"_u,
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
    recordingsInfo.setText (hasRec ? rec.getFileName() + " (substitui a voz quando tiver a fala)"
                                   : juce::String ("Nenhuma: tudo na voz do Windows"),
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
    g.drawText ("Click e guias", r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText ("Click no tempo real da música (com as variações da banda) e uma voz que anuncia cada parte um compasso antes."_u,
                r.removeFromTop (20), juce::Justification::centredLeft, true);

    g.setFont (juce::FontOptions (12.5f));
    g.drawText ("Depois, confira as seções no Estúdio: arraste, renomeie e clique em Renderizar guias."_u,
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
// "Click e guias" in the action registry: tool page, Estúdio (Música), suggestion, and the Estúdio's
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
    a.label = "Click e guias";
    a.description = "Click no tempo real da música e voz guia anunciando as partes"_u;
    a.icon = "metronome";
    a.colour = Colours::warn;
    a.group = "Montar o VS";
    a.order = 120;
    a.pageHeight = ClickPanel::preferredHeight;
    a.setPageFile = [panel] (const juce::File& f) { panel->setFile (f); };
    a.forSong = [] (const ActionContext& c) { return preferredStem (*c.song).existsAsFile(); };
    a.contextLabel = "Gerar click e guias";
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
        h->notify ("Gerando click e guias: as pistas Click e Guia e as seções aparecem aqui quando terminar"_u);
    };
    a.suggest = [] (const ActionContext& c) -> juce::String
    {
        if (preferredStem (*c.song).existsAsFile() && ! c.hasDerived ("click"))
            return "Gerar um click no tempo real da música e uma voz guia que anuncia cada parte?"_u;
        return {};
    };
    a.suggestLabel = "Gerar click e guias";
    registry.add (std::move (a), std::move (page));
});

} // namespace sonidus
