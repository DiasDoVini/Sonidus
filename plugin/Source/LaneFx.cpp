#include "LaneFx.h"
#include "I18n.h"
#include "Utf8.h"

namespace sonidus
{

//==============================================================================
bool FxSettings::isNeutral() const
{
    if (bypass)
        return true;
    auto eqActive = eqOn && (low.gainDb != 0.0f || lowMid.gainDb != 0.0f || highMid.gainDb != 0.0f || high.gainDb != 0.0f);
    return ! hpOn && ! lpOn && ! eqActive && ! compOn && saturation <= 0.0f && ! (delayOn && delayMix > 0.0f)
        && ! (reverbOn && reverbMix > 0.0f) && std::abs (width - 1.0f) < 0.01f && outputDb == 0.0f && ! limiterOn;
}

juce::String FxSettings::summary() const
{
    juce::StringArray parts;
    if (hpOn || lpOn) parts.add (tr ("Filter"));
    if (eqOn) parts.add ("EQ");
    if (compOn) parts.add ("Comp");
    if (saturation > 0.0f) parts.add ("Sat");
    if (delayOn) parts.add ("Delay");
    if (reverbOn) parts.add ("Reverb");
    if (std::abs (width - 1.0f) >= 0.01f) parts.add (width < 1.0f ? "Mono" : tr ("Width"));
    return parts.joinIntoString (" · "_u);
}

juce::var FxSettings::toVar() const
{
    auto* o = new juce::DynamicObject();
    auto band = [] (const Band& b)
    {
        juce::Array<juce::var> a { b.freq, b.gainDb, b.q };
        return juce::var (a);
    };
    o->setProperty ("preset", preset);
    o->setProperty ("bypass", bypass);
    o->setProperty ("hp", hpOn);
    o->setProperty ("hp_freq", hpFreq);
    o->setProperty ("lp", lpOn);
    o->setProperty ("lp_freq", lpFreq);
    o->setProperty ("eq", eqOn);
    o->setProperty ("eq_low", band (low));
    o->setProperty ("eq_lowmid", band (lowMid));
    o->setProperty ("eq_highmid", band (highMid));
    o->setProperty ("eq_high", band (high));
    o->setProperty ("comp", compOn);
    o->setProperty ("comp_threshold", compThreshold);
    o->setProperty ("comp_ratio", compRatio);
    o->setProperty ("comp_attack", compAttack);
    o->setProperty ("comp_release", compRelease);
    o->setProperty ("comp_makeup", compMakeup);
    o->setProperty ("saturation", saturation);
    o->setProperty ("delay", delayOn);
    o->setProperty ("delay_ms", delayMs);
    o->setProperty ("delay_feedback", delayFeedback);
    o->setProperty ("delay_mix", delayMix);
    o->setProperty ("reverb", reverbOn);
    o->setProperty ("reverb_size", reverbSize);
    o->setProperty ("reverb_damping", reverbDamping);
    o->setProperty ("reverb_mix", reverbMix);
    o->setProperty ("width", width);
    o->setProperty ("output_db", outputDb);
    o->setProperty ("limiter", limiterOn);
    o->setProperty ("ceiling_db", ceilingDb);
    o->setProperty ("match_loudness", matchLoudness);
    return juce::var (o);
}

FxSettings FxSettings::fromVar (const juce::var& v)
{
    FxSettings s;
    auto f = [&v] (const char* key, float def) { return (float) (double) v.getProperty (key, def); };
    auto b = [&v] (const char* key, bool def) { return (bool) v.getProperty (key, def); };
    auto band = [&v] (const char* key, Band def)
    {
        if (auto* a = v.getProperty (key, {}).getArray(); a != nullptr && a->size() == 3)
            return Band { (float) (double) (*a)[0], (float) (double) (*a)[1], (float) (double) (*a)[2] };
        return def;
    };
    s.preset = v.getProperty ("preset", "").toString();
    s.bypass = b ("bypass", s.bypass);
    s.hpOn = b ("hp", s.hpOn);
    s.hpFreq = f ("hp_freq", s.hpFreq);
    s.lpOn = b ("lp", s.lpOn);
    s.lpFreq = f ("lp_freq", s.lpFreq);
    s.eqOn = b ("eq", s.eqOn);
    s.low = band ("eq_low", s.low);
    s.lowMid = band ("eq_lowmid", s.lowMid);
    s.highMid = band ("eq_highmid", s.highMid);
    s.high = band ("eq_high", s.high);
    s.compOn = b ("comp", s.compOn);
    s.compThreshold = f ("comp_threshold", s.compThreshold);
    s.compRatio = f ("comp_ratio", s.compRatio);
    s.compAttack = f ("comp_attack", s.compAttack);
    s.compRelease = f ("comp_release", s.compRelease);
    s.compMakeup = f ("comp_makeup", s.compMakeup);
    s.saturation = f ("saturation", s.saturation);
    s.delayOn = b ("delay", s.delayOn);
    s.delayMs = f ("delay_ms", s.delayMs);
    s.delayFeedback = f ("delay_feedback", s.delayFeedback);
    s.delayMix = f ("delay_mix", s.delayMix);
    s.reverbOn = b ("reverb", s.reverbOn);
    s.reverbSize = f ("reverb_size", s.reverbSize);
    s.reverbDamping = f ("reverb_damping", s.reverbDamping);
    s.reverbMix = f ("reverb_mix", s.reverbMix);
    s.width = f ("width", s.width);
    s.outputDb = f ("output_db", s.outputDb);
    s.limiterOn = b ("limiter", s.limiterOn);
    s.ceilingDb = f ("ceiling_db", s.ceilingDb);
    s.matchLoudness = b ("match_loudness", s.matchLoudness);
    return s;
}

const std::vector<std::pair<juce::String, FxSettings>>& FxSettings::presets()
{
    static const std::vector<std::pair<juce::String, FxSettings>> list = []
    {
        std::vector<std::pair<juce::String, FxSettings>> l;
        auto add = [&l] (const juce::String& name, FxSettings s)
        {
            s.preset = name;
            l.emplace_back (name, s);
        };

        FxSettings none;
        none.limiterOn = false;
        add (tr ("None"), none);

        // Guide vocal for the band's in-ears: dry, upfront and steady, without low rumble.
        FxSettings guide;
        guide.hpOn = true;  guide.hpFreq = 110.0f;
        guide.lpOn = true;  guide.lpFreq = 14000.0f;
        guide.eqOn = true;
        guide.low = { 200.0f, -2.0f, 0.71f };
        guide.lowMid = { 350.0f, -3.0f, 1.2f };
        guide.highMid = { 3000.0f, 3.0f, 0.9f };
        guide.high = { 10000.0f, 1.5f, 0.71f };
        guide.compOn = true; guide.compThreshold = -22.0f; guide.compRatio = 4.0f;
        guide.compAttack = 6.0f; guide.compRelease = 110.0f; guide.compMakeup = 8.5f;
        guide.saturation = 0.08f;
        add (tr ("Clean guide vocal"), guide);

        // Lead vocal for the playback: present, with a short slap and a bit of room.
        FxSettings lead = guide;
        lead.hpFreq = 90.0f;
        lead.lpOn = false;
        lead.highMid = { 3200.0f, 2.0f, 0.9f };
        lead.high = { 11000.0f, 2.5f, 0.71f };
        lead.compThreshold = -20.0f; lead.compRatio = 3.0f; lead.compMakeup = 7.0f;
        lead.delayOn = true; lead.delayMs = 320.0f; lead.delayFeedback = 0.22f; lead.delayMix = 0.09f;
        lead.reverbOn = true; lead.reverbSize = 0.62f; lead.reverbDamping = 0.5f; lead.reverbMix = 0.16f;
        add (tr ("Lead vocal"), lead);

        // Drums: more kick weight and attack, less box, transients left through by a slow attack.
        FxSettings drums;
        drums.hpOn = true; drums.hpFreq = 32.0f;
        drums.eqOn = true;
        drums.low = { 70.0f, 3.0f, 0.71f };
        drums.lowMid = { 420.0f, -3.0f, 1.0f };
        drums.highMid = { 4000.0f, 2.5f, 0.9f };
        drums.high = { 10000.0f, 2.0f, 0.71f };
        drums.compOn = true; drums.compThreshold = -18.0f; drums.compRatio = 4.0f;
        drums.compAttack = 25.0f; drums.compRelease = 90.0f; drums.compMakeup = 4.2f;
        drums.saturation = 0.15f;
        add (tr ("Punchy drums"), drums);

        // Bass: steady level, mono, a little grit so it reads on small speakers.
        FxSettings bass;
        bass.hpOn = true; bass.hpFreq = 35.0f;
        bass.lpOn = true; bass.lpFreq = 7000.0f;
        bass.eqOn = true;
        bass.low = { 80.0f, 2.0f, 0.71f };
        bass.lowMid = { 250.0f, -2.0f, 1.0f };
        bass.highMid = { 800.0f, 2.0f, 1.0f };
        bass.high = { 5000.0f, 0.0f, 0.71f };
        bass.compOn = true; bass.compThreshold = -22.0f; bass.compRatio = 4.5f;
        bass.compAttack = 15.0f; bass.compRelease = 150.0f; bass.compMakeup = 7.0f;
        bass.saturation = 0.22f;
        bass.width = 0.0f;
        add (tr ("Tight bass"), bass);

        // A big, dark hall: long tail, lows kept out of the reverb so the mix doesn't get muddy.
        FxSettings church;
        church.hpOn = true; church.hpFreq = 60.0f;
        church.reverbOn = true; church.reverbSize = 0.9f; church.reverbDamping = 0.35f; church.reverbMix = 0.32f;
        church.width = 1.15f;
        add (tr ("Church ambience"), church);

        // Pads and keys: wider and airier.
        FxSettings keys;
        keys.hpOn = true; keys.hpFreq = 70.0f;
        keys.eqOn = true;
        keys.low = { 150.0f, -1.5f, 0.71f };
        keys.lowMid = { 500.0f, -1.5f, 1.0f };
        keys.highMid = { 2500.0f, 0.0f, 1.0f };
        keys.high = { 9000.0f, 2.5f, 0.71f };
        keys.reverbOn = true; keys.reverbSize = 0.7f; keys.reverbDamping = 0.45f; keys.reverbMix = 0.14f;
        keys.width = 1.35f;
        add (tr ("Open keys"), keys);

        // Acoustic / electric guitar: less boom, more pick.
        FxSettings guitar;
        guitar.hpOn = true; guitar.hpFreq = 90.0f;
        guitar.eqOn = true;
        guitar.low = { 180.0f, -1.5f, 0.71f };
        guitar.lowMid = { 260.0f, -2.5f, 1.1f };
        guitar.highMid = { 3000.0f, 2.0f, 0.9f };
        guitar.high = { 10000.0f, 2.5f, 0.71f };
        guitar.compOn = true; guitar.compThreshold = -20.0f; guitar.compRatio = 2.5f;
        guitar.compAttack = 12.0f; guitar.compRelease = 140.0f; guitar.compMakeup = 2.5f;
        add (tr ("Bright acoustic guitar"), guitar);

        // Band-limited "radio" voice for intros and breaks.
        FxSettings radio;
        radio.hpOn = true; radio.hpFreq = 450.0f;
        radio.lpOn = true; radio.lpFreq = 3400.0f;
        radio.eqOn = true;
        radio.low = { 100.0f, 0.0f, 0.71f };
        radio.lowMid = { 400.0f, 0.0f, 1.0f };
        radio.highMid = { 1500.0f, 4.0f, 1.2f };
        radio.high = { 8000.0f, 0.0f, 0.71f };
        radio.compOn = true; radio.compThreshold = -24.0f; radio.compRatio = 6.0f;
        radio.compAttack = 3.0f; radio.compRelease = 80.0f; radio.compMakeup = 12.5f;
        radio.saturation = 0.45f;
        radio.width = 0.0f;
        add (tr ("Radio effect"), radio);
        return l;
    }();
    return list;
}

//==============================================================================
void FxChain::prepare (double sampleRate, int maxBlockSize)
{
    rate = sampleRate > 0 ? sampleRate : 44100.0;
    maxBlock = juce::jmax (32, maxBlockSize);
    juce::dsp::ProcessSpec spec { rate, (juce::uint32) maxBlock, 2 };

    for (auto* f : { &hp, &lp, &eqLow, &eqLowMid, &eqHighMid, &eqHigh, &reverbHp, &reverbLp })
    {
        *f->state = juce::dsp::IIR::ArrayCoefficients<float>::makeAllPass (rate, 1000.0f);
        f->prepare (spec);
    }
    comp.prepare (spec);
    reverb.prepare (spec);
    delay.setMaximumDelayInSamples ((int) (rate * 2.1));
    delay.prepare (spec);
    wet.setSize (2, maxBlock);
    outGain.reset (rate, 0.05);
    makeup.reset (rate, 0.05);
    delayTime.reset (rate, 0.08);
    limiterRelease = (float) std::exp (-1.0 / (0.12 * rate));
    prepared = true;
    setSettings (s);
    reset();
}

void FxChain::reset()
{
    for (auto* f : { &hp, &lp, &eqLow, &eqLowMid, &eqHighMid, &eqHigh, &reverbHp, &reverbLp })
        f->reset();
    comp.reset();
    reverb.reset();
    delay.reset();
    limiterGain = 1.0f;
    outGain.setCurrentAndTargetValue (outGain.getTargetValue());
    makeup.setCurrentAndTargetValue (makeup.getTargetValue());
    delayTime.setCurrentAndTargetValue (delayTime.getTargetValue());
}

void FxChain::setCoefficients (Filter& f, const std::array<float, 6>& c)
{
    *f.state = c;
}

void FxChain::setSettings (const FxSettings& newSettings)
{
    s = newSettings;
    if (! prepared)
        return;

    using C = juce::dsp::IIR::ArrayCoefficients<float>;
    const auto nyquist = (float) rate * 0.45f;
    auto freq = [nyquist] (float f) { return juce::jlimit (10.0f, nyquist, f); };
    auto gain = [] (float db) { return juce::Decibels::decibelsToGain (db); };
    auto q = [] (float v) { return juce::jlimit (0.1f, 10.0f, v); };

    setCoefficients (hp, C::makeHighPass (rate, freq (s.hpFreq), 0.707f));
    setCoefficients (lp, C::makeLowPass (rate, freq (s.lpFreq), 0.707f));
    setCoefficients (eqLow, C::makeLowShelf (rate, freq (s.low.freq), q (s.low.q), gain (s.low.gainDb)));
    setCoefficients (eqLowMid, C::makePeakFilter (rate, freq (s.lowMid.freq), q (s.lowMid.q), gain (s.lowMid.gainDb)));
    setCoefficients (eqHighMid, C::makePeakFilter (rate, freq (s.highMid.freq), q (s.highMid.q), gain (s.highMid.gainDb)));
    setCoefficients (eqHigh, C::makeHighShelf (rate, freq (s.high.freq), q (s.high.q), gain (s.high.gainDb)));
    // The reverb's own return: no lows (mud) and softened highs, like a real room.
    setCoefficients (reverbHp, C::makeHighPass (rate, freq (220.0f), 0.707f));
    setCoefficients (reverbLp, C::makeLowPass (rate, freq (7500.0f), 0.707f));

    comp.setThreshold (s.compThreshold);
    comp.setRatio (juce::jmax (1.0f, s.compRatio));
    comp.setAttack (juce::jmax (0.1f, s.compAttack));
    comp.setRelease (juce::jmax (1.0f, s.compRelease));
    makeup.setTargetValue (s.compOn ? gain (s.compMakeup) : 1.0f);

    juce::dsp::Reverb::Parameters rp;
    rp.roomSize = juce::jlimit (0.0f, 1.0f, s.reverbSize);
    rp.damping = juce::jlimit (0.0f, 1.0f, s.reverbDamping);
    rp.wetLevel = 1.0f / 3.0f; // x3 inside juce::Reverb: unity wet, mixed in by reverbMix below
    rp.dryLevel = 0.0f;
    rp.width = 1.0f;
    reverb.setParameters (rp);

    delayTime.setTargetValue (juce::jlimit (1.0f, 2000.0f, s.delayMs) * 0.001f * (float) rate);
    outGain.setTargetValue (gain (s.outputDb + (s.matchLoudness ? autoGainDb : 0.0f)));
}

void FxChain::setAutoGainDb (float db)
{
    autoGainDb = juce::jlimit (-24.0f, 24.0f, db);
    if (prepared)
        outGain.setTargetValue (juce::Decibels::decibelsToGain (s.outputDb + (s.matchLoudness ? autoGainDb : 0.0f)));
}

void FxChain::process (juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
{
    if (s.isNeutral() || ! prepared)
        return;
    juce::dsp::AudioBlock<float> all (buffer);
    auto channels = all.getSubsetChannelBlock (0, (size_t) juce::jmin (2, buffer.getNumChannels()));
    for (int done = 0; done < numSamples;)
    {
        const int n = juce::jmin (maxBlock, numSamples - done);
        processChunk (channels.getSubBlock ((size_t) (startSample + done), (size_t) n));
        done += n;
    }
}

void FxChain::processChunk (juce::dsp::AudioBlock<float> block)
{
    using Ctx = juce::dsp::ProcessContextReplacing<float>;
    const auto numCh = (int) block.getNumChannels();
    const auto n = (int) block.getNumSamples();
    Ctx ctx (block);

    if (s.hpOn) hp.process (ctx);
    if (s.lpOn) lp.process (ctx);
    if (s.eqOn)
    {
        if (s.low.gainDb != 0.0f) eqLow.process (ctx);
        if (s.lowMid.gainDb != 0.0f) eqLowMid.process (ctx);
        if (s.highMid.gainDb != 0.0f) eqHighMid.process (ctx);
        if (s.high.gainDb != 0.0f) eqHigh.process (ctx);
    }
    if (s.compOn)
    {
        comp.process (ctx);
        for (int i = 0; i < n; ++i)
        {
            auto g = makeup.getNextValue();
            for (int ch = 0; ch < numCh; ++ch)
                block.getChannelPointer ((size_t) ch)[i] *= g;
        }
    }
    if (s.saturation > 0.0f)
    {
        // tanh(k·x)/k: quiet parts pass unchanged, peaks get rounded off (warmth / density).
        const auto k = juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 1.0f, s.saturation) * 18.0f);
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = block.getChannelPointer ((size_t) ch);
            for (int i = 0; i < n; ++i)
                d[i] = std::tanh (k * d[i]) / k;
        }
    }
    if (s.delayOn && s.delayMix > 0.0f)
    {
        const auto fb = juce::jlimit (0.0f, 0.9f, s.delayFeedback);
        for (int i = 0; i < n; ++i)
        {
            delay.setDelay (delayTime.getNextValue());
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto* d = block.getChannelPointer ((size_t) ch);
                auto echo = delay.popSample (ch);
                delay.pushSample (ch, d[i] + echo * fb);
                d[i] += echo * s.delayMix;
            }
        }
    }
    if (s.reverbOn && s.reverbMix > 0.0f)
    {
        juce::dsp::AudioBlock<float> wetBlock (wet);
        auto w = wetBlock.getSubsetChannelBlock (0, (size_t) numCh).getSubBlock (0, (size_t) n);
        w.copyFrom (block);
        Ctx wctx (w);
        reverb.process (wctx);
        reverbHp.process (wctx);
        reverbLp.process (wctx);
        block.addProductOf (w, juce::jlimit (0.0f, 1.0f, s.reverbMix));
    }
    if (numCh == 2 && std::abs (s.width - 1.0f) >= 0.01f)
    {
        auto* l = block.getChannelPointer (0);
        auto* r = block.getChannelPointer (1);
        const auto wd = juce::jlimit (0.0f, 2.0f, s.width);
        for (int i = 0; i < n; ++i)
        {
            auto mid = 0.5f * (l[i] + r[i]), side = 0.5f * (l[i] - r[i]) * wd;
            l[i] = mid + side;
            r[i] = mid - side;
        }
    }

    const auto ceiling = juce::Decibels::decibelsToGain (juce::jmin (0.0f, s.ceilingDb));
    for (int i = 0; i < n; ++i)
    {
        const auto g = outGain.getNextValue();
        float peak = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto& x = block.getChannelPointer ((size_t) ch)[i];
            x *= g;
            peak = juce::jmax (peak, std::abs (x));
        }
        if (! s.limiterOn)
            continue;
        // Linked peak limiter: instant attack (the ceiling is never crossed), smooth release.
        limiterGain = 1.0f - (1.0f - limiterGain) * limiterRelease;
        if (peak * limiterGain > ceiling)
            limiterGain = ceiling / peak;
        if (limiterGain < 1.0f)
            for (int ch = 0; ch < numCh; ++ch)
                block.getChannelPointer ((size_t) ch)[i] *= limiterGain;
    }
}

