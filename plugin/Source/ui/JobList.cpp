#include "JobList.h"

namespace sonidus
{

//==============================================================================
OutputChip::OutputChip (juce::String l, juce::Array<juce::File> f, juce::Colour c, bool all)
    : label (std::move (l)), files (std::move (f)), colour (c), isAll (all)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setTooltip (isAll ? "Arraste todos para o Live — uma faixa por arquivo"_u
                      : "Arraste para uma faixa do Live  ·  duplo clique mostra no Explorer"_u);
}

int OutputChip::getIdealWidth() const
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::FontOptions (13.0f), label, 0, 0);
    return (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth()) + 34;
}

void OutputChip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    auto hover = isMouseOver();
    g.setColour (isAll ? Colours::accentDim.withAlpha (hover ? 0.9f : 0.6f) : Colours::panelHi.brighter (hover ? 0.08f : 0.0f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (colour.withAlpha (hover ? 1.0f : 0.7f));
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);

    // Grip dots signal "draggable".
    g.setColour (colour);
    auto dots = r.removeFromLeft (20.0f);
    for (int i = 0; i < 3; ++i)
        g.fillEllipse (dots.getCentreX() - 1.5f, dots.getCentreY() - 5.0f + (float) i * 4.0f, 3.0f, 3.0f);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (label, r.withTrimmedRight (10.0f), juce::Justification::centredLeft, true);
}

void OutputChip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 4)
        return;

    juce::StringArray paths;
    for (auto& f : files)
        if (f.existsAsFile())
            paths.add (f.getFullPathName());
    if (paths.isEmpty())
        return;

    dragging = true;
    dragInProgress = true;
    juce::Component::SafePointer<OutputChip> safe (this);
    juce::DragAndDropContainer::performExternalDragDropOfFiles (paths, false, this, [safe]
    {
        dragInProgress = false;
        if (safe != nullptr)
            safe->dragging = false;
    });
}

void OutputChip::mouseDoubleClick (const juce::MouseEvent&)
{
    if (! files.isEmpty())
        files.getFirst().revealToUser();
}

//==============================================================================
static juce::Colour colourFor (const JobOutput& o)
{
    if (o.kind == "midi")
        return Colours::midi;
    if (o.kind == "score")
        return Colours::ok;
    return Colours::accent;
}

JobRow::JobRow (Session& s, const JobState& j, std::function<void (const juce::String&, const juce::File&)> open)
    : session (s), job (j), openStudio (std::move (open))
{
    cancelButton.onClick = [this] { session.cancel (job.localId); };
    folderButton.onClick = [this]
    {
        auto folder = job.outputFolder();
        if (folder.isDirectory())
            folder.startAsProcess();
    };
    removeButton.setTooltip ("Remover da lista (os arquivos continuam no disco)"_u);
    removeButton.onClick = [this]
    {
        auto id = job.localId;
        auto* sess = &session;
        // Removing deletes this row; do it after the click handler returns.
        juce::MessageManager::callAsync ([sess, id] { sess->remove (id); });
    };

    if (job.isActive())
        addAndMakeVisible (cancelButton);
    else
        addAndMakeVisible (removeButton);

    if (job.status == "done" && ! job.outputs.empty())
    {
        addAndMakeVisible (folderButton);
        if (openStudio)
        {
            studioButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
            studioButton.setTooltip ("Ver as pistas, ouvir e mandar para o Live"_u);
            studioButton.onClick = [this] { openStudio (job.engineId, job.outputs.empty() ? juce::File() : job.outputs.front().file); };
            if (job.type == "midi2sheet") // the editor opens a .musicxml in the score app instead of the Studio
            {
                studioButton.setButtonText ("Abrir");
                studioButton.setTooltip ("Abre a partitura no app padrão (MuseScore, Finale, Sibelius...)"_u);
            }
            addAndMakeVisible (studioButton);
        }
        juce::Array<juce::File> all;
        for (auto& o : job.outputs)
        {
            all.add (o.file);
            auto* chip = chips.add (new OutputChip (o.kind == "midi" ? "MIDI  " + o.name : o.name,
                                                    juce::Array<juce::File> { o.file }, colourFor (o)));
            addAndMakeVisible (chip);
        }
        if (job.outputs.size() > 1)
            addAndMakeVisible (chips.add (new OutputChip ("Todos (" + juce::String ((int) all.size()) + ")",
                                                          all, Colours::accent, true)));
    }

    for (auto* b : { &cancelButton, &folderButton, &removeButton })
        b->setColour (juce::TextButton::buttonColourId, Colours::panelHi);
}

bool JobRow::canUpdateInPlace (const JobState& j) const
{
    return j.localId == job.localId && j.status == job.status && j.outputs.size() == job.outputs.size();
}

void JobRow::update (const JobState& j)
{
    job = j;
    repaint();
}

void JobRow::layoutChips (juce::Rectangle<int> area, bool apply, int& usedHeight) const
{
    constexpr int chipH = 26, gap = 6;
    int x = area.getX(), y = area.getY();
    for (auto* c : chips)
    {
        auto w = juce::jmin (c->getIdealWidth(), area.getWidth());
        if (x + w > area.getRight() && x > area.getX())
        {
            x = area.getX();
            y += chipH + gap;
        }
        if (apply)
            c->setBounds (x, y, w, chipH);
        x += w + gap;
    }
    usedHeight = chips.isEmpty() ? 0 : (y - area.getY()) + chipH;
}

