#include "LibraryPanel.h"
#include "I18n.h"

namespace sonidus
{

class LibraryPanel::Row : public juce::Component
{
public:
    Row (LibraryPanel& p, const HistoryEntry& e, bool child) : panel (p), entry (e), isChild (child)
    {
        openButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
        openButton.onClick = [this] { if (panel.onOpen) panel.onOpen (entry.id); };
        if (entry.isScore())
        {
            openButton.setButtonText (tr ("Open sheet music"));
            openButton.setTooltip (tr ("Opens in the Windows sheet-music app (MuseScore, Finale, Sibelius...)"));
            openButton.onClick = [this]
            {
                for (auto& o : entry.outputs)
                    if (o.kind == "score" && panel.onOpenScore)
                        return panel.onOpenScore (o.file);
            };
        }
        else if (hasMidi (p.history, entry, child))
        {
            scoreButton.setColour (juce::TextButton::buttonColourId, Colours::panelHi);
            scoreButton.setTooltip (child ? tr ("Sheet music for this MIDI")
                                          : tr ("Sheet music for the song: one staff for each transcribed MIDI"));
            scoreButton.onClick = [this] { if (panel.onMakeScore) panel.onMakeScore (entry.id); };
            addAndMakeVisible (scoreButton);
        }
        folderButton.onClick = [this]
        {
            auto f = entry.folder();
            if (f.isDirectory())
                f.startAsProcess();
        };
        deleteButton.onClick = [this] { panel.askDelete (entry, &deleteButton); };
        for (auto* b : { &folderButton, &deleteButton })
            b->setColour (juce::TextButton::buttonColourId, Colours::panelHi);
        deleteButton.setTooltip (tr ("Remove from the library or delete the files"));
        addAndMakeVisible (openButton);
        addAndMakeVisible (folderButton);
        addAndMakeVisible (deleteButton);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f).withTrimmedLeft (isChild ? 34.0f : 0.0f);
        g.setColour (isChild ? Colours::panel.darker (0.15f) : Colours::panel);
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (entry.isTranscription() ? Colours::midi : Colours::accent);
        g.fillRoundedRectangle (r.withWidth (4.0f).reduced (0.0f, 9.0f), 2.0f);

        auto text = getLocalBounds().reduced (16, 10).withTrimmedLeft (isChild ? 34 : 0)
                        .withTrimmedRight (scoreButton.isVisible() ? 372 : 280);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
        auto heading = isChild ? "↳ "_u + entry.typeLabel() : entry.title;
        g.drawText (heading, text.removeFromTop (20), juce::Justification::centredLeft, true);

        int audio = 0, midi = 0;
        for (auto& o : entry.outputs)
            if (o.kind == "midi" || o.kind == "audio")
                (o.kind == "midi" ? midi : audio)++;
        juce::StringArray parts;
        if (! isChild)
            parts.add (entry.typeLabel());
        parts.add (juce::Time ((juce::int64) (entry.finished * 1000.0)).formatted ("%d/%m/%Y %H:%M"));
        if (audio > 0)
            parts.add (juce::String (audio) + (audio == 1 ? tr (" audio file") : tr (" audio files")));
        if (midi > 0)
            parts.add (juce::String (midi) + " MIDI");
        auto preset = entry.options.getProperty ("preset", "").toString();
        if (preset.isNotEmpty())
            parts.add (preset == "full6" ? "6 stems" : preset == "full6_bv" ? tr ("6 stems + backing vocals")
                       : preset == "fast4" ? "4 stems" : preset == "vocals2" ? "voz/playback" : preset);
        if ((bool) entry.options.getProperty ("imported", false))
            parts.add ("importado");

        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (parts.joinIntoString ("  ·  "_u), text.removeFromTop (20), juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 0);
        auto buttons = r.withSizeKeepingCentre (r.getWidth(), 30).removeFromRight (262);
        if (scoreButton.isVisible())
            scoreButton.setBounds (buttons.withWidth (84).translated (-92, 0));
        openButton.setBounds (buttons.removeFromLeft (110));
        buttons.removeFromLeft (8);
        folderButton.setBounds (buttons.removeFromLeft (64));
        buttons.removeFromLeft (8);
        deleteButton.setBounds (buttons);
    }

private:
    static bool hasMidi (const HistoryStore& h, const HistoryEntry& e, bool child)
    {
        for (auto& o : e.outputs)
            if (o.kind == "midi")
                return true;
        if (! child)
            for (auto* c : h.childrenOf (e.id))
                for (auto& o : c->outputs)
                    if (o.kind == "midi")
                        return true;
        return false;
    }

