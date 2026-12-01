#include "StemPlayer.h"
#include "MidiInstruments.h"

namespace sonidus
{

/** Sums every stem at one shared read position. Muted stems are still read so they stay in sync. */
class StemPlayer::Mix : public juce::PositionableAudioSource
{
public:
    Mix (std::vector<std::unique_ptr<Stem>>& s, std::array<Controls, maxStems>& c,
         std::array<std::shared_ptr<Insert>, maxStems>& fx, juce::int64 length)
        : stems (s), controls (c), inserts (fx), length (length) {}

    void prepareToPlay (int samplesPerBlock, double sampleRate) override
    {
        temp.setSize (2, juce::jmax (samplesPerBlock * 4, 8192));
        for (auto& s : stems)
            s->source->prepareToPlay (samplesPerBlock, sampleRate);
    }

    void releaseResources() override
    {
        for (auto& s : stems)
            s->source->releaseResources();
    }

    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        const size_t numMidi = midi != nullptr ? juce::jmin ((size_t) midi->size(), controls.size() - stems.size()) : 0;
        bool anySolo = false;
        for (size_t i = 0; i < stems.size() + numMidi; ++i)
            anySolo = anySolo || controls[i].solo.load();
        auto mixIn = [&] (size_t i, int offset, int n, bool withFx)
        {
            auto& c = controls[i];
            if (c.mute.load() || (anySolo && ! c.solo.load()))
                return;
            if (withFx) // audio lanes only: their FX chain, applied in place before the gain
                if (auto* fx = inserts[i].get())
                    fx->process (temp, n);
            const float g = c.gain.load();
            for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                info.buffer->addFrom (ch, info.startSample + offset, temp, juce::jmin (ch, 1), 0, n, g);
        };

        int done = 0;
        while (done < info.numSamples)
        {
            const int n = juce::jmin (info.numSamples - done, temp.getNumSamples());
            for (size_t i = 0; i < stems.size(); ++i)
            {
                juce::AudioSourceChannelInfo part (&temp, 0, n);
                stems[i]->source->getNextAudioBlock (part);
                mixIn (i, done, n, true);
            }
            for (size_t k = 0; k < numMidi; ++k) // muted lanes still run, so their notes stay in step
            {
                midi->render ((int) k, temp, n);
                mixIn (stems.size() + k, done, n, false);
            }
            done += n;
        }
        pos += info.numSamples;
    }

    void setNextReadPosition (juce::int64 newPosition) override
    {
        pos = newPosition;
        for (auto& s : stems)
            s->source->setNextReadPosition (newPosition);
        if (midi != nullptr)
            midi->seek (newPosition);
    }

    juce::int64 getNextReadPosition() const override { return pos; }
    juce::int64 getTotalLength() const override { return length; }
    bool isLooping() const override { return false; }

    MidiLanes* midi = nullptr; // swapped under StemPlayer::lock

private:
    std::vector<std::unique_ptr<Stem>>& stems;
    std::array<Controls, maxStems>& controls;
    std::array<std::shared_ptr<Insert>, maxStems>& inserts;
    juce::int64 length;
    juce::int64 pos = 0;
    juce::AudioBuffer<float> temp;
};

//==============================================================================
StemPlayer::StemPlayer()
{
    formats.registerBasicFormats();
    readAhead.startThread (juce::Thread::Priority::high);
}

StemPlayer::~StemPlayer()
{
    unload();
    readAhead.stopThread (2000);
}

void StemPlayer::prepare (double hostSampleRate, int maxBlockSize)
{
    const juce::ScopedLock sl (lock);
    hostRate = hostSampleRate > 0 ? hostSampleRate : 44100.0;
    blockSize = juce::jmax (32, maxBlockSize);
    scratch.setSize (2, blockSize * 2);
    if (resampler != nullptr)
    {
        resampler->setResamplingRatio (fileRate / hostRate);
        resampler->prepareToPlay (blockSize, hostRate);
    }
}