//==============================================================================
void LaneFx::setSettings (const FxSettings& s)
{
    {
        const juce::SpinLock::ScopedLockType sl (settingsLock);
        pending = s;
    }
    dirty = true;
}

FxSettings LaneFx::getSettings() const
{
    const juce::SpinLock::ScopedLockType sl (settingsLock);
    return pending;
}

void LaneFx::prepare (double sampleRate, int maxBlockSize)
{
    // Called on the message thread before the player starts using this insert.
    chain.prepare (sampleRate, maxBlockSize);
    dirty = true;
}

void LaneFx::process (juce::AudioBuffer<float>& buffer, int numSamples)
{
    if (dirty.load())
    {
        const juce::SpinLock::ScopedTryLockType sl (settingsLock);
        if (sl.isLocked())
        {
            const bool wasActive = active.load();
            active = ! pending.isNeutral();
            chain.setSettings (pending);
            if (active.load() && ! wasActive)
                chain.reset(); // no stale reverb/delay tail from the last time it was on
            dirty = false;
        }
    }
    if (auto g = autoGain.load(); g != appliedAutoGain)
    {
        appliedAutoGain = g;
        chain.setAutoGainDb (g);
    }
    if (active.load())
        chain.process (buffer, 0, numSamples);
}

//==============================================================================
LaneFxStore::LaneFxStore()
{
    auto root = juce::JSON::parse (storeFile());
    if (auto* o = root.getProperty ("lanes", {}).getDynamicObject())
        for (auto& p : o->getProperties())
            settings[p.name.toString()] = FxSettings::fromVar (p.value);
}

