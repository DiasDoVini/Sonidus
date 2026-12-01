#include "StudioView.h"
#include "../NoteInstruments.h"
#include "ChordLane.h"
#include "MidiInstruments.h"

namespace sonidus
{

namespace
{
    juce::Colour colourForStem (const juce::String& name, bool isMidi)
    {
        if (isMidi)
            return Colours::midi;
        auto n = name.toLowerCase();
        if (n.contains ("backing"))  return juce::Colour (0xfff47fb0);
        if (n.contains ("vocal"))    return juce::Colour (0xffff5f9e);
        if (n == "drums")            return juce::Colour (0xffff8a3d);
        if (n == "kick" || n == "snare" || n == "toms" || n == "hi-hat" || n == "ride" || n == "crash")
            return juce::Colour (0xffffb35c);
        if (n.contains ("bass"))     return juce::Colour (0xff34d399);
        if (n.contains ("guitar"))   return juce::Colour (0xfffacc15);
        if (n.contains ("piano"))    return juce::Colour (0xff38bdf8);
        if (n.contains ("instrumental")) return juce::Colour (0xffa78bfa);
        if (n == "click")            return juce::Colour (0xffd7dce4);
        if (n == "guia")             return juce::Colour (0xff2dd4a7);
        return juce::Colour (0xffa78bfa);
    }

    juce::String drumName (int pitch)
    {
        switch (pitch)
        {
            case 35: case 36: return "Kick";
            case 38: case 40: return "Caixa";
            case 42: case 44: return "HH";
            case 46: return "HH aberto";
            case 49: case 57: return "Crash";
            case 51: case 59: return "Ride";
            case 50: case 48: return "Tom 1";
            case 47: case 45: return "Tom 2";
            case 43: case 41: return "Surdo";
            default: return juce::MidiMessage::getMidiNoteName (pitch, true, true, 3);
        }
    }

    /** What a MIDI output holds, from the engine's output name ("Drums MIDI (...)", "Piano MIDI (...)", "Bass MIDI (...)"). */
    juce::String midiKindOf (const juce::String& outputName)
    {
        auto label = outputName.upToFirstOccurrenceOf (" MIDI", false, true).trim();
        if (label.equalsIgnoreCase ("Drums"))
            return "drums";
        return noteinstruments::kindForLabel (label);
    }

    juce::String midiLaneName (const juce::String& outputName)
    {
        auto label = outputName.upToFirstOccurrenceOf (" MIDI", false, true).trim();
        if (midiKindOf (outputName) == "drums")
            return "MIDI Bateria";
        // A transposed copy keeps its tag ("Bass MIDI [Tom D]" -> "MIDI Baixo [Tom D]").
        auto tag = outputName.fromFirstOccurrenceOf (" [", true, false);
        return noteinstruments::laneName (label) + tag;
    }

    /** "→ MIDI" on an audio lane: which transcription fits this stem, if any. */
    juce::String transcriptionFor (const juce::String& stemName)
    {
        if (stemName.equalsIgnoreCase ("Drums")) return "drums";
        return noteinstruments::forStem (stemName);
    }

    juce::String formatTime (double seconds, bool withTenths)
    {
        auto total = juce::jmax (0.0, seconds);
        auto m = (int) (total / 60.0);
        auto s = total - m * 60.0;
        return withTenths ? juce::String::formatted ("%d:%04.1f", m, s) : juce::String::formatted ("%d:%02d", m, (int) s);
    }
}

//==============================================================================
class StudioView::Ruler : public juce::Component
{
public:
    explicit Ruler (StudioView& v) : view (v) {}

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::sidebar);
        g.setColour (Colours::outline);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        // Tick spacing that keeps labels ~80 px apart.
        const double steps[] = { 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300 };
        double step = 300;
        for (auto s : steps)
            if (s * view.pixelsPerSecond >= 80) { step = s; break; }

        g.setFont (juce::FontOptions (11.0f));
        auto first = std::floor (view.viewStart / step) * step;
        for (double t = first; view.timeToX (t) < getWidth(); t += step)
        {
            auto x = (float) view.timeToX (t);
            if (x < 0)
                continue;
            g.setColour (Colours::outline.brighter (0.3f));
            g.drawVerticalLine ((int) x, (float) getHeight() - 9, (float) getHeight());
            g.setColour (Colours::textDim);
            g.drawText (formatTime (t, step < 1.0), (int) x + 4, 0, 70, getHeight() - 4, juce::Justification::centredLeft);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override { view.seek (view.xToTime (e.position.x)); }
    void mouseDrag (const juce::MouseEvent& e) override { view.seek (view.xToTime (e.position.x)); }

private:
    StudioView& view;
};

//==============================================================================
class StudioView::Playhead : public juce::Component
{
public:
    explicit Playhead (StudioView& v) : view (v) { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        auto x = (float) view.timeToX (view.player.getPosition());
        if (x < 0 || x > (float) getWidth())
            return;
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.fillRect (x - 0.5f, 0.0f, 1.5f, (float) getHeight());
    }

private:
    StudioView& view;
};

//==============================================================================
/** Drag a track's file out to Live / Explorer. */
class DragGrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit DragGrip (juce::File f) : file (std::move (f))
    {
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        setTooltip ("Arraste para uma faixa do Live ou para o Explorer"_u);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (isMouseOver() ? Colours::text : Colours::textDim);
        auto c = getLocalBounds().toFloat().getCentre();
        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 3; ++row)
                g.fillEllipse (c.x - 4.0f + (float) col * 5.0f, c.y - 7.0f + (float) row * 5.0f, 3.0f, 3.0f);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 4 || ! file.existsAsFile())
            return;
        dragging = true;
        juce::Component::SafePointer<DragGrip> safe (this);
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this, [safe]
        {
            if (safe != nullptr)
                safe->dragging = false;
        });
    }

private:
    juce::File file;
    bool dragging = false;
};

