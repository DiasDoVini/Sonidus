#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "History.h"
#include "Session.h"
#include "Widgets.h"

namespace sonidus
{

/** Início: a big drop target to start a new song, and the recent songs as cards (with what was already done
    to each). Processing jobs show up first, with their progress. */
class HomeView : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    HomeView (HistoryStore&, Session&, juce::var& settings);
    ~HomeView() override;

    /** A file was dropped / chosen: separate it with `preset` (engine id). */
    std::function<void (const juce::File&, const juce::String& preset)> onNewSong;
    std::function<void (const juce::String& entryId)> onOpenSong;
    std::function<void (const juce::String& actionId, const juce::File&)> onOpenTool;
    std::function<void()> onOpenLibrary, onOpenQueue, onSearch;
    std::function<void (const juce::String& entryId, juce::Component* anchor)> onSongMenu;

    /** Opens the file chooser (Ctrl+O). */
    void chooseFile();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Hero;
    class SongCard;
    class SearchBox;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    void layoutCards();

    HistoryStore& history;
    Session& session;
    juce::var& settings;

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnails { 48 };

    std::unique_ptr<Hero> hero;
    std::unique_ptr<SearchBox> search;
    juce::TextButton libraryLink;
    juce::Viewport viewport;
    juce::Component grid;
    juce::OwnedArray<SongCard> cards;
    int lastSessionVersion = -1, songCount = 0;
    juce::Rectangle<int> recentHeader;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HomeView)
};

} // namespace sonidus
