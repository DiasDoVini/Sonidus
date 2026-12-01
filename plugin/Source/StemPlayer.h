#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

namespace sonidus
{

class MidiLanes;

/** Plays a set of stems in sync, mixed into the plugin's output (or the standalone app's).

    Every stem is streamed from disk through its own read-ahead buffer, and all of them are read at
    the same sample position in the same audio callback, so they can't drift apart. The mix runs at
    the files' sample rate and is resampled once to the host rate.
*/
class StemPlayer
{
public:
    StemPlayer();
    ~StemPlayer();

    /** Audio thread setup (prepareToPlay). */
    void prepare (double hostSampleRate, int maxBlockSize);

    // Message thread.
    bool load (const juce::Array<juce::File>& files);
    void unload();
    void play();
    void pause();
    void stop();
    void setPosition (double seconds);
    void setStemGain (int index, float gain);
    void setStemMute (int index, bool muted);
    void setStemSolo (int index, bool soloed);
    /** MIDI lanes played by instruments in the same mix, after the stems (call after load()). Their
        mute/solo/gain use the indices getNumStems() .. getNumStems() + lanes->size() - 1. */
    void setMidiLanes (std::unique_ptr<MidiLanes> lanes);
    /** For switching a lane's instrument while playing (owned by the player; gone after load/unload). */
    MidiLanes* getMidiLanes() const { return midiLanes.get(); }

    /** An effect on one stem (the Studio's lane FX), run at the files' sample rate before the stem's gain. */
    struct Insert
    {
        virtual ~Insert() = default;
        /** Message thread, before the insert is handed to the audio thread. */
        virtual void prepare (double sampleRate, int maxBlockSize) = 0;
        /** Audio thread: processes the first numSamples of a stereo buffer in place. */
        virtual void process (juce::AudioBuffer<float>& buffer, int numSamples) = 0;
    };
    /** Message thread; nullptr removes it. load()/unload() clear every insert. */
    void setStemInsert (int index, std::shared_ptr<Insert> insert);

    bool isPlaying() const { return playing.load(); }
    double getPosition() const;
    double getLength() const { return fileRate > 0 ? (double) lengthSamples.load() / fileRate : 0.0; }
    int getNumStems() const { return numStems.load(); }

    /** Audio thread: adds the preview to `buffer`. */
    void process (juce::AudioBuffer<float>& buffer, int numSamples);

private:
    static constexpr int maxStems = 32;

    /** Per-stem mixer state, lock-free so moving a fader never blocks the audio thread. */
    struct Controls
    {
        std::atomic<float> gain { 1.0f };
        std::atomic<bool> mute { false }, solo { false };
    };

    struct Stem
    {
        std::unique_ptr<juce::BufferingAudioSource> source;
    };

    class Mix;

    juce::AudioFormatManager formats;
    juce::TimeSliceThread readAhead { "Sonidus stem read-ahead" };

    juce::CriticalSection lock; // guards stems/mix/resampler swaps against the audio thread
    std::vector<std::unique_ptr<Stem>> stems;
    std::array<Controls, maxStems> controls;
    std::array<std::shared_ptr<Insert>, maxStems> inserts;
    std::unique_ptr<Mix> mix;
    std::unique_ptr<MidiLanes> midiLanes;
    std::unique_ptr<juce::ResamplingAudioSource> resampler;
    juce::AudioBuffer<float> scratch;

    double fileRate = 44100.0, hostRate = 44100.0;
    int blockSize = 512;
    std::atomic<juce::int64> lengthSamples { 0 }, position { 0 }, pendingSeek { -1 };
    std::atomic<bool> playing { false };
    std::atomic<int> numStems { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemPlayer)
};

} // namespace sonidus
