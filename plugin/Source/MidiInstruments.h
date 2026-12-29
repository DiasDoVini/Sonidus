#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <memory>
#include <vector>

namespace sonidus
{

/** Instruments for the Studio's MIDI lanes.

    With a General MIDI SoundFont installed (see SoundBank::locate) every lane plays it through
    TinySoundFont; without one, a small built-in synth (JUCE Synthesiser voices + synthesized drums)
    stands in, so the lanes are never silent. */
namespace instruments
{
    /** One choice in the lane's instrument menu: a GM program ("gm:33") or a GM drum kit ("kit:0"). */
    struct Patch
    {
        const char* id;
        juce::String category;
        juce::String name;
        int program;
        bool drums;
    };

    const std::vector<Patch>& catalog();
    /** nullptr when the id is unknown. */
    const Patch* find (const juce::String& id);
    /** A sensible instrument for a lane, from its kind ("drums", "keys", "bass", "guitar", "other", "vocals"...)
        and, as a hint, its name. */
    juce::String defaultFor (const juce::String& midiKind, const juce::String& laneName);
    /** Category submenus with the current choice ticked; `onPick` gets the chosen id. */
    juce::PopupMenu buildMenu (const juce::String& currentId, std::function<void (const juce::String&)> onPick);
}

/** The GM SoundFont, loaded once per process and shared by every lane (each lane plays a lightweight copy). */
class SoundBank
{
public:
    /** Where the .sf2 is looked for: settings.json "soundFont", then <data dir>/soundfonts, then
        <engine dir>/data/soundfonts. GeneralUser-GS.sf2 wins over other files in a folder. */
    static juce::File locate();
    /** Loads once (~0.1 s for GeneralUser GS) and caches it. Null when there is no bank or it failed to load. */
    static std::shared_ptr<SoundBank> get();

    ~SoundBank();
    juce::File getFile() const { return file; }
    void* newPlayer() const; // tsf* sharing this bank's samples; caller closes it (message thread)

private:
    SoundBank() = default;
    juce::File file;
    void* master = nullptr; // tsf*
};

/** Every MIDI lane of the open song, rendered by StemPlayer's mix at the stems' read position, so they share
    its seek / play / stop. Built on the message thread, then handed to the player. */
class MidiLanes
{
public:
    MidiLanes();
    ~MidiLanes();

    /** Reads a MIDI file (tempo map applied) as a new lane. Returns its index, or -1 if unreadable. */
    int addLane (const juce::File& midiFile, const juce::String& patchId);
    int size() const { return (int) lanes.size(); }
    double getLengthSeconds() const;
    /** True when the lanes play the GM SoundFont, false for the built-in fallback synth. */
    bool usesSoundFont() const { return bank != nullptr; }

    /** Any thread: the audio thread switches at its next block. */
    void setPatch (int lane, const juce::String& patchId);

    // Audio thread (or before the lanes are handed to the player).
    void prepare (double sampleRate, int maxBlockSize);
    void seek (juce::int64 samplePosition);
    /** Renders the next `numSamples` of one lane into channels 0/1 of `out` from sample 0 (overwrites). */
    void render (int lane, juce::AudioBuffer<float>& out, int numSamples);

    class Engine;

private:
    struct Lane;
    std::shared_ptr<SoundBank> bank;
    std::vector<std::unique_ptr<Lane>> lanes;
    double rate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiLanes)
};

/** Per-song lane choices (instrument, mute, volume of each MIDI lane), kept next to the song's files in
    "sonidus-studio.json" so they come back when the song is reopened. Other keys in that file are preserved. */
namespace lanePrefs
{
    juce::var read (const juce::File& songFolder, const juce::File& midiFile);
    void write (const juce::File& songFolder, const juce::File& midiFile, const juce::Identifier& key, const juce::var& value);
}

} // namespace sonidus
