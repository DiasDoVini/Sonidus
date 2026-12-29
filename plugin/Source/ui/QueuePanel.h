#pragma once

#include "../Session.h"
#include "I18n.h"
#include "Widgets.h"

namespace sonidus
{

/** A song picked for the queue but not started yet. */
class StagedRow : public juce::Component
{
public:
    StagedRow();
    void set (int index, const juce::File& file, double seconds, bool first, bool last);
    std::function<void (int delta)> onMove;
    std::function<void()> onRemove;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int height = 32;

private:
    int index = 0;
    juce::File file;
    double seconds = 0;
    juce::TextButton up, down, remove;
};

/** One song in the queue: its steps, progress, and what can be done with it. */
class SongRow : public juce::Component, public juce::TooltipClient
{
public:
    explicit SongRow (Session&);

    void update (const BatchSong&, const std::vector<JobState>& jobs, const SpeedTable&, bool first, bool last);
    const juce::String& getSongId() const { return song.id; }

    std::function<void (const juce::String& entryId, const juce::File& anyOutput)> onOpenStudio;

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::String getTooltip() override;

    static constexpr int height = 96;

private:
    struct Pill
    {
        juce::Rectangle<int> area;
        juce::String text, tooltip;
        Chip::Style style;
    };

    Session& session;
    BatchSong song;
    SongProgress progress;
    juce::String statusText;
    std::vector<Pill> pills;
    juce::TextButton up, down, cancel { tr ("Cancel") }, retry { tr ("Try again") }, studio { tr ("Studio") }, folder, remove;
};

/** The Fila page's queue: add many songs (multi-select, folders, drag & drop), choose what to do with each, and
    follow them grouped per song. The results list (JobList) sits under it. */
class QueuePanel : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    QueuePanel (Session&, juce::var& settings);
    ~QueuePanel() override;

    std::function<void (const juce::String& entryId, const juce::File& anyOutput)> onOpenStudio;
    /** Called when the height it wants changes (songs added or finished...). */
    std::function<void()> onLayoutChanged;

    /** Adds songs to the list to process (dropped on Home / the separation page, or chosen). */
    void addFiles (const juce::Array<juce::File>&);
    void chooseFiles (bool folders);

    /** Height for the add bar, the songs to add and the queue, at most `maxHeight`. */
    int getPreferredHeight (int maxHeight) const;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void rebuildStaged();
    void refreshQueue();
    void refreshStepChips();
    void start();

    Session& session;
    juce::var& settings;

    struct Staged { juce::File file; double seconds; };
    std::vector<Staged> staged;
    juce::Viewport stagedView;
    juce::Component stagedContent;
    juce::OwnedArray<StagedRow> stagedRows;

    juce::TextButton addFilesButton { tr ("Songs…") }, addFolderButton { tr ("Folder…") }, clearStagedButton { tr ("Clear") },
        startButton { tr ("Process") };
    juce::ComboBox modelBox;
    juce::StringArray modelIds;
    juce::OwnedArray<Chip> stepChips;

    juce::TextButton clearDoneButton { tr ("Clear finished jobs") }, cancelAllButton { tr ("Cancel all") };
    juce::Viewport queueView;
    juce::Component queueContent;
    juce::OwnedArray<SongRow> songRows;
    juce::String queueSummary;
    int lastVersion = -1, lastWanted = -1;

    juce::Rectangle<int> addCard, queueHeader;
    bool dragOver = false;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QueuePanel)
};

} // namespace sonidus
