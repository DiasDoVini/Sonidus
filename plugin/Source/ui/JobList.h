#pragma once

#include "Session.h"
#include "SonidusLookAndFeel.h"

namespace sonidus
{

/** A result file. Drag it onto a Live track (or Explorer); double-click shows it in Explorer. */
class OutputChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    OutputChip (juce::String label, juce::Array<juce::File> files, juce::Colour colour, bool isAll = false);

    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    int getIdealWidth() const;

    /** True while an external drag is running; the list must not delete chips then. */
    static inline std::atomic<bool> dragInProgress { false };

private:
    juce::String label;
    juce::Array<juce::File> files;
    juce::Colour colour;
    bool isAll;
    bool dragging = false;
};

class JobRow : public juce::Component
{
public:
    JobRow (Session& session, const JobState& job, std::function<void (const juce::String&, const juce::File&)> openStudio);

    /** Same structure (status + outputs) as the row was built for, so it can just repaint. */
    bool canUpdateInPlace (const JobState& j) const;
    void update (const JobState& j);
    const juce::String& getLocalId() const { return job.localId; }

    void paint (juce::Graphics&) override;
    void resized() override;
    int getIdealHeight (int width) const;

private:
    void layoutChips (juce::Rectangle<int> area, bool apply, int& usedHeight) const;

    Session& session;
    JobState job;
    std::function<void (const juce::String&, const juce::File&)> openStudio;
    juce::TextButton cancelButton { "Cancelar" }, folderButton { "Abrir pasta" }, removeButton { "X" },
        studioButton { "Estúdio"_u };
    juce::OwnedArray<OutputChip> chips;
};

class JobList : public juce::Component, private juce::Timer
{
public:
    explicit JobList (Session&);

    /** Opens a finished job in the Studio: by its engine id (= library id), or by one of its files when the
        id isn't in the library (results from before the library existed). */
    std::function<void (const juce::String& id, const juce::File& anyOutput)> onOpenStudio;
    /** Optional: only jobs it returns true for are listed. */
    std::function<bool (const JobState&)> filter;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuild();

    Session& session;
    int lastVersion = -1;
    std::vector<JobState> jobs;

    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<JobRow> rows;
    juce::TextButton clearButton { "Limpar concluídos"_u };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JobList)
};

} // namespace sonidus