bool StemPlayer::load (const juce::Array<juce::File>& files)
{
    std::vector<std::unique_ptr<Stem>> newStems;
    double rate = 0.0;
    juce::int64 length = 0;

    for (auto& f : files)
    {
        if ((int) newStems.size() >= maxStems)
            break;
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        if (reader == nullptr)
            return false;
        if (rate == 0.0)
            rate = reader->sampleRate;
        length = juce::jmax (length, reader->lengthInSamples);

        auto stem = std::make_unique<Stem>();
        auto* readerSource = new juce::AudioFormatReaderSource (reader.release(), true);
        stem->source = std::make_unique<juce::BufferingAudioSource> (readerSource, readAhead, true,
                                                                     (int) (rate * 3), 2, false);
        newStems.push_back (std::move (stem));
    }

    unload();

    // Build the new chain fully before handing it to the audio thread.
    std::unique_ptr<Mix> newMix;
    std::unique_ptr<juce::ResamplingAudioSource> newResampler;
    {
        const juce::ScopedLock sl (lock);
        stems = std::move (newStems);
        fileRate = rate > 0 ? rate : 44100.0;
        for (auto& c : controls)
        {
            c.gain = 1.0f;
            c.mute = false;
            c.solo = false;
        }
        newMix = std::make_unique<Mix> (stems, controls, inserts, length);
        newMix->prepareToPlay (blockSize, fileRate);
        newResampler = std::make_unique<juce::ResamplingAudioSource> (newMix.get(), false, 2);
        newResampler->setResamplingRatio (fileRate / hostRate);
        newResampler->prepareToPlay (blockSize, hostRate);
        mix = std::move (newMix);
        resampler = std::move (newResampler);
        lengthSamples = length;
        position = 0;
        pendingSeek = 0;
        numStems = (int) stems.size();
    }
    return true;
}

void StemPlayer::unload()
{
    playing = false;
    const juce::ScopedLock sl (lock);
    resampler.reset();
    mix.reset();
    stems.clear();
    for (auto& fx : inserts)
        fx.reset();
    midiLanes.reset();
    numStems = 0;
    lengthSamples = 0;
    position = 0;
}

void StemPlayer::play()
{
    if (lengthSamples.load() == 0)
        return;
    if (position.load() >= lengthSamples.load())
        setPosition (0.0);
    playing = true;
}

void StemPlayer::pause()
{
    playing = false;
}

void StemPlayer::stop()
{
    playing = false;
    setPosition (0.0);
}

void StemPlayer::setPosition (double seconds)
{
    auto samples = juce::jlimit ((juce::int64) 0, lengthSamples.load(), (juce::int64) (seconds * fileRate));
    position = samples;
    pendingSeek = samples; // applied by the audio thread, between blocks
}

double StemPlayer::getPosition() const
{
    return fileRate > 0 ? (double) position.load() / fileRate : 0.0;
}

void StemPlayer::setStemGain (int index, float gain)
{
    if (juce::isPositiveAndBelow (index, maxStems))
        controls[(size_t) index].gain = gain;
}

void StemPlayer::setStemMute (int index, bool muted)
{
    if (juce::isPositiveAndBelow (index, maxStems))
        controls[(size_t) index].mute = muted;
}

void StemPlayer::setStemSolo (int index, bool soloed)
{
    if (juce::isPositiveAndBelow (index, maxStems))
        controls[(size_t) index].solo = soloed;
}

void StemPlayer::setStemInsert (int index, std::shared_ptr<Insert> insert)
{
    if (! juce::isPositiveAndBelow (index, maxStems))
        return;
    if (insert != nullptr)
        insert->prepare (fileRate, 16384);
    {
        const juce::ScopedLock sl (lock);
        std::swap (inserts[(size_t) index], insert);
    }
    // The old insert (if any) is released here, outside the audio lock.
}

void StemPlayer::setMidiLanes (std::unique_ptr<MidiLanes> lanes)
{
    if (lanes != nullptr)
        lanes->prepare (fileRate, juce::jmax (blockSize * 4, 8192)); // allocates: before the audio thread sees it
    std::unique_ptr<MidiLanes> old;
    const juce::ScopedLock sl (lock);
    old = std::move (midiLanes);
    midiLanes = std::move (lanes);
    if (mix != nullptr)
    {
        mix->midi = midiLanes.get();
        if (midiLanes != nullptr)
        {
            midiLanes->seek (mix->getNextReadPosition());
            lengthSamples = juce::jmax (lengthSamples.load(), (juce::int64) (midiLanes->getLengthSeconds() * fileRate));
        }
    }
}

void StemPlayer::process (juce::AudioBuffer<float>& buffer, int numSamples)
{
    const juce::ScopedTryLock sl (lock);
    if (! sl.isLocked() || resampler == nullptr)
        return;

    if (auto seek = pendingSeek.exchange (-1); seek >= 0)
    {
        mix->setNextReadPosition (seek);
        resampler->flushBuffers();
    }

    if (! playing.load())
        return;

    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (numSamples - done, scratch.getNumSamples());
        juce::AudioSourceChannelInfo info (&scratch, 0, n);
        resampler->getNextAudioBlock (info);

        if (buffer.getNumChannels() == 1)
        {
            buffer.addFrom (0, done, scratch, 0, 0, n, 0.5f);
            buffer.addFrom (0, done, scratch, 1, 0, n, 0.5f);
        }
        else
        {
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.addFrom (ch, done, scratch, juce::jmin (ch, 1), 0, n);
        }
        done += n;
    }

    position = mix->getNextReadPosition();
    if (position.load() >= lengthSamples.load())
    {
        playing = false;
        pendingSeek = 0;
        position = 0;
    }
}

} // namespace sonidus