//==============================================================================
class StudioView::TrackRow : public juce::Component
{
public:
    TrackRow (StudioView& v, int i) : view (v), index (i), grip (track().file)
    {
        auto& t = track();
        for (auto* b : { &muteButton, &soloButton })
        {
            b->setClickingTogglesState (true);
            b->setColour (juce::TextButton::buttonColourId, Colours::panelHi);
            addAndMakeVisible (b);
        }
        muteButton.setColour (juce::TextButton::buttonOnColourId, Colours::warn.darker (0.3f));
        soloButton.setColour (juce::TextButton::buttonOnColourId, Colours::ok.darker (0.3f));
        muteButton.setToggleState (t.mute, juce::dontSendNotification);
        soloButton.setToggleState (t.solo, juce::dontSendNotification);
        muteButton.setTooltip ("Mudo");
        soloButton.setTooltip ("Solo");
        muteButton.onClick = [this] { view.setTrackMute (index, muteButton.getToggleState()); };
        soloButton.onClick = [this] { view.setTrackSolo (index, soloButton.getToggleState()); };

        gain.setSliderStyle (juce::Slider::LinearHorizontal);
        gain.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        gain.setRange (0.0, 1.5, 0.01);
        gain.setValue (t.gain, juce::dontSendNotification);
        gain.setDoubleClickReturnValue (true, 1.0);
        gain.setTooltip ("Volume (duplo clique volta a 100%)");
        gain.onValueChange = [this] { view.setTrackGain (index, (float) gain.getValue()); };

        moreButton.getProperties().set ("icon", "more");
        moreButton.getProperties().set ("variant", "subtle");
        moreButton.setTooltip ("Ações desta pista"_u);
        moreButton.onClick = [this]
        {
            view.selectTrack (index);
            if (view.onLaneMenu)
                view.onLaneMenu (index, &moreButton);
        };
        addAndMakeVisible (moreButton);

        liveButton.setColour (juce::TextButton::buttonColourId, Colours::accentDim);
        liveButton.setTooltip ("Cria uma faixa no Ableton com este arquivo, no compasso 1"_u);
        liveButton.onClick = [this] { view.sendToLive (index); };
        addAndMakeVisible (liveButton);
        addAndMakeVisible (grip);

        addAndMakeVisible (gain);
        if (t.isMidi)
        {
            instrumentButton.getProperties().set ("variant", "subtle");
            instrumentButton.setTooltip (view.midiUsesFallbackSynth()
                ? "Instrumento desta pista. Sem banco GM instalado: tocando com o sintetizador interno "
                  "(rode scripts\\get-soundfont.ps1 para os timbres reais)"_u
                : "Instrumento que toca esta pista no Estúdio"_u);
            instrumentButton.onClick = [this]
            {
                juce::Component::SafePointer<TrackRow> safe (this);
                instruments::buildMenu (track().instrument, [safe] (const juce::String& id)
                {
                    if (safe != nullptr)
                        safe->view.setTrackInstrument (safe->index, id);
                }).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&instrumentButton));
            };
            refreshInstrument();
            addAndMakeVisible (instrumentButton);
        }
        else
        {
            fxButton.setTooltip ("Efeitos desta pista: EQ, compressor, reverb, delay… (ouve na hora; \"Aplicar\" cria uma nova pista)"_u);
            fxButton.onClick = [this] { view.toggleFx (index); };
            addAndMakeVisible (fxButton);
            refreshFx();
        }

        const auto transcription = t.isMidi || t.derived ? juce::String() : transcriptionFor (t.name);
        if (transcription.isNotEmpty())
        {
            midiButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
            midiButton.setTooltip (transcription == "drums" ? "Transcreve esta bateria para MIDI"_u
                                   : transcription == "bass" ? "Transcreve este baixo para MIDI"_u
                                   : transcription == "guitar" ? "Transcreve esta guitarra para MIDI"_u
                                   : transcription == "other" ? "Transcreve estes instrumentos (synth, pad, cordas) para MIDI"_u
                                   : transcription == "vocals" ? "Transcreve a melodia desta voz para MIDI"_u
                                                             : "Transcreve este teclado para MIDI"_u);
            midiButton.onClick = [this, transcription]
            {
                if (transcription == "drums")
                {
                    if (view.onConvertDrums)
                        view.onConvertDrums (track().file);
                }
                else if (view.onConvertNotes)
                {
                    view.onConvertNotes (track().file, transcription);
                }
            };
            addAndMakeVisible (midiButton);
        }
    }

    Track& track() const { return *view.tracks[(size_t) index]; }

    void paint (juce::Graphics& g) override
    {
        auto& t = track();
        auto bounds = getLocalBounds();
        auto header = bounds.removeFromLeft (headerWidth);

        const bool selected = view.selectedTrack == index;
        g.setColour (selected ? Colours::selection : Colours::panel);
        g.fillRect (header);
        if (selected)
        {
            g.setColour (Colours::accent.withAlpha (0.6f));
            g.drawRect (header.reduced (1, 1), 1);
        }
        g.setColour (t.colour);
        g.fillRoundedRectangle (header.removeFromLeft (4).reduced (0, 5).toFloat(), 1.5f);
        g.setColour (t.mute ? Colours::textDim : Colours::text);
        g.setFont (juce::FontOptions (14.0f).withStyle ("Bold"));
        g.drawText (t.name, 30, 6, headerWidth - (t.derived ? 156 : 130), 20, juce::Justification::centredLeft, true);
        if (t.derived)
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText ("derivado", headerWidth - 122, 6, 54, 20, juce::Justification::centredLeft);
        }

        // Lane.
        auto lane = bounds;
        g.setColour (Colours::background.brighter (0.02f));
        g.fillRect (lane);
        g.setColour (Colours::outline);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.fillRect (headerWidth - 1, 0, 1, getHeight());

        auto start = view.viewStart, end = view.xToTime (lane.getWidth());
        auto alpha = t.mute ? 0.35f : 1.0f;

        if (t.isPitched())
        {
            paintPianoRoll (g, t, lane, start, end, alpha);
            return;
        }

        if (t.isMidi)
        {
            if (t.pitches.empty())
                return;
            auto rowH = (float) (lane.getHeight() - 8) / (float) t.pitches.size();
            g.setFont (juce::FontOptions (10.0f));
            for (size_t r = 0; r < t.pitches.size(); ++r)
            {
                auto y = (float) lane.getY() + 4.0f + rowH * (float) r;
                g.setColour (Colours::outline.withAlpha (0.35f));
                g.drawHorizontalLine ((int) (y + rowH), (float) lane.getX(), (float) lane.getRight());
            }
            auto noteW = juce::jmax (2.0f, (float) (0.035 * view.pixelsPerSecond));
            for (auto& n : t.notes)
            {
                if (n.time < start - 0.1 || n.time > end)
                    continue;
                auto r = (size_t) std::distance (t.pitches.begin(), std::find (t.pitches.begin(), t.pitches.end(), n.pitch));
                auto x = (float) lane.getX() + (float) view.timeToX (n.time);
                auto y = (float) lane.getY() + 4.0f + rowH * (float) r;
                g.setColour (t.colour.withAlpha (alpha * (0.35f + 0.65f * (float) n.velocity / 127.0f)));
                g.fillRect (x, y + 1.0f, noteW, juce::jmax (2.0f, rowH - 2.0f));
            }
            for (size_t r = 0; r < t.pitches.size(); ++r)
            {
                auto label = juce::Rectangle<int> (lane.getX() + 4, lane.getY() + 4 + (int) (rowH * (float) r), 62, (int) rowH)
                                 .reduced (0, 1);
                g.setColour (Colours::sidebar.withAlpha (0.85f));
                g.fillRoundedRectangle (label.toFloat(), 3.0f);
                g.setColour (Colours::text.withAlpha (0.85f));
                g.drawText (drumName (t.pitches[r]), label.withTrimmedLeft (4), juce::Justification::centredLeft);
            }
            return;
        }

        if (t.thumbnail != nullptr && t.thumbnail->getTotalLength() > 0)
        {
            g.setColour (t.colour.withAlpha (0.85f * alpha));
            t.thumbnail->drawChannels (g, lane.reduced (0, 4), start, end, t.gain);
        }
        else
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("Carregando forma de onda…"_u, lane, juce::Justification::centred);
        }
    }

    /** Pitched MIDI: notes with their length, pitch mapped onto the lane between the lowest and highest note. */
    void paintPianoRoll (juce::Graphics& g, const Track& t, juce::Rectangle<int> lane, double start, double end, float alpha)
    {
        if (t.pitches.empty())
            return;
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (lane); // a note held from before the scroll position would spill into the header
        int hi = t.pitches.front() + 1, lo = t.pitches.back() - 1;
        if (hi - lo < 12)
        {
            auto pad = (12 - (hi - lo) + 1) / 2;
            hi += pad;
            lo -= pad;
        }
        const auto area = lane.reduced (0, 4).toFloat();
        const auto rowH = area.getHeight() / (float) (hi - lo + 1);
        auto yOf = [&] (int pitch) { return area.getY() + rowH * (float) (hi - pitch); };

        // A line and a label on every C, like a DAW's piano roll.
        g.setFont (juce::FontOptions (10.0f));
        for (int p = lo; p <= hi; ++p)
        {
            if (p % 12 != 0)
                continue;
            g.setColour (Colours::outline.withAlpha (0.45f));
            g.drawHorizontalLine ((int) (yOf (p) + rowH), area.getX(), area.getRight());
        }

        for (auto& n : t.notes)
        {
            if (n.end < start - 0.1 || n.time > end)
                continue;
            auto x = area.getX() + (float) view.timeToX (n.time);
            auto w = juce::jmax (2.0f, (float) ((n.end - n.time) * view.pixelsPerSecond));
            g.setColour (t.colour.withAlpha (alpha * (0.35f + 0.65f * (float) n.velocity / 127.0f)));
            g.fillRect (x, yOf (n.pitch), w, juce::jmax (1.5f, rowH - (rowH > 4.0f ? 1.0f : 0.0f)));
        }

        for (int p = lo; p <= hi; ++p)
        {
            if (p % 12 != 0 || rowH * 12.0f < 14.0f && p % 24 != 0)
                continue;
            auto label = juce::Rectangle<float> (area.getX() + 4.0f, yOf (p) + rowH - 13.0f, 30.0f, 12.0f);
            g.setColour (Colours::sidebar.withAlpha (0.85f));
            g.fillRoundedRectangle (label, 3.0f);
            g.setColour (Colours::text.withAlpha (0.85f));
            g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3), label.withTrimmedLeft (3.0f),
                        juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        auto r = juce::Rectangle<int> (0, 0, headerWidth, getHeight()).reduced (8, 6);
        auto top = r.removeFromTop (22);
        grip.setBounds (top.removeFromLeft (18).translated (-2, 0));
        top.removeFromLeft (4);
        moreButton.setBounds (top.removeFromRight (28).translated (2, 0));
        if (fxButton.isVisible())
            fxButton.setBounds (top.removeFromRight (32).reduced (0, 1));
        auto bottom = r.removeFromBottom (24);
        muteButton.setBounds (bottom.removeFromLeft (26));
        bottom.removeFromLeft (4);
        soloButton.setBounds (bottom.removeFromLeft (26));
        bottom.removeFromLeft (8);
        liveButton.setBounds (bottom.removeFromRight (62));
        if (midiButton.isVisible())
        {
            bottom.removeFromRight (4);
            midiButton.setBounds (bottom.removeFromRight (58));
        }
        bottom.removeFromRight (6);
        gain.setBounds (bottom);
        if (track().isMidi)
            instrumentButton.setBounds (r.withSizeKeepingCentre (r.getWidth(), juce::jmin (22, r.getHeight())).withTrimmedLeft (22));
    }

    void refreshInstrument()
    {
        auto* p = instruments::find (track().instrument);
        instrumentButton.getProperties().set ("icon", p != nullptr && p->drums ? "drums" : "keys");
        instrumentButton.setButtonText ((p != nullptr ? juce::String::fromUTF8 (p->name) : juce::String ("Instrumento")) + "  ▾"_u);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.x > headerWidth)
            view.seek (view.xToTime (e.position.x - (float) headerWidth));
        else
            view.selectTrack (index);
        if (e.mods.isPopupMenu() && view.onLaneMenu)
            view.onLaneMenu (index, this);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mouseDownPosition.x > headerWidth)
            view.seek (view.xToTime (e.position.x - (float) headerWidth));
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isCtrlDown() || e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
            view.mouseWheelMove (e.getEventRelativeTo (&view), w);
        else
            juce::Component::mouseWheelMove (e, w); // vertical: let the viewport scroll
    }

    void refreshFx()
    {
        const bool on = view.hasFx (index);
        fxButton.setColour (juce::TextButton::buttonColourId, on ? Colours::accent : Colours::panelHi);
    }

    void refreshToggles()
    {
        muteButton.setToggleState (track().mute, juce::dontSendNotification);
        soloButton.setToggleState (track().solo, juce::dontSendNotification);
    }