int JobRow::getIdealHeight (int width) const
{
    int chipsH = 0;
    layoutChips ({ 14, 0, width - 28, 1000 }, false, chipsH);
    auto h = 14 + 20 + 6 + 18 + 12;
    if (job.isActive())
        h += 12;
    if (chipsH > 0)
        h += chipsH + 10;
    return h;
}

void JobRow::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (r, 10.0f);

    auto statusColour = job.status == "done"    ? Colours::ok
                      : job.status == "error"   ? Colours::error
                      : job.status == "cancelled" ? Colours::textDim
                                                  : Colours::warn;
    g.setColour (statusColour);
    g.fillRoundedRectangle (r.withWidth (4.0f).reduced (0.0f, 10.0f), 2.0f);

    auto area = getLocalBounds().reduced (14, 14);
    auto titleRow = area.removeFromTop (20);
    titleRow.removeFromRight (job.status == "done" ? 300 : 110);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
    g.drawText (job.title, titleRow, juce::Justification::centredLeft, true);

    area.removeFromTop (6);
    auto msgRow = area.removeFromTop (18);
    g.setColour (job.status == "error" ? Colours::error : Colours::textDim);
    g.setFont (juce::FontOptions (13.0f));
    auto msg = job.status == "error" ? job.error.isNotEmpty() ? job.error : job.message : job.message;
    if (job.isActive() && job.status == "running")
        msg += "  ·  "_u + juce::String (juce::roundToInt (job.progress * 100.0f)) + "%";
    g.drawText (msg, msgRow, juce::Justification::centredLeft, true);

    if (job.isActive())
    {
        area.removeFromTop (6);
        auto bar = area.removeFromTop (6).toFloat();
        g.setColour (Colours::panelHi);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (Colours::accent);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * job.progress)), 3.0f);
    }
}

void JobRow::resized()
{
    auto area = getLocalBounds().reduced (14, 14);
    auto titleRow = area.removeFromTop (22).translated (0, -1);
    if (job.isActive())
        cancelButton.setBounds (titleRow.removeFromRight (90));
    else
        removeButton.setBounds (titleRow.removeFromRight (26));
    if (folderButton.isVisible())
    {
        titleRow.removeFromRight (8);
        folderButton.setBounds (titleRow.removeFromRight (100));
    }
    if (studioButton.isVisible())
    {
        titleRow.removeFromRight (8);
        studioButton.setBounds (titleRow.removeFromRight (80));
    }

    int used = 0;
    auto chipsArea = getLocalBounds().reduced (14, 0).withTrimmedTop (14 + 20 + 6 + 18 + 12);
    layoutChips (chipsArea, true, used);
}

//==============================================================================
JobList::JobList (Session& s) : session (s)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    clearButton.onClick = [this] { session.clearFinished(); };
    clearButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
    addAndMakeVisible (clearButton);

    startTimerHz (8);
    rebuild();
}

void JobList::timerCallback()
{
    if (session.getVersion() == lastVersion || OutputChip::dragInProgress)
        return;
    rebuild();
}

void JobList::rebuild()
{
    lastVersion = session.getVersion();
    jobs = session.snapshot();
    if (filter)
        jobs.erase (std::remove_if (jobs.begin(), jobs.end(), [this] (const JobState& j) { return ! filter (j); }), jobs.end());

    // Cheap path: same jobs in the same states, only progress/message moved.
    bool sameStructure = (int) jobs.size() == rows.size();
    for (int i = 0; sameStructure && i < rows.size(); ++i)
        sameStructure = rows[i]->canUpdateInPlace (jobs[(size_t) i]);

    if (sameStructure)
    {
        for (int i = 0; i < rows.size(); ++i)
            rows[i]->update (jobs[(size_t) i]);
        return;
    }

    rows.clear();
    for (auto& j : jobs)
        content.addAndMakeVisible (rows.add (new JobRow (session, j, [this] (const juce::String& id, const juce::File& f)
        {
            if (onOpenStudio)
                onOpenStudio (id, f);
        })));
    clearButton.setEnabled (std::any_of (jobs.begin(), jobs.end(), [] (const JobState& j) { return ! j.isActive(); }));
    resized();
    repaint();
}

void JobList::paint (juce::Graphics& g)
{
    auto header = getLocalBounds().removeFromTop (30);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.5f).withStyle ("Bold"));
    g.drawText ("RESULTADOS", header, juce::Justification::centredLeft);

    if (jobs.empty())
    {
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText ("Os arquivos gerados aparecem aqui. Arraste-os direto para as faixas do Live."_u,
                          getLocalBounds().withTrimmedTop (30).reduced (20), juce::Justification::centred, 2);
    }
}

void JobList::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (30);
    clearButton.setBounds (header.removeFromRight (140).reduced (0, 2));
    r.removeFromTop (4);
    viewport.setBounds (r);

    auto w = r.getWidth() - viewport.getScrollBarThickness() - 2;
    int y = 0;
    for (auto* row : rows)
    {
        auto h = row->getIdealHeight (w);
        row->setBounds (0, y, w, h);
        y += h + 8;
    }
    content.setSize (w, juce::jmax (y, 1));
}

} // namespace sonidus
