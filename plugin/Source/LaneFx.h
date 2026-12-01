#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include "StemPlayer.h"
#include <map>
#include <set>

namespace sonidus
{

/** Settings of one lane's effect chain ("Tratamento de áudio" in the Estúdio).

    Order: high-pass → low-pass → 4-band EQ → compressor → saturation → delay → reverb → stereo width
    → output gain → peak limiter. Everything is plain data so it can be stored, sent to the engine as the
    record of what was applied and copied to the audio thread. */
struct FxSettings
{
    struct Band
    {
        float freq, gainDb, q;
    };

    bool bypass = false; // A/B: hear the lane without the chain

    bool hpOn = false;
    float hpFreq = 80.0f;
    bool lpOn = false;
    float lpFreq = 16000.0f;

    bool eqOn = false;
    Band low { 100.0f, 0.0f, 0.71f };     // low shelf
    Band lowMid { 400.0f, 0.0f, 1.0f };   // peak
    Band highMid { 2500.0f, 0.0f, 1.0f }; // peak
    Band high { 8000.0f, 0.0f, 0.71f };   // high shelf

    bool compOn = false;
    float compThreshold = -18.0f, compRatio = 3.0f, compAttack = 10.0f, compRelease = 120.0f, compMakeup = 0.0f;

    float saturation = 0.0f; // 0..1 (soft clip drive, level-preserving for quiet parts)

    bool delayOn = false;
    float delayMs = 350.0f, delayFeedback = 0.3f, delayMix = 0.15f;

    bool reverbOn = false;
    float reverbSize = 0.6f, reverbDamping = 0.5f, reverbMix = 0.2f;

    float width = 1.0f;    // 0 = mono, 1 = as is, 2 = extra wide
    float outputDb = 0.0f;

    bool limiterOn = true;
    float ceilingDb = -1.0f;

    /** Adds a static gain so the processed lane has the original's loudness (BS.1770), measured by running the
        whole file through the chain. Keeps the mix balance and makes A/B fair. */
    bool matchLoudness = true;

    juce::String preset; // the preset it started from (display only)

    /** True when the chain would leave the audio untouched (so it can be skipped entirely). */
    bool isNeutral() const;
    /** Short description of what is on, e.g. "EQ · Comp · Reverb". */
    juce::String summary() const;

    juce::var toVar() const;
    static FxSettings fromVar (const juce::var&);

    /** Presets for worship-band stems. The first one is "Nenhum" (neutral). */
    static const std::vector<std::pair<juce::String, FxSettings>>& presets();
};

/** The DSP itself. Used live (one per lane, on the audio thread) and offline (rendering a file), so the
    rendered file sounds like what was heard. setSettings() and process() must be called from the same
    thread; neither allocates once prepare() has run. */
class FxChain
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    void setSettings (const FxSettings&);
    /** The loudness-match gain (see FxSettings::matchLoudness), from measureLoudnessMatch(). */
    void setAutoGainDb (float db);
    /** Processes the first two channels of `buffer` in place (a mono buffer is processed as mono). */
    void process (juce::AudioBuffer<float>& buffer, int startSample, int numSamples);

private:
    using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;

    void processChunk (juce::dsp::AudioBlock<float> block);
    static void setCoefficients (Filter&, const std::array<float, 6>&);

    FxSettings s;
    float autoGainDb = 0.0f;
    double rate = 44100.0;
    int maxBlock = 512;
    bool prepared = false;

    Filter hp, lp, eqLow, eqLowMid, eqHighMid, eqHigh, reverbHp, reverbLp;
    juce::dsp::Compressor<float> comp;
    juce::dsp::Reverb reverb;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delay { 1 };
    juce::LinearSmoothedValue<float> outGain, makeup, delayTime;
    juce::AudioBuffer<float> wet;
    float limiterGain = 1.0f, limiterRelease = 0.9995f;
};

/** A lane's live chain, inserted into the Studio's StemPlayer. Settings come from the message thread and
    are picked up by the audio thread between blocks without blocking it. */
class LaneFx : public StemPlayer::Insert
{
public:
    void setSettings (const FxSettings&); // message thread
    FxSettings getSettings() const;
    void setAutoGainDb (float db) { autoGain = db; } // message thread

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (juce::AudioBuffer<float>& buffer, int numSamples) override;

private:
    FxChain chain;
    mutable juce::SpinLock settingsLock;
    FxSettings pending;
    std::atomic<bool> dirty { true }, active { false };
    std::atomic<float> autoGain { 0.0f };
    float appliedAutoGain = 0.0f;
};

/** Lane FX settings by file, shared by every editor in the process and kept between sessions
    (lane-fx.json next to the library). Also owns the live LaneFx objects. Message thread only. */
class LaneFxStore : private juce::Timer
{
public:
    LaneFxStore();
    ~LaneFxStore() override;

    /** Dev tools turn this off so they never write the user's lane-fx.json. */
    static inline std::atomic<bool> persist { true };

    FxSettings get (const juce::File& file) const;
    void set (const juce::File& file, const FxSettings&);
    /** The live chain for `file` (created on first use, already holding its stored settings). */
    std::shared_ptr<LaneFx> live (const juce::File& file);

    /** Loudness-match gain currently applied to `file`'s lane (0 until measured). */
    float getAutoGainDb (const juce::File& file) const;
    /** True while that gain is being (re)measured after a change. */
    bool isMeasuring (const juce::File& file) const;

private:
    void timerCallback() override;
    void scheduleMeasure (const juce::String& path);
    static juce::File storeFile();

    std::map<juce::String, FxSettings> settings;
    std::map<juce::String, std::shared_ptr<LaneFx>> chains;
    std::map<juce::String, float> autoGain;
    std::map<juce::String, int> generation; // newest settings version per file; stale results are dropped
    std::set<juce::String> toMeasure, measuring;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Sonidus FX loudness").withNumberOfThreads (1) };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    bool saveDue = false;
};

/** BS.1770-4 integrated loudness (K-weighting, 400 ms blocks, absolute and relative gates). */
class LoudnessMeter
{
public:
    explicit LoudnessMeter (double sampleRate);
    void add (const juce::AudioBuffer<float>& buffer, int numSamples); // first two channels
    double getIntegratedLufs() const;

private:
    struct Biquad { double b0, b1, b2, a1, a2; double z1[2] {}, z2[2] {}; double process (double x, int ch); };
    Biquad shelf {}, highPass {};
    int step = 4410, count = 0;
    double acc = 0.0;
    std::vector<double> sub; // mean square (channels summed) per 100 ms
};

/** Gain (dB) that gives `input` processed by `settings` the loudness of the original: runs the whole file through
    the chain (limiter off). Returns 0 if the chain is neutral or the file can't be read. Any thread. */
float measureLoudnessMatch (const juce::File& input, const FxSettings&, const std::function<bool()>& shouldStop = {});

/** Renders `input` through the chain into a 32-bit float WAV at the same rate and length (stems must
    stay sample-aligned). `progress` gets 0..1 and returns false to cancel. Any thread. */
bool renderFxToFile (const juce::File& input, const juce::File& output, const FxSettings&,
                     const std::function<bool (float)>& progress, juce::String& error);

} // namespace sonidus
