#pragma once

#include "EngineClient.h"
#include <map>

namespace sonidus
{

/** One step of a processing chain: an engine job type, its options and what it runs on.

    `input` picks the file the job gets:
      - empty: the song itself;
      - otherwise output names of the steps before it, "|"-separated alternatives tried in order
        (e.g. "Drums", or "Piano|Keys"). A name matches an output called exactly that, or "<name> (...)".
    A step whose input can't be found (the separation dropped that stem because it was silent, or the model
    has no such stem) is skipped, not failed. New job types plug in by adding a row to followUpSteps(). */
struct ChainStep
{
    juce::String type;
    juce::String input;
    juce::String label; // short, for the queue ("Bateria", "Teclado", ...)
    juce::var options;

    juce::var toVar() const;
    static ChainStep fromVar (const juce::var&);
};

/** A follow-up the queue offers after the separation. */
struct StepTemplate
{
    juce::String id;          // stable, saved in the settings
    juce::String name;        // checkbox text
    juce::String description; // tooltip
    juce::String type, input, label;
    /** Builds the options from the UI settings (same defaults as the tool's own panel). */
    std::function<juce::var (const juce::var& uiSettings)> options;

    ChainStep make (const juce::var& uiSettings) const { return { type, input, label, options (uiSettings) }; }
};

const std::vector<StepTemplate>& followUpSteps();

struct ChainPreset
{
    juce::String id, name;
    juce::StringArray steps; // StepTemplate ids after the separation
    juce::String shortName;  // chip text on Início
};

const std::vector<ChainPreset>& chainPresets();

/** The follow-ups chosen last (setting "queueSteps", shared by Início and the Fila page). */
juce::StringArray savedChainSteps (const juce::var& settings);
void saveChainSteps (juce::var& settings, const juce::StringArray& stepIds);
/** The preset whose steps are exactly these, or empty. */
juce::String presetIdFor (const juce::StringArray& stepIds);
/** Separation with `model` (engine preset id) followed by these follow-ups. */
std::vector<ChainStep> buildChain (const juce::var& settings, const juce::String& model, const juce::StringArray& stepIds);

/** A chain step as it runs for one song. */
struct BatchStep : ChainStep
{
    juce::String status = "waiting"; // waiting | active | done | skipped | error | cancelled
    juce::String note;               // why it was skipped / failed
    juce::String localId, engineId;  // the Session job running it
    double startedMs = 0, finishedMs = 0;
    std::vector<JobOutput> outputs;  // copied when done: the job row may be cleared from the results list

    bool isFinished() const { return status != "waiting" && status != "active"; }
};

struct BatchSong
{
    juce::String id;
    juce::File file;
    double seconds = 0; // audio length, for the time estimate (0 = unknown)
    std::vector<BatchStep> steps;

    /** waiting | running | done | partial (some steps failed) | error | cancelled */
    juce::String state() const;
    int countFinished() const;
    /** The separation (first step) when it finished: what the Studio opens. */
    juce::String rootEngineId() const;

    juce::var toVar() const;
    static BatchSong fromVar (const juce::var&);
};

/** Seconds of processing per second of audio, per kind of step. Learned from the steps that finish. */
using SpeedTable = std::map<juce::String, double>;

juce::String speedKey (const ChainStep&);
double estimateStepSeconds (const BatchStep&, double songSeconds, const SpeedTable&);

/** Remaining seconds for a song: finished steps 0, the active one from its own progress, waiting ones estimated.
    `progressOf` gives the live progress (0..1) of a step's job. */
double estimateRemaining (const BatchSong&, const SpeedTable&, const std::function<float (const BatchStep&)>& progressOf,
                          double* totalOut = nullptr);

struct JobState;

/** Where a queued song stands, for the queue page, the dock and the Início cards. */
struct SongProgress
{
    juce::String state;    // BatchSong::state()
    float fraction = 0;    // of the whole chain, weighted by the time estimates
    double remaining = 0;  // seconds
    int finishedSteps = 0, totalSteps = 0;
    juce::String activeLabel, activeMessage; // the step running now
    float activeProgress = 0;
};

SongProgress songProgress (const BatchSong&, const std::vector<JobState>& jobs, const SpeedTable&);

/** "~40 s", "~12 min", "~1 h 05". Empty under a second. */
juce::String formatEta (double seconds);

/** Audio length of a file in seconds (0 if unknown). Cheap: reads only the header. */
double audioFileSeconds (const juce::File&);

/** Expands dropped/chosen paths: audio files as they are, folders searched recursively, sorted by name. */
juce::Array<juce::File> collectAudioFiles (const juce::StringArray& paths);

} // namespace sonidus
