#pragma once

#include "PluginProcessor.h"
#include "ui/DrumsPanel.h"
#include "ui/ClickPanel.h"
#include "ui/ExportPanel.h"
#include "ui/NotesPanel.h"
#include "ui/JobList.h"
#include "ui/LibraryPanel.h"
#include "ui/StudioView.h"
#include "StandaloneAudio.h"
#include "ui/SeparatePanel.h"
#include "ui/SonidusLookAndFeel.h"

class SonidusEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SonidusEditor (SonidusProcessor&);
    ~SonidusEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    struct Tool
    {
        juce::String name;
        juce::Component* panel; // nullptr = coming soon
        bool fullPage = false;  // takes the whole area (no results list below)
    };

    static constexpr int firstComingSoon = 7;

    void timerCallback() override;
    void selectTool (int index);
    void submit (const juce::String& type, const juce::File& input, const juce::var& options);
    void openInStudio (const juce::String& entryId, const juce::File& anyOutput = {});
    void refreshOutputs();
    void sendExportToLive (const sonidus::JobState&);

    SonidusProcessor& sonidusProcessor;
    sonidus::SonidusLookAndFeel lookAndFeel; // declared first: must outlive every child component
    juce::TooltipWindow tooltips { this, 600 };

    juce::SharedResourcePointer<sonidus::HistoryStore> history; // before the panels that list it
    sonidus::SeparatePanel separatePanel;
    sonidus::DrumsPanel drumsPanel;
    sonidus::NotesPanel notesPanel;
    sonidus::JobList jobList;
    sonidus::LibraryPanel libraryPanel;
    sonidus::StudioView studioView;
    sonidus::ClickPanel clickPanel;
    sonidus::ExportPanel exportPanel;
    juce::SharedResourcePointer<sonidus::LiveBridge> live;
    std::set<juce::String> runningExports; // Exportar VS jobs with the Live target, seen while running

    std::vector<Tool> tools;
    juce::OwnedArray<juce::TextButton> toolButtons;
    int currentTool = 0;

    // Standalone only: where the Studio preview plays.
    juce::ComboBox outputSelector;
    std::vector<sonidus::AudioOutputChoice> outputChoices;

    juce::String statusText, statusDetail;
    juce::Colour statusColour;
    juce::Rectangle<int> statusArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SonidusEditor)
};