private:
    StudioView& view;
    int index;
    DragGrip grip;
    juce::TextButton muteButton { "M" }, soloButton { "S" }, liveButton { "+ Live" }, midiButton { "→ MIDI"_u }, fxButton { "FX" }, moreButton, instrumentButton;
    juce::Slider gain;
};

//==============================================================================
StudioView::StudioView (StemPlayer& p, HistoryStore& h) : player (p), history (h)
{
    formats.registerBasicFormats();
    setWantsKeyboardFocus (true);

    ruler = std::make_unique<Ruler> (*this);
    playhead = std::make_unique<Playhead> (*this);
    addAndMakeVisible (*ruler);
    chordLane = std::make_unique<ChordLane> (*this);
    chordLane->setAnalysis (&analysis);
    chordLane->onAnalyze = [this]
    {
        if (auto* e = history.find (openId); e != nullptr && onAnalyze)
        {
            onAnalyze (*e);
            setAnalysisPending (true);
        }
    };
    addAndMakeVisible (*chordLane);
    sectionLane = std::make_unique<SectionLane> (SectionLane::Mapping { [this] (double t) { return timeToX (t); },
                                                                        [this] (double x) { return xToTime (x); },
                                                                        [this] (double t) { seek (t); } },
                                                 headerWidth);
    sectionLane->onRender = [this] { renderGuides(); };
    sectionLane->onMessage = [this] (const juce::String& m, bool err) { notify (m, err); };
    addChildComponent (*sectionLane);

    viewport.setViewedComponent (&stack, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    addAndMakeVisible (*playhead);

    hScroll.setAutoHide (false);
    hScroll.addListener (this);
    addAndMakeVisible (hScroll);

    playButton.setButtonText ("Play");
    playButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    playButton.onClick = [this] { togglePlay(); };
    stopButton.setButtonText ("Stop");
    stopButton.onClick = [this] { player.stop(); };
    zoomInButton.onClick = [this] { zoomAround (1.5, player.getPosition()); };
    zoomOutButton.onClick = [this] { zoomAround (1.0 / 1.5, player.getPosition()); };
    fitButton.onClick = [this] { fitPending = true; resized(); };
    allToLiveButton.setColour (juce::TextButton::buttonColourId, Colours::accentDim);
    allToLiveButton.setTooltip ("Cria uma faixa no Ableton para cada pista não mutada, todas no compasso 1"_u);
    allToLiveButton.onClick = [this] { sendAllToLive(); };
    sessionButton.setColour (juce::TextButton::buttonColourId, Colours::accentDim);
    sessionButton.setTooltip ("Põe esta música numa linha do Session do Live (repertório): cada stem na faixa com o "
                              "mesmo nome, criando as que faltarem, e a linha com o nome e o andamento da música"_u);
    sessionButton.onClick = [this] { sendToSession(); };
    for (auto* b : { &playButton, &stopButton, &zoomInButton, &zoomOutButton, &fitButton, &allToLiveButton, &sessionButton })
        addAndMakeVisible (b);
    for (auto* b : { &stopButton, &zoomInButton, &zoomOutButton, &fitButton })
        b->setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    playButton.getProperties().set ("icon", "play");
    stopButton.getProperties().set ("icon", "stop");
    zoomInButton.getProperties().set ("icon", "plus");
    zoomOutButton.getProperties().set ("icon", "minus");
    fitButton.getProperties().set ("icon", "fit");
    allToLiveButton.getProperties().set ("icon", "live");
    sessionButton.getProperties().set ("icon", "live");
    zoomInButton.setButtonText ({});
    zoomOutButton.setButtonText ({});
    stopButton.setButtonText ({});
    fitButton.setButtonText ({});
    stopButton.setTooltip ("Parar e voltar ao começo");
    zoomInButton.setTooltip ("Aproximar (Ctrl + roda do mouse)");
    zoomOutButton.setTooltip ("Afastar");
    fitButton.setTooltip ("Mostrar a música inteira"_u);

    history.addChangeListener (this);
    startTimerHz (30);
}

StudioView::~StudioView()
{
    history.removeChangeListener (this);
    close();
}

void StudioView::close()
{
    sectionLane->setGrid (nullptr);
    hasGrid = false;
    guideGrid.clickEntryId.clear();
    fxEditor.reset();
    player.unload();
    rows.clear();
    tracks.clear();
    openId.clear();
    selectedTrack = -1;
    analysis = {};
    chordLane->setPending (false);
    length = 0.0;
    repaint();
}

void StudioView::setAnalysisPending (bool p)
{
    chordLane->setPending (p && ! analysis.hasChords());
}

void StudioView::reloadAnalysis()
{
    analysis = {};
    if (auto* e = history.find (openId))
        analysis = SongAnalysis::loadFor (history, *e);
    if (analysis.hasRhythm() || analysis.hasChords())
        chordLane->setPending (false);
    auto summary = analysis.summary();
    subtitle = summary.isEmpty() ? baseSubtitle : baseSubtitle + "  ·  "_u + summary;
    chordLane->setAnalysis (&analysis);
    repaint();
}

void StudioView::open (const juce::String& requestedId)
{
    auto* entry = history.find (requestedId);
    if (entry != nullptr && entry->isDerived())
        if (auto* parent = history.find (entry->parent))
            entry = parent;
    if (entry == nullptr)
    {
        close();
        notify ("Esse processamento não está mais na biblioteca"_u, true);
        return;
    }

    const bool reopening = entry->id == openId;
    const auto keepSelection = selectedTrack;
    const auto keepPosition = player.getPosition();
    const bool wasPlaying = player.isPlaying();
    close();
    openId = entry->id;
    songFolder = entry->folder();
    title = entry->title;
    subtitle = baseSubtitle = entry->typeLabel() + "  ·  "_u
                              + juce::Time ((juce::int64) (entry->finished * 1000.0)).formatted ("%d/%m/%Y %H:%M");

    auto addOutput = [this] (const JobOutput& o, bool derived)
    {
        if (o.kind == "grid" && o.file.existsAsFile() && ! hasGrid)
            hasGrid = guideGrid.load (o.file);
        if (! o.file.existsAsFile() || (o.kind != "audio" && o.kind != "midi"))
            return; // folders, the guide's sections file...
        auto t = std::make_unique<Track>();
        t->name = o.kind == "midi" ? midiLaneName (o.name) : o.name;
        t->file = o.file;
        t->isMidi = o.kind == "midi";
        t->midiKind = t->isMidi ? midiKindOf (o.name) : juce::String();
        t->derived = derived && ! t->isMidi;
        // Kit pieces sum to the Drums stem: muted, so the mix doesn't double them. Click and guide play.
        t->mute = t->derived && o.name != "Click" && o.name != "Guia";
        t->colour = colourForStem (o.name, t->isMidi);
        tracks.push_back (std::move (t));
    };

    for (auto& o : entry->outputs)
        if (o.kind == "midi")
            addOutput (o, false);
    for (auto& o : entry->outputs)
        if (o.kind == "audio")
            addOutput (o, false);
    // A transcription of an imported file: show the original audio as reference.
    if (entry->isTranscription() && juce::File (entry->source).existsAsFile())
        addOutput ({ "audio", "Original", juce::File (entry->source) }, false);
    bool seenClick = false;
    for (auto* child : history.childrenOf (entry->id))
    {
        if (child->type == "vsexport")
            continue; // exported copies (with a lead-in): not part of the song's timeline
        if (child->type == "click")
        {
            if (seenClick)
                continue; // an older run: it wrote the same Click/Guia files
            seenClick = true;
            guideGrid.clickEntryId = child->id;
        }
        for (auto& o : child->outputs)
            if (o.kind == "midi")
                addOutput (o, true);
        for (auto& o : child->outputs)
            if (o.kind == "audio")
                addOutput (o, true);
    }

    juce::Array<juce::File> audioFiles;
    for (auto& t : tracks)
    {
        if (t->isMidi)
        {
            juce::FileInputStream in (t->file);
            juce::MidiFile midi;
            if (in.openedOk() && midi.readFrom (in))
            {
                midi.convertTimestampTicksToSeconds();
                std::set<int> pitches;
                for (int tr = 0; tr < midi.getNumTracks(); ++tr)
                {
                    juce::MidiMessageSequence seq (*midi.getTrack (tr));
                    seq.updateMatchedPairs();
                    for (auto* ev : seq)
                        if (ev->message.isNoteOn())
                        {
                            auto on = ev->message.getTimeStamp();
                            auto off = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() : on + 0.05;
                            t->notes.push_back ({ on, juce::jmax (on + 0.01, off), ev->message.getNoteNumber(),
                                                  (int) ev->message.getVelocity() });
                            pitches.insert (ev->message.getNoteNumber());
                            length = juce::jmax (length, off + 0.5);
                        }
                }
                t->pitches.assign (pitches.rbegin(), pitches.rend());
            }
            continue;
        }
        t->playerIndex = audioFiles.size();
        audioFiles.add (t->file);
        t->thumbnail = std::make_unique<juce::AudioThumbnail> (512, formats, thumbnailCache);
        t->thumbnail->setSource (new juce::FileInputSource (t->file));
        t->thumbnail->addChangeListener (this);
    }

    sectionLane->setGrid (hasGrid ? &guideGrid : nullptr);
    openSignature = librarySignature (openId);

    const bool hasMidi = std::any_of (tracks.begin(), tracks.end(), [] (auto& t) { return t->isMidi; });
    if ((! audioFiles.isEmpty() || hasMidi) && ! player.load (audioFiles))
        notify ("Não consegui abrir os áudios deste processamento"_u, true);

    // MIDI lanes play through instruments, in the same mix as the stems. They start muted (they double
    // the stem they came from) unless this song remembers otherwise.
    if (hasMidi)
    {
        auto lanes = std::make_unique<MidiLanes>();
        midiFallback = ! lanes->usesSoundFont();
        for (auto& t : tracks)
        {
            if (! t->isMidi)
                continue;
            auto prefs = lanePrefs::read (songFolder, t->file);
            t->instrument = prefs.getProperty ("instrument", "").toString();
            if (instruments::find (t->instrument) == nullptr)
                t->instrument = instruments::defaultFor (t->midiKind, t->name);
            t->mute = (bool) prefs.getProperty ("mute", true);
            t->gain = (float) (double) prefs.getProperty ("gain", 1.0);
            auto lane = lanes->addLane (t->file, t->instrument);
            if (lane >= 0 && player.getNumStems() + lane < 32)
                t->playerIndex = player.getNumStems() + lane;
        }
        player.setMidiLanes (std::move (lanes));
    }
    for (auto& t : tracks)
    {
        if (t->playerIndex >= 0 && t->mute)
            player.setStemMute (t->playerIndex, true);
        if (t->playerIndex >= 0 && t->gain != 1.0f)
            player.setStemGain (t->playerIndex, t->gain);
    }
    for (auto& t : tracks)
        if (t->playerIndex >= 0 && ! t->isMidi)
            player.setStemInsert (t->playerIndex, fxStore->live (t->file)); // the lane's saved FX
    length = juce::jmax (length, player.getLength());

    if (reopening)
    {
        selectedTrack = keepSelection < (int) tracks.size() ? keepSelection : -1;
        player.setPosition (keepPosition);
        if (wasPlaying)
            player.play();
    }
    else
    {
        viewStart = 0.0;
        fitPending = true;
    }
    reloadAnalysis();
    rebuildRows();
    if (onSelectionChanged)
        onSelectionChanged();
}

void StudioView::selectTrack (int index)
{
    index = juce::isPositiveAndBelow (index, (int) tracks.size()) ? index : -1;
    if (index == selectedTrack)
        return;
    selectedTrack = index;
    for (auto* r : rows)
        r->repaint (0, 0, headerWidth, r->getHeight());
    if (index >= 0)
        if (auto* row = rows[index])
            viewport.setViewPosition (0, juce::jlimit (row->getBottom() - viewport.getMaximumVisibleHeight(), row->getY(),
                                                       viewport.getViewPositionY()));
    if (onSelectionChanged)
        onSelectionChanged();
}

void StudioView::rebuildRows()
{
    rows.clear();
    for (int i = 0; i < (int) tracks.size(); ++i)
        stack.addAndMakeVisible (rows.add (new TrackRow (*this, i)));
    resized();
    repaint();
}

void StudioView::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &history)
    {
        if (openId.isEmpty() && awaitingRender.isNotEmpty())
        {
            // The re-render is done when a Click e guias entry newer than the request shows up.
            const auto requested = (double) juce::Time::currentTimeMillis()
                                   - (double) (juce::Time::getMillisecondCounter() - awaitingSince) - 2000.0;
            for (auto* c : history.childrenOf (awaitingRender))
                if (c->type == "click" && c->finished * 1000.0 > requested)
                {
                    auto id = awaitingRender;
                    awaitingRender.clear();
                    open (id);
                    notify ("Click e guia renderizados com as seções novas"_u);
                    return;
                }
        }
        if (openId.isEmpty())
            return;
        if (history.find (openId) == nullptr)
        {
            close();
            notify ("O processamento aberto foi removido da biblioteca"_u);
            return;
        }
        // A new derived job (e.g. Drums -> MIDI just finished) adds lanes; a re-render replaces some.
        if (librarySignature (openId) != openSignature)
            open (openId);
        else if (auto* e = history.find (openId))
        {
            // A finished BPM/key analysis adds no lane, only the chord strip and the summary.
            auto fresh = SongAnalysis::loadFor (history, *e);
            if (fresh.entryId != analysis.entryId || fresh.chordsId != analysis.chordsId)
                reloadAnalysis();
        }
        return;
    }
    // A thumbnail finished loading more of its file.
    for (auto* r : rows)
        r->repaint();
}

