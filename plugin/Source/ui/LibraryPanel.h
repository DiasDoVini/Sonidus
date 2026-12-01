#pragma once

#include "History.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** Every finished separation / transcription, newest first: open in the Studio, show the folder, delete. */
class LibraryPanel : public juce::Component, private juce::ChangeListener
{
public:
    explicit LibraryPanel (HistoryStore&);
    ~LibraryPanel() override;

    std::function<void (const juce::String& entryId)> onOpen;
    /** Called before an entry is deleted, so whoever is playing its files can let go of them. */
    std::function<void (const juce::String& entryId)> onBeforeDelete;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Row;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void rebuild();
    void askDelete (const HistoryEntry&, juce::Component* anchor);

    HistoryStore& history;
    juce::TextEditor search;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<Row> rows;
    int shownCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryPanel)
};

} // namespace sonidus
