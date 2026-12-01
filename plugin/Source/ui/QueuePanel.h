#pragma once

#include "../Session.h"
#include "SonidusLookAndFeel.h"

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

private:
    int index = 0;
    juce::File file;
    double seconds = 0;
    juce::TextButton up { "↑"_u }, down { "↓"_u }, remove { "X" };
};

/** One song in the queue: its steps, progress, and what can be done with it. */
class SongRow : public juce::Component, public juce::TooltipClient
{
public:
    explicit SongRow (Session&);

    void update (const BatchSong&, const std::map<juce::String, JobState>& jobsById, const SpeedTable&, bool first, bool last);
    const juce::String& getSongId() const { return song.id; }

    std::function<void (const juce::String& entryId, const juce::File& anyOutput)> onOpenStudio;

    void paint (juce::Graphics&) override;
    void resized() override;
    juce::String getTooltip() override;

    static constexpr int height = 78;

private:
    struct Pill
    {
        juce::Rectangle<int> area;
        juce::String text, tooltip;
        juce::Colour colour;
        bool filled;
    };

    Session& session;
    BatchSong song;
    juce::String state, statusText;
    float fraction = 0.0f;
    double remaining = 0;
    std::vector<Pill> pills;
    juce::TextButton up { "↑"_u }, down { "↓"_u }, cancel { "Cancelar" }, retry { "Tentar de novo" },
        studio { "Estúdio"_u }, folder { "Pasta" }, remove { "X" };
};

/** Tool: process many songs at once. Pick songs, pick a chain (separate + follow-ups), follow the queue. */
class QueuePanel : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    QueuePanel (Session&, juce::var& settings);
    ~QueuePanel() override;

    std::function<void (const juce::String& entryId, const juce::File& anyOutput)> onOpenStudio;

    /** Adds songs to the list to process (e.g. several dropped on the separation tool). */
    void addFiles (const juce::Array<juce::File>&);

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
    void applyPreset (const juce::String& presetId);
    void syncPresetToToggles();
    void saveChoices();
    void start();
    std::vector<ChainStep> buildChain() const;
    void chooseFiles (bool folders);

    Session& session;
    juce::var& settings;

    struct Staged { juce::File file; double seconds; };
    std::vector<Staged> staged;
    juce::Viewport stagedView;
    juce::Component stagedContent;
    juce::OwnedArray<StagedRow> stagedRows;
    juce::TextButton addFilesButton { "+ Músicas…"_u }, addFolderButton { "+ Pasta…"_u }, clearStagedButton { "Limpar" };

    juce::Label modelLabel, presetLabel;
    juce::ComboBox modelBox, presetBox;
    juce::OwnedArray<juce::ToggleButton> stepToggles;
    juce::TextButton startButton { "Processar" };

    juce::TextButton clearDoneButton { "Limpar concluídas"_u }, cancelAllButton { "Cancelar tudo" };
    juce::Viewport queueView;
    juce::Component queueContent;
    juce::OwnedArray<SongRow> songRows;
    juce::String queueSummary;
    int lastVersion = -1;

    juce::Rectangle<int> stagedArea, chainArea, queueHeaderArea;
    bool dragOver = false;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QueuePanel)
};

} // namespace sonidus