juce::String StudioView::librarySignature (const juce::String& entryId) const
{
    juce::String sig;
    if (auto* e = history.find (entryId))
    {
        for (auto& o : e->outputs)
            sig << (o.file.existsAsFile() ? 1 : 0);
        for (auto* c : history.childrenOf (entryId))
        {
            sig << "|" << c->id << ":";
            for (auto& o : c->outputs)
                sig << (o.file.existsAsFile() ? 1 : 0);
        }
    }
    return sig;
}

void StudioView::renderGuides()
{
    if (! hasGrid || ! onRenderGuides)
        return;
    auto input = guideGrid.input();
    if (! input.existsAsFile())
    {
        notify ("O arquivo usado para gerar as guias não existe mais"_u, true);
        return;
    }
    auto* o = new juce::DynamicObject();
    o->setProperty ("grid_file", guideGrid.file.getFullPathName());
    if (guideGrid.clickEntryId.isNotEmpty())
        o->setProperty ("replaces", guideGrid.clickEntryId);
    o->setProperty ("title", title);
    prepareForRender (openId);
    onRenderGuides (input, juce::var (o));
}

void StudioView::prepareForRender (const juce::String& requestedId)
{
    // Windows can't replace files that are open for playback: let go of them until the job is done.
    const auto entryId = requestedId; // a copy: callers may pass openId itself, which close() clears
    if (openId.isEmpty() || openId != entryId)
        return;
    close();
    awaitingRender = entryId;
    awaitingSince = juce::Time::getMillisecondCounter();
    resized();
    repaint();
}