LaneFxStore::~LaneFxStore()
{
    *alive = false;
    pool.removeAllJobs (true, 10000);
    if (saveDue)
    {
        toMeasure.clear();
        timerCallback();
    }
}

juce::File LaneFxStore::storeFile()
{
    // Next to the library (history.json), which lives in %LOCALAPPDATA%/Sonidus.
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Sonidus/lane-fx.json");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Sonidus/lane-fx.json");
   #endif
}

FxSettings LaneFxStore::get (const juce::File& file) const
{
    auto it = settings.find (file.getFullPathName());
    if (it != settings.end())
        return it->second;
    return FxSettings::presets().front().second;
}

void LaneFxStore::set (const juce::File& file, const FxSettings& s)
{
    const auto path = file.getFullPathName();
    auto a = get (file), b = s;
    settings[path] = s;
    if (auto it = chains.find (path); it != chains.end())
        it->second->setSettings (s);
    // Bypass only switches what is heard; anything else may change the loudness of the result.
    a.bypass = b.bypass = false;
    a.preset = b.preset = {};
    if (juce::JSON::toString (a.toVar()) != juce::JSON::toString (b.toVar()))
        scheduleMeasure (path);
    saveDue = true;
    startTimer (500); // save and measure once the user stops dragging
}

std::shared_ptr<LaneFx> LaneFxStore::live (const juce::File& file)
{
    const auto path = file.getFullPathName();
    auto& c = chains[path];
    if (c == nullptr)
        c = std::make_shared<LaneFx>();
    c->setSettings (get (file));
    if (auto it = autoGain.find (path); it != autoGain.end())
        c->setAutoGainDb (it->second);
    else if (! get (file).isNeutral() && ! isMeasuring (file))
    {
        scheduleMeasure (path);
        startTimer (50);
    }
    return c;
}

