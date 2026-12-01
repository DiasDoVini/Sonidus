#include "PluginProcessor.h"
#include "PluginEditor.h"

SonidusProcessor::SonidusProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void SonidusProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    player.prepare (sampleRate, samplesPerBlock);
}

bool SonidusProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void SonidusProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                hostBpm.store (*bpm);

    // As a standalone app the input is a live mic/interface; passing it through would only cause feedback.
    if (wrapperType == wrapperType_Standalone)
        buffer.clear();

    player.process (buffer, buffer.getNumSamples());
}

juce::AudioProcessorEditor* SonidusProcessor::createEditor()
{
    return new SonidusEditor (*this);
}

void SonidusProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);
    root->setProperty ("jobs", session.toVar());
    root->setProperty ("queue", session.batchToVar()); // unfinished queue steps resume when the set is reopened
    root->setProperty ("ui", uiSettings);
    auto json = juce::JSON::toString (juce::var (root), true);
    destData.replaceAll (json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void SonidusProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto json = juce::String::fromUTF8 (static_cast<const char*> (data), sizeInBytes);
    auto v = juce::JSON::parse (json);
    if (! v.isObject())
        return;
    session.restore (v.getProperty ("jobs", {}));
    session.restoreBatch (v.getProperty ("queue", {}));
    auto ui = v.getProperty ("ui", {});
    if (ui.isObject())
        uiSettings = ui;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SonidusProcessor();
}
