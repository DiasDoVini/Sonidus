#pragma once

#include "PluginProcessor.h"
#include "ui/DrumsPanel.h"
#include "ui/NotesPanel.h"
#include "ui/JobList.h"
#include "ui/LibraryPanel.h"
#include "ui/StudioView.h"
#include "StandaloneAudio.h"
#include "ui/SeparatePanel.h"
#include "ui/SonidusLookAndFeel.h"
#include "ui/Actions.h"
#include "ui/ActionsPanel.h"
#include "ui/CommandPalette.h"
#include "ui/HomeView.h"
#include "ui/NavRail.h"
#include "ui/QueueDock.h"
#include "ui/QueuePanel.h"
#include "ui/ToolsView.h"

/** The window: a navigation rail (Início, Biblioteca, Estúdio, Fila, Ferramentas), the page, and the queue /
    status bar at the bottom. Every tool is an Action (ui/Actions.h): it has a page in Ferramentas and/or shows
    up in the Estúdio for the open song or the selected lane. */
class SonidusEditor : public juce::AudioProcessorEditor,
                      public sonidus::ActionHost,
                      private juce::Timer,
                      private juce::AsyncUpdater,
                      private juce::ChangeListener
{
public:
    explicit SonidusEditor (SonidusProcessor&);
    ~SonidusEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // ActionHost
    void submit (const juce::String& type, const juce::File& input, const juce::var& options) override;
    void openPage (const juce::String& actionId, const juce::File& file = {}) override;
    void openSong (const juce::String& entryId) override;
    void notify (const juce::String& message, bool isError = false) override;
    juce::var& getSettings() override { return sonidusProcessor.getUiSettings(); }
    double getHostBpm() override { return sonidusProcessor.getHostBpm(); }
    sonidus::HistoryStore& getHistory() override { return *history; }
    sonidus::Session& getSession() override { return sonidusProcessor.getSession(); }
    sonidus::StudioView& getStudio() override { return studioView; }

private:
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    /** "home" | "library" | "studio" | "queue" | "tools" | "tool" (the page of toolId). */
    void selectPage (const juce::String& page, bool remember = true);
    void goBack();
    void openResult (const juce::String& entryId, const juce::File& anyOutput = {});
    void refreshOutputs();

    sonidus::ActionContext currentContext() const;
    void runAction (const juce::String& id, bool asSuggestion = false);
    void showLaneMenu (int track, juce::Component* anchor);
    void showSongMenu (const juce::String& entryId, juce::Component* anchor);
    void showSettingsMenu (juce::Component* anchor);
    void openPalette();
    bool inspectorCollapsed() const;
    juce::StringArray dismissedForOpenSong() const;

    SonidusProcessor& sonidusProcessor;
    sonidus::SonidusLookAndFeel lookAndFeel; // declared first: must outlive every child component
    juce::TooltipWindow tooltips { this, 600 };

    juce::SharedResourcePointer<sonidus::HistoryStore> history; // before the panels that list it
    sonidus::SeparatePanel separatePanel;
    sonidus::DrumsPanel drumsPanel;
    sonidus::NotesPanel notesPanel;
    sonidus::JobList jobList;
    sonidus::QueuePanel queuePanel; // the Fila page: many songs, grouped per song
    sonidus::LibraryPanel libraryPanel;
    sonidus::StudioView studioView;

    sonidus::ActionRegistry actions;
    sonidus::NavRail rail;
    sonidus::HomeView home;
    sonidus::ToolsView toolsView;
    sonidus::ActionsPanel actionsPanel;
    sonidus::QueueDock dock;
    juce::TextButton backButton, studioEmptyButton;
    sonidus::CommandPalette palette;
    sonidus::ShortcutsSheet shortcutsSheet;

    juce::String page, toolId, previousPage;
    juce::StringArray dismissedSuggestions; // "<songId>/<actionId>"
    int inspectorPreference = -1;           // -1 auto (collapses in small windows), 0 open, 1 collapsed

    // Standalone only: where the Studio preview plays.
    std::vector<sonidus::AudioOutputChoice> outputChoices;

    juce::String toast;
    bool toastIsError = false;
    juce::uint32 toastUntil = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SonidusEditor)
};