float LaneFxStore::getAutoGainDb (const juce::File& file) const
{
    auto it = autoGain.find (file.getFullPathName());
    return it != autoGain.end() ? it->second : 0.0f;
}

bool LaneFxStore::isMeasuring (const juce::File& file) const
{
    return toMeasure.count (file.getFullPathName()) > 0 || measuring.count (file.getFullPathName()) > 0;
}

void LaneFxStore::scheduleMeasure (const juce::String& path)
{
    ++generation[path];
    toMeasure.insert (path);
}

void LaneFxStore::timerCallback()
{
    stopTimer();

    for (auto& path : toMeasure)
    {
        auto s = get (juce::File (path));
        s.bypass = false;
        if (s.isNeutral() || ! s.matchLoudness)
        {
            measuring.erase (path);
            autoGain[path] = 0.0f;
            if (auto it = chains.find (path); it != chains.end())
                it->second->setAutoGainDb (0.0f);
            continue;
        }
        measuring.insert (path);
        const int gen = generation[path];
        std::weak_ptr<bool> token = alive;
        pool.addJob ([this, path, s, gen, token]
        {
            auto shouldStop = [token] { auto t = token.lock(); return t == nullptr || ! *t; };
            const auto db = measureLoudnessMatch (juce::File (path), s, shouldStop);
            juce::MessageManager::callAsync ([this, path, gen, db, token]
            {
                auto t = token.lock();
                if (t == nullptr || ! *t || generation[path] != gen)
                    return; // the store is gone, or the settings changed again meanwhile
                measuring.erase (path);
                autoGain[path] = db;
                if (auto it = chains.find (path); it != chains.end())
                    it->second->setAutoGainDb (db);
            });
        });
    }
    toMeasure.clear();

    if (! saveDue || ! persist.load())
        return;
    saveDue = false;
    auto* lanes = new juce::DynamicObject();
    for (auto& [path, s] : settings)
        if (! s.isNeutral() || s.bypass)
            if (juce::File (path).existsAsFile())
                lanes->setProperty (path, s.toVar());
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);
    root->setProperty ("lanes", juce::var (lanes));
    auto f = storeFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (juce::JSON::toString (juce::var (root)));
}

