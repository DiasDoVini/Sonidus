#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Session.h"
#include "StemPlayer.h"

/** Sonidus sits on any track as a pass-through effect; all the work happens offline in the engine. */
class SonidusProcessor : public juce::AudioProcessor
{
public:
    SonidusProcessor();
    ~SonidusProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** Tempo reported by the host transport, or 0 when unknown (e.g. standalone). */
    double getHostBpm() const { return hostBpm.load(); }

    sonidus::Session& getSession() { return session; }

    /** Preview of a job's stems, mixed into this plugin's output. */
    sonidus::StemPlayer& getPlayer() { return player; }

    /** UI choices remembered with the Live set (last preset, sensitivity, ...). */
    juce::var& getUiSettings() { return uiSettings; }

private:
    sonidus::Session session;
    sonidus::StemPlayer player;
    std::atomic<double> hostBpm { 0.0 };
    juce::var uiSettings { new juce::DynamicObject() };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SonidusProcessor)
};