void StudioView::seek (double seconds)
{
    player.setPosition (juce::jlimit (0.0, juce::jmax (0.0, length), seconds));
    playhead->repaint();
    repaint (0, 0, getWidth(), 56);
}

double StudioView::visibleSeconds() const
{
    return (double) juce::jmax (1, getWidth() - headerWidth - 8) / pixelsPerSecond;
}

void StudioView::zoomAround (double factor, double anchorTime)
{
    auto anchorX = timeToX (anchorTime);
    auto minPps = (double) juce::jmax (1, getWidth() - headerWidth) / juce::jmax (1.0, length * 1.05);
    pixelsPerSecond = juce::jlimit (juce::jmin (minPps, 5.0), 2000.0, pixelsPerSecond * factor);
    viewStart = anchorTime - anchorX / pixelsPerSecond;
    scrollBy (0.0);
}

void StudioView::scrollBy (double seconds)
{
    viewStart = juce::jlimit (0.0, juce::jmax (0.0, length - visibleSeconds() * 0.5), viewStart + seconds);
    updateScrollBar();
    ruler->repaint();
    chordLane->repaint();
    sectionLane->repaint();
    playhead->repaint();
    for (auto* r : rows)
        r->repaint();
}

void StudioView::updateScrollBar()
{
    hScroll.setRangeLimits (0.0, juce::jmax (length, visibleSeconds()), juce::dontSendNotification);
    hScroll.setCurrentRange (viewStart, visibleSeconds(), juce::dontSendNotification);
}