//==============================================================================
double LoudnessMeter::Biquad::process (double x, int ch)
{
    // Transposed direct form II.
    const double y = b0 * x + z1[ch];
    z1[ch] = b1 * x - a1 * y + z2[ch];
    z2[ch] = b2 * x - a2 * y;
    return y;
}

LoudnessMeter::LoudnessMeter (double rate)
{
    // libebur128's design: matches the BS.1770 48 kHz coefficients at any rate.
    {
        const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan (juce::MathConstants<double>::pi * f0 / rate);
        const double vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        shelf = { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                  2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan (juce::MathConstants<double>::pi * f0 / rate);
        const double a0 = 1.0 + k / q + k * k;
        highPass = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    step = juce::jmax (1, juce::roundToInt (rate * 0.1));
}

void LoudnessMeter::add (const juce::AudioBuffer<float>& buffer, int numSamples)
{
    const int channels = juce::jmin (2, buffer.getNumChannels());
    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const double y = highPass.process (shelf.process ((double) buffer.getSample (ch, i), ch), ch);
            acc += y * y;
        }
        if (++count == step)
        {
            sub.push_back (acc / step);
            acc = 0.0;
            count = 0;
        }
    }
}

double LoudnessMeter::getIntegratedLufs() const
{
    std::vector<double> blocks;
    for (size_t i = 3; i < sub.size(); ++i)
        blocks.push_back ((sub[i - 3] + sub[i - 2] + sub[i - 1] + sub[i]) * 0.25);
    auto lufs = [] (double ms) { return -0.691 + 10.0 * std::log10 (juce::jmax (ms, 1e-20)); };
    double sum = 0.0;
    int n = 0;
    for (auto z : blocks)
        if (lufs (z) > -70.0)
            sum += z, ++n;
    if (n == 0)
        return -70.0;
    const double relative = lufs (sum / n) - 10.0;
    sum = 0.0;
    n = 0;
    for (auto z : blocks)
        if (lufs (z) > -70.0 && lufs (z) > relative)
            sum += z, ++n;
    return n > 0 ? lufs (sum / n) : -70.0;
}