    LibraryPanel& panel;
    HistoryEntry entry; // a copy: the store may reload while this row is on screen
    bool isChild;
    juce::TextButton openButton { tr ("Open in Studio") }, folderButton { tr ("Folder") }, deleteButton { tr ("Delete") },
        scoreButton { tr ("Sheet music") };
};

//==============================================================================
LibraryPanel::LibraryPanel (HistoryStore& h) : history (h)
{
    search.setTextToShowWhenEmpty (tr ("Search a song…"), Colours::textDim);
    search.setFont (juce::FontOptions (14.0f));
    search.setIndents (10, 7);
    search.onTextChange = [this] { rebuild(); };
    addAndMakeVisible (search);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    history.addChangeListener (this);
    rebuild();
}

LibraryPanel::~LibraryPanel()
{
    history.removeChangeListener (this);
}

void LibraryPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuild();
}

void LibraryPanel::rebuild()
{
    rows.clear();
    auto query = search.getText().trim();
    auto all = history.getEntries();

    shownCount = 0;
    for (auto* e : all)
    {
        if (e->isDerived() && history.find (e->parent) != nullptr)
            continue; // listed under its parent
        auto children = history.childrenOf (e->id);
        if (query.isNotEmpty() && ! e->title.containsIgnoreCase (query))
            continue;
        content.addAndMakeVisible (rows.add (new Row (*this, *e, false)));
        ++shownCount;
        for (auto* c : children)
        {
            content.addAndMakeVisible (rows.add (new Row (*this, *c, true)));
            for (auto* gc : history.childrenOf (c->id))
                content.addAndMakeVisible (rows.add (new Row (*this, *gc, true)));
        }
    }
    resized();
    repaint();
}

void LibraryPanel::askDelete (const HistoryEntry& entry, juce::Component* anchor)
{
    juce::PopupMenu menu;
    menu.addItem (1, tr ("Remove from the library (keep the files)"));
    menu.addItem (2, tr ("Also delete the files from disk…"));

    juce::Component::SafePointer<LibraryPanel> safe (this);
    auto id = entry.id;
    auto title = entry.title;
    auto children = history.childrenOf (id).size();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor), [safe, id, title, children] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;
        if (choice == 1)
        {
            if (safe->onBeforeDelete)
                safe->onBeforeDelete (id);
            safe->history.remove (id, false);
            return;
        }
        auto message = tr ("The files of \"") + title + tr ("\" will be deleted from disk")
                       + (children > 0 ? tr (" (including the derived MIDI and pieces).") : juce::String ("."))
                       + tr ("\nThis cannot be undone.");
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, tr ("Delete files?"), message,
                                            tr ("Delete"), tr ("Cancel"), safe.getComponent(),
                                            juce::ModalCallbackFunction::create ([safe, id] (int result)
                                            {
                                                if (safe == nullptr || result != 1)
                                                    return;
                                                if (safe->onBeforeDelete)
                                                    safe->onBeforeDelete (id);
                                                safe->history.remove (id, true);
                                            }));
    });
}

void LibraryPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (34);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f).withStyle ("Bold"));
    g.drawText (tr ("Library"), head, juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (juce::String (shownCount) + (shownCount == 1 ? tr (" processed song") : tr (" processed songs")),
                r.removeFromTop (20), juce::Justification::centredLeft);

    if (rows.isEmpty())
    {
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText (search.getText().isEmpty()
                              ? tr ("Nothing processed yet. Separate a song or convert a drum track and it shows up here.")
                              : tr ("No songs found."),
                          getLocalBounds().withTrimmedTop (110).reduced (40), juce::Justification::centredTop, 2);
    }
}

void LibraryPanel::resized()
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (34);
    search.setBounds (head.removeFromRight (juce::jmin (300, head.getWidth() / 2)).reduced (0, 1));
    r.removeFromTop (34);
    viewport.setBounds (r);

    auto w = r.getWidth() - viewport.getScrollBarThickness() - 2;
    int y = 0;
    for (auto* row : rows)
    {
        row->setBounds (0, y, w, 62);
        y += 62 + 8;
    }
    content.setSize (w, juce::jmax (1, y));
}

} // namespace sonidus