void StudioView::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    viewStart = newRangeStart;
    ruler->repaint();
    chordLane->repaint();
    sectionLane->repaint();
    playhead->repaint();
    for (auto* r : rows)
        r->repaint();
}

void StudioView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    auto x = e.position.x - (float) headerWidth;
    if (e.mods.isCtrlDown())
        zoomAround (w.deltaY > 0 ? 1.25 : 0.8, xToTime (x));
    else
        scrollBy (-(std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * visibleSeconds() * 0.5);
}

bool StudioView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey)
    {
        togglePlay();
        return true;
    }
    if (k == juce::KeyPress::homeKey)
    {
        seek (0.0);
        scrollBy (-viewStart);
        return true;
    }
    if (k == juce::KeyPress::upKey || k == juce::KeyPress::downKey)
    {
        if (tracks.empty())
            return false;
        auto next = selectedTrack < 0 ? 0 : selectedTrack + (k == juce::KeyPress::upKey ? -1 : 1);
        selectTrack (juce::jlimit (0, (int) tracks.size() - 1, next));
        return true;
    }
    if (k == juce::KeyPress::escapeKey && selectedTrack >= 0)
    {
        selectTrack (-1);
        return true;
    }
    return false;
}

void StudioView::togglePlay()
{
    if (player.isPlaying())
        player.pause();
    else
        player.play();
}

void StudioView::setTrackMute (int index, bool m)
{
    auto& t = *tracks[(size_t) index];
    t.mute = m;
    if (t.playerIndex >= 0)
        player.setStemMute (t.playerIndex, m);
    if (t.isMidi)
        lanePrefs::write (songFolder, t.file, "mute", m);
    rows[index]->refreshToggles(); // also when an action (not the M button) changed it
    rows[index]->repaint();
    if (onSelectionChanged)
        onSelectionChanged(); // lane actions depend on mute ("Ouvir o MIDI")
}

void StudioView::setTrackSolo (int index, bool s)
{
    auto& t = *tracks[(size_t) index];
    t.solo = s;
    if (t.playerIndex >= 0)
        player.setStemSolo (t.playerIndex, s);
    rows[index]->refreshToggles();
}

void StudioView::setTrackGain (int index, float g)
{
    auto& t = *tracks[(size_t) index];
    t.gain = g;
    if (t.playerIndex >= 0)
        player.setStemGain (t.playerIndex, g);
    if (t.isMidi)
        lanePrefs::write (songFolder, t.file, "gain", g);
    rows[index]->repaint();
}

void StudioView::setTrackInstrument (int index, const juce::String& patchId)
{
    auto& t = *tracks[(size_t) index];
    if (! t.isMidi || instruments::find (patchId) == nullptr)
        return;
    t.instrument = patchId;
    // MIDI lanes come after the stems in the player.
    if (auto* lanes = player.getMidiLanes(); lanes != nullptr && t.playerIndex >= player.getNumStems())
        lanes->setPatch (t.playerIndex - player.getNumStems(), patchId);
    lanePrefs::write (songFolder, t.file, "instrument", patchId);
    rows[index]->refreshInstrument();
}

void StudioView::notify (const juce::String& message, bool isError)
{
    toast = message;
    toastIsError = isError;
    toastUntil = juce::Time::getMillisecondCounter() + 6000;
    repaint();
}

void StudioView::sendToLive (int index)
{
    if (live->getStatus() == LiveBridge::Status::unavailable)
    {
        notify ("Ableton não encontrado. Ative o Control Surface \"Sonidus\" em Preferências → Link, Tempo & MIDI"_u, true);
        return;
    }
    auto& t = *tracks[(size_t) index];
    juce::Component::SafePointer<StudioView> safe (this);
    auto done = [safe] (bool ok, const juce::String& msg)
    {
        if (safe != nullptr)
            safe->notify (msg, ! ok);
    };
    notify ("Enviando \"" + t.name + "\" para o Live…"_u);
    if (t.isMidi)
        live->importMidi (title + " - " + t.name, t.file, t.midiKind, done);
    else
        live->importAudio (t.name, t.file, done);
}

bool StudioView::hasFx (int index) const
{
    auto s = fxStore->get (tracks[(size_t) index]->file);
    return ! s.isNeutral();
}