float measureLoudnessMatch (const juce::File& input, const FxSettings& settings, const std::function<bool()>& shouldStop)
{
    FxSettings s = settings;
    s.bypass = false;
    s.limiterOn = false; // measure what the chain does, not the safety limiter after the match gain
    s.outputDb = 0.0f;
    if (s.isNeutral())
        return 0.0f;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (input));
    if (reader == nullptr)
        return 0.0f;

    constexpr int block = 8192;
    FxChain chain;
    chain.prepare (reader->sampleRate, block);
    chain.setSettings (s);
    chain.reset();
    LoudnessMeter before (reader->sampleRate), after (reader->sampleRate);
    juce::AudioBuffer<float> buffer (2, block);
    for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += block)
    {
        if (shouldStop && shouldStop())
            return 0.0f;
        const int n = (int) juce::jmin ((juce::int64) block, reader->lengthInSamples - pos);
        buffer.clear();
        reader->read (&buffer, 0, n, pos, true, true);
        if (reader->numChannels == 1)
            buffer.copyFrom (1, 0, buffer, 0, 0, n);
        before.add (buffer, n);
        chain.process (buffer, 0, n);
        after.add (buffer, n);
    }
    const auto in = before.getIntegratedLufs(), out = after.getIntegratedLufs();
    if (in <= -69.0 || out <= -69.0)
        return 0.0f;
    return (float) juce::jlimit (-24.0, 24.0, in - out);
}

