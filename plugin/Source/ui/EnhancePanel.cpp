#include "EnhancePanel.h"
#include "I18n.h"

namespace sonidus
{

EnhancePanel::EnhancePanel (juce::var& s, HistoryStore& history)
    : settings (s),
      picker (history, tr ("From history"), [] (const HistoryStore& h)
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

    struct Opt { juce::ToggleButton* b; const char* key; bool def; juce::String tip; };
    for (auto o : { Opt { &denoise, "enhanceDenoise", true, tr ("Removes background noise. On vocals it uses AI (DeepFilterNet, downloaded the first time, 8 MB); on instruments, spectral reduction of constant noise. Pick the method below.") },
                    Opt { &dereverb, "enhanceDereverb", false, tr ("Attenuates the reverb tail and echoes (spectral processing).") },
                    Opt { &debleed, "enhanceDebleed", false, tr ("Lowers what sits far below the main instrument: leftovers of other instruments left by the separation.") },
                    Opt { &declick, "enhanceDeclick", false, tr ("Detects short clicks and pops (vinyl, cuts, edit errors) and rebuilds the section.") },
                    Opt { &normalize, "enhanceNormalize", false, tr ("Adjusts the level to the chosen loudness (ITU-R BS.1770), without exceeding -1 dBFS. On a stem it changes the balance with the others.") } })
    {
        o.b->setToggleState ((bool) settings.getProperty (o.key, o.def), juce::dontSendNotification);
        o.b->setTooltip (o.tip);
        auto key = juce::Identifier (o.key);
        auto* b = o.b;
        o.b->onClick = [this, key, b]
        {
            save (key, b->getToggleState());
            updateState();
        };
        addAndMakeVisible (o.b);
    }

    strengthLabel.setText (tr ("Strength"), juce::dontSendNotification);
    targetLabel.setText (tr ("Target"), juce::dontSendNotification);
    engineLabel.setText (tr ("Method"), juce::dontSendNotification);
    for (auto* l : { &strengthLabel, &targetLabel, &engineLabel })
    {
        l->setColour (juce::Label::textColourId, Colours::textDim);
        l->setFont (juce::FontOptions (13.0f));
        addAndMakeVisible (l);
    }
    strength.addItem (tr ("Soft"), 1);
    strength.addItem (tr ("Medium"), 2);
    strength.addItem (tr ("Strong"), 3);
    strength.setSelectedId ((int) settings.getProperty ("enhanceStrength", 2), juce::dontSendNotification);
    strength.onChange = [this] { save ("enhanceStrength", strength.getSelectedId()); };
    strength.setTooltip (tr ("How much each treatment removes. Strong cleans more but may leave artifacts."));
    addAndMakeVisible (strength);

    denoiseEngine.addItem (tr ("Automatic: AI on vocals, spectral on instruments"), 1);
    denoiseEngine.addItem (tr ("AI (DeepFilterNet), made for voice"), 2);
    denoiseEngine.addItem (tr ("Spectral, any instrument (constant noise only)"), 3);
    denoiseEngine.setSelectedId ((int) settings.getProperty ("enhanceDenoiseEngine", 1), juce::dontSendNotification);
    denoiseEngine.onChange = [this] { save ("enhanceDenoiseEngine", denoiseEngine.getSelectedId()); };
    denoiseEngine.setTooltip (tr ("The AI cleans far more (including varying noise such as crowd or fan), but it also lowers breaths and tails and changes the tone a little; on drums, bass or keys it would erase the instrument. Spectral is more transparent but only removes constant noise. Without internet, the AI falls back to spectral."));
    addAndMakeVisible (denoiseEngine);

    target.addItem (tr ("-14 LUFS (streaming)"), 14);
    target.addItem (tr ("-16 LUFS (playback / VS)"), 16);
    target.addItem (tr ("-18 LUFS (stem with headroom)"), 18);
    target.addItem (tr ("-23 LUFS (broadcast EBU R128)"), 23);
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
    note.setText (any ? tr ("The result is a new file next to the original. When it comes from the Library, it shows up in the Studio as a track derived from the song, ready for \"+ Live\".")
                      : tr ("Choose at least one treatment."),
                  juce::dontSendNotification);
}

void EnhancePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("Audio treatment"), r.removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (tr ("Cleans a stem or a recording: noise, room reverb, bleed, clicks and level. For EQ, compressor and reverb use the FX button on the Studio tracks."),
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