void StudioView::toggleFx (int index)
{
    auto& t = *tracks[(size_t) index];
    if (fxEditor != nullptr && fxEditor->getStem() == t.file)
    {
        fxEditor.reset();
        return;
    }
    fxEditor = std::make_unique<LaneFxEditor> (*fxStore, t.file, t.name);
    juce::Component::SafePointer<StudioView> safe (this);
    fxEditor->onClose = [safe]
    {
        if (safe != nullptr)
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->fxEditor.reset(); });
    };
    fxEditor->onMessage = [safe] (const juce::String& m, bool err)
    {
        if (safe != nullptr)
            safe->notify (m, err);
    };
    const auto laneName = t.name;
    fxEditor->onRendered = [safe, laneName] (const juce::File& stem, const juce::File& rendered, const FxSettings& fx)
    {
        if (safe == nullptr)
            return;
        auto* opts = new juce::DynamicObject();
        opts->setProperty ("rendered", rendered.getFullPathName());
        opts->setProperty ("name", laneName + " FX");
        opts->setProperty ("preset", fx.preset);
        opts->setProperty ("chain", fx.toVar());
        if (safe->onSubmit)
            safe->onSubmit ("fx", stem, juce::var (opts));
        safe->notify ("\"" + laneName + " FX\" renderizada — aparece aqui como nova pista em instantes"_u);
    };
    addAndMakeVisible (*fxEditor);
    resized();
}

void StudioView::sendAllToLive()
{
    int n = 0;
    for (int i = 0; i < (int) tracks.size(); ++i)
        if (! tracks[(size_t) i]->mute)
        {
            sendToLive (i);
            ++n;
        }
    if (n == 0)
        notify ("Todas as pistas estão mutadas"_u, true);
}

void StudioView::sendToSession()
{
    if (live->getStatus() == LiveBridge::Status::unavailable)
    {
        notify ("Ableton não encontrado. Ative o Control Surface \"Sonidus\" em Preferências → Link, Tempo & MIDI"_u, true);
        return;
    }
    // The edited grid of Click e guias is the most exact tempo; otherwise the BPM e tom analysis; otherwise the
    // tempo a MIDI lane was written at (notes2midi writes the tempo it measured).
    double bpm = hasGrid && guideGrid.bpm > 0 ? guideGrid.bpm : analysis.bpm;
    const int signature = hasGrid && guideGrid.bpm > 0 ? guideGrid.timeSignature
                        : analysis.hasRhythm() ? analysis.beatsPerBar : 0;
    if (bpm <= 0)
        for (auto& t : tracks)
            if (t->isMidi && bpm <= 0)
            {
                juce::FileInputStream in (t->file);
                juce::MidiFile midi;
                juce::MidiMessageSequence tempos;
                if (in.openedOk() && midi.readFrom (in))
                    midi.findAllTempoEvents (tempos);
                if (tempos.getNumEvents() > 0)
                    bpm = 60.0 / juce::jmax (1.0e-3, tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote());
            }

    // Every stem and every MIDI lane, as it is in the Estúdio: a muted lane becomes a deactivated clip (switch
    // it on with the clip's activator in Live). Extra audio versions (kit pieces, FX renders, cleaned or
    // transposed copies) only when they are playing, so the set list doesn't fill up with silent columns.
    juce::Array<juce::var> stems;
    for (auto& t : tracks)
    {
        if (! t->file.existsAsFile() || (t->derived && t->mute))
            continue;
        auto* st = new juce::DynamicObject();
        st->setProperty ("name", t->name);
        st->setProperty ("color", (int) (t->colour.getARGB() & 0xffffff));
        if (t->mute)
            st->setProperty ("muted", true);
        if (t->isMidi)
        {
            st->setProperty ("midi", t->file.getFullPathName());
            st->setProperty ("kind", t->midiKind);
        }
        else
        {
            st->setProperty ("path", t->file.getFullPathName());
            if (t->thumbnail != nullptr && t->thumbnail->getTotalLength() > 0)
                st->setProperty ("seconds", t->thumbnail->getTotalLength());
        }
        stems.add (juce::var (st));
    }
    if (stems.isEmpty())
    {
        notify ("Nenhuma pista para o Session"_u, true);
        return;
    }
    juce::Component::SafePointer<StudioView> safe (this);
    notify ("Enviando \"" + title + "\" para o Session do Live…"_u);
    live->sessionSong (title, bpm, signature, juce::var (stems), [safe] (bool ok, const juce::String& msg)
    {
        if (safe != nullptr)
            safe->notify (msg, ! ok);
    });
}

void StudioView::timerCallback()
{
    if (openId.isEmpty() && awaitingRender.isNotEmpty() && juce::Time::getMillisecondCounter() - awaitingSince > 60000)
    {
        auto id = awaitingRender; // the job failed or is stuck: show the song again anyway
        awaitingRender.clear();
        open (id);
    }
    if (openId.isEmpty())
        return;

    // Keep the playhead on screen while playing.
    if (player.isPlaying())
    {
        auto pos = player.getPosition();
        if (pos > viewStart + visibleSeconds() * 0.95 || pos < viewStart)
            scrollBy (pos - visibleSeconds() * 0.05 - viewStart);
    }

    if (fxEditor != nullptr)
        for (auto* r : rows)
            r->refreshFx();
    playButton.setButtonText (player.isPlaying() ? "Pause" : "Play");
    playButton.getProperties().set ("icon", player.isPlaying() ? "pause" : "play");
    playhead->repaint();
    if (player.isPlaying() && analysis.hasChords())
        chordLane->repaint(); // the current chord is highlighted
    repaint (0, 0, getWidth(), 56); // time display and Live status

    if (toastUntil != 0 && juce::Time::getMillisecondCounter() > toastUntil)
    {
        toastUntil = 0;
        repaint();
    }
}