//==============================================================================
bool renderFxToFile (const juce::File& input, const juce::File& output, const FxSettings& settings,
                     const std::function<bool (float)>& progress, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (input));
    if (reader == nullptr)
    {
        error = tr ("Could not read ") + input.getFileName();
        return false;
    }

    FxSettings s = settings;
    s.bypass = false; // render what the chain does, even if the user was listening to the original
    const bool twoPass = s.matchLoudness && ! s.isNeutral();
    float autoGainDb = 0.0f;
    if (twoPass)
    {
        // Pass 1 (the same measurement the live lane uses): the gain that keeps the original's loudness.
        bool cancelled = false;
        autoGainDb = measureLoudnessMatch (input, s, [&]
        {
            cancelled = cancelled || (progress && ! progress (0.0f));
            return cancelled;
        });
        if (cancelled)
        {
            error = tr ("Cancelled");
            return false;
        }
    }

    output.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (output));
    if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
    {
        error = tr ("Could not create ") + output.getFullPathName();
        return false;
    }
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                   .withSampleRate (reader->sampleRate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (32)
                                                   .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr)
    {
        error = tr ("Unsupported output format");
        return false;
    }

    constexpr int block = 8192;
    FxChain chain;
    chain.prepare (reader->sampleRate, block);
    chain.setSettings (s);
    chain.setAutoGainDb (autoGainDb);
    chain.reset();

    juce::AudioBuffer<float> buffer (2, block);
    const auto total = reader->lengthInSamples;
    for (juce::int64 pos = 0; pos < total; pos += block)
    {
        const int n = (int) juce::jmin ((juce::int64) block, total - pos);
        buffer.clear();
        reader->read (&buffer, 0, n, pos, true, true);
        if (reader->numChannels == 1)
            buffer.copyFrom (1, 0, buffer, 0, 0, n);
        chain.process (buffer, 0, n);
        if (! writer->writeFromAudioSampleBuffer (buffer, 0, n))
        {
            error = tr ("Failed to write (disk full?)");
            return false;
        }
        const auto done = (float) ((double) (pos + n) / (double) juce::jmax ((juce::int64) 1, total));
        if (progress && ! progress (twoPass ? 0.5f + 0.5f * done : done))
        {
            writer.reset();
            output.deleteFile();
            error = tr ("Cancelled");
            return false;
        }
    }
    writer.reset();
    return true;
}

} // namespace sonidus