void StudioView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    if (openId.isEmpty())
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
        g.drawText ("Estúdio"_u, getLocalBounds().removeFromTop (40), juce::Justification::centredLeft);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (14.0f));
        if (awaitingRender.isNotEmpty())
        {
            g.drawFittedText ("Renderizando o click e a guia com as seções editadas… a música volta aqui em seguida."_u,
                              getLocalBounds().reduced (40), juce::Justification::centred, 2);
            return;
        }
        g.drawFittedText ("Abra um processamento na Biblioteca (ou em Resultados) para ver as pistas, ouvir os stems "
                          "juntos ou separados e mandar cada um para o Live."_u,
                          getLocalBounds().reduced (40), juce::Justification::centred, 3);
        return;
    }

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (18.0f).withStyle ("Bold"));
    g.drawText (title, titleArea.withHeight (30), juce::Justification::bottomLeft, true);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (outputInfo.isEmpty() ? subtitle : subtitle + "  ·  Saída: "_u + outputInfo,
                titleArea.withTrimmedTop (30), juce::Justification::topLeft, true);

    // Time readout between the transport and zoom buttons.
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::bold));
    g.drawText (formatTime (player.getPosition(), true) + " / " + formatTime (length, false),
                timeArea.withTrimmedLeft (10), juce::Justification::centredLeft);

    // Live connection pill (hidden when the bar is too narrow).
    if (! livePillArea.isEmpty())
    {
        auto status = live->getStatus();
        auto pill = livePillArea;
        g.setColour (Colours::panelHi);
        g.fillRoundedRectangle (pill.toFloat(), 13.0f);
        g.setColour (status == LiveBridge::Status::connected ? Colours::ok : Colours::textDim);
        g.fillEllipse (pill.toFloat().removeFromLeft (24).withSizeKeepingCentre (8, 8));
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (status == LiveBridge::Status::connected ? juce::String ("Live conectado")
                                                            : "Live desconectado"_u,
                    pill.withTrimmedLeft (22), juce::Justification::centredLeft);
    }

    // Header column background above the lanes.
    g.setColour (Colours::sidebar);
    g.fillRect (0, 56, headerWidth, rulerHeight);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.5f).withStyle ("Bold"));
    g.drawText ("PISTAS  (" + juce::String ((int) tracks.size()) + ")", 10, 56, headerWidth - 20, rulerHeight,
                juce::Justification::centredLeft);

    // Left of the chord strip: what the song is (BPM, key, meter).
    auto laneHead = juce::Rectangle<int> (0, chordLane->getY(), headerWidth, chordLane->getHeight());
    g.setColour (Colours::sidebar.darker (0.15f));
    g.fillRect (laneHead);
    g.setColour (Colours::outline);
    g.fillRect (laneHead.removeFromBottom (1));
    g.setColour (Colours::textDim);
    g.drawText ("ACORDES", laneHead.withTrimmedLeft (10).withWidth (80), juce::Justification::centredLeft);
    if (analysis.hasRhythm())
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (12.5f).withStyle ("Bold"));
        g.drawText (analysis.summary(), laneHead.withTrimmedLeft (80).withTrimmedRight (10), juce::Justification::centredRight, true);
    }
}

void StudioView::paintOverChildren (juce::Graphics& g)
{
    if (toastUntil == 0 || toast.isEmpty())
        return;
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::FontOptions (13.5f), toast, 0, 0);
    auto w = juce::jmin (getWidth() - 40, (int) ga.getBoundingBox (0, -1, true).getWidth() + 40);
    auto r = juce::Rectangle<int> ((getWidth() - w) / 2, getHeight() - 70, w, 36);
    g.setColour (toastIsError ? Colours::error.darker (0.5f) : Colours::panelHi);
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (toastIsError ? Colours::error : Colours::accent);
    g.drawRoundedRectangle (r.toFloat(), 8.0f, 1.0f);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (toast, r.reduced (14, 0), juce::Justification::centred, true);
}

void StudioView::resized()
{
    auto r = getLocalBounds();
    const bool hasContent = openId.isNotEmpty();
    for (juce::Component* c : { (juce::Component*) &playButton, (juce::Component*) &stopButton, (juce::Component*) &zoomInButton,
                                (juce::Component*) &zoomOutButton, (juce::Component*) &fitButton, (juce::Component*) &allToLiveButton,
                                (juce::Component*) &sessionButton,
                                (juce::Component*) ruler.get(), (juce::Component*) chordLane.get(),
                                (juce::Component*) &viewport, (juce::Component*) playhead.get(),
                                (juce::Component*) &hScroll })
        c->setVisible (hasContent);
    sectionLane->setVisible (hasContent && hasGrid);
    if (! hasContent)
        return;

    auto bar = r.removeFromTop (56);
    auto controls = bar.reduced (0, 13);
    constexpr int transportW = 64 + 6 + 56 + 140 + 28 + 4 + 28 + 4 + 64;
    allToLiveButton.setBounds (controls.removeFromRight (150));
    controls.removeFromRight (6);
    sessionButton.setBounds (controls.removeFromRight (136));
    controls.removeFromRight (8);
    const bool showPill = controls.getWidth() - transportW - 240 >= 130;
    livePillArea = showPill ? controls.removeFromRight (130).withSizeKeepingCentre (130, 26) : juce::Rectangle<int>();
    controls.removeFromRight (showPill ? 12 : 0);
    auto transport = controls.removeFromRight (transportW);
    titleArea = bar.withRight (transport.getX() - 12);
    playButton.setBounds (transport.removeFromLeft (64));
    transport.removeFromLeft (6);
    stopButton.setBounds (transport.removeFromLeft (56));
    timeArea = transport.removeFromLeft (140);
    zoomOutButton.setBounds (transport.removeFromLeft (28));
    transport.removeFromLeft (4);
    zoomInButton.setBounds (transport.removeFromLeft (28));
    transport.removeFromLeft (4);
    fitButton.setBounds (transport.removeFromLeft (64));

    auto rulerRow = r.removeFromTop (rulerHeight);
    ruler->setBounds (rulerRow.withTrimmedLeft (headerWidth));
    chordLane->setBounds (r.removeFromTop (ChordLane::height).withTrimmedLeft (headerWidth));
    if (hasGrid)
        sectionLane->setBounds (r.removeFromTop (SectionLane::height).withTrimmedRight (viewport.getScrollBarThickness()));
    hScroll.setBounds (r.removeFromBottom (10).withTrimmedLeft (headerWidth));
    viewport.setBounds (r);
    playhead->setBounds (r.withTrimmedLeft (headerWidth).withTrimmedRight (viewport.getScrollBarThickness()));

    auto w = viewport.getWidth() - viewport.getScrollBarThickness();
    int y = 0;
    for (auto* row : rows)
    {
        auto& t = row->track();
        auto h = t.isPitched() ? 150 : t.isMidi ? 22 + 14 * juce::jmax (4, (int) t.pitches.size()) : 76;
        row->setBounds (0, y, w, h);
        y += h;
    }
    stack.setSize (w, juce::jmax (y, 1));

    if (fxEditor != nullptr)
    {
        auto area = getLocalBounds().withTrimmedTop (56 + rulerHeight);
        fxEditor->setBounds (area.withSizeKeepingCentre (juce::jmin (area.getWidth() - 20, LaneFxEditor::preferredWidth),
                                                         juce::jmin (area.getHeight() - 10, LaneFxEditor::preferredHeight))
                                 .withY (area.getY() + 6));
        fxEditor->toFront (false);
    }

    if (fitPending && length > 0 && w > headerWidth)
    {
        pixelsPerSecond = (double) (w - headerWidth) / (length * 1.02);
        viewStart = 0.0;
        fitPending = false;
    }
    updateScrollBar();
}

} // namespace sonidus
