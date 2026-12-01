// Dev tool: renders an audio file through a lane FX preset, exactly like "Aplicar" in the EstÃºdio, and prints
// peak/RMS before and after. With --live it also runs the file through the real-time LaneFx in small, uneven
// blocks (as the StemPlayer does) and reports how far that is from the offline render.
//   SonidusFxRender.exe <in.wav> <out.wav> <preset name or index> [--live]
//   SonidusFxRender.exe --list
#include "LaneFx.h"
#include <iostream>

namespace
{
    struct Levels
    {
        double peakDb = -200.0, rmsDb = -200.0;
        juce::int64 overs = 0; // samples above 0 dBFS
        juce::int64 length = 0;
        double rate = 0.0;
    };

    Levels measure (const juce::File& f)
    {
        Levels l;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr)
            return l;
        l.length = r->lengthInSamples;
        l.rate = r->sampleRate;
        juce::AudioBuffer<float> b ((int) r->numChannels, 65536);
        double sum = 0.0, peak = 0.0;
        juce::int64 count = 0;
        for (juce::int64 pos = 0; pos < r->lengthInSamples; pos += 65536)
        {
            auto n = (int) juce::jmin ((juce::int64) 65536, r->lengthInSamples - pos);
            r->read (&b, 0, n, pos, true, true);
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                for (int i = 0; i < n; ++i)
                {
                    auto x = (double) b.getSample (ch, i);
                    sum += x * x;
                    peak = juce::jmax (peak, std::abs (x));
                    l.overs += std::abs (x) > 1.0 ? 1 : 0;
                    ++count;
                }
        }
        l.peakDb = 20.0 * std::log10 (juce::jmax (peak, 1e-10));
        l.rmsDb = 10.0 * std::log10 (juce::jmax (sum / (double) juce::jmax ((juce::int64) 1, count), 1e-20));
        return l;
    }

    /** Runs the file through LaneFx in uneven blocks, as the Studio would, and compares with `rendered`. */
    double compareLive (const juce::File& in, const juce::File& rendered, const sonidus::FxSettings& s)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> a (fm.createReaderFor (in)), b (fm.createReaderFor (rendered));
        if (a == nullptr || b == nullptr)
            return -1.0;
        sonidus::LaneFx fx;
        fx.prepare (a->sampleRate, 16384);
        fx.setSettings (s);
        fx.setAutoGainDb (s.matchLoudness ? sonidus::measureLoudnessMatch (in, s) : 0.0f);
        juce::AudioBuffer<float> live (2, 4096), ref (2, 4096);
        juce::Random rng (42);
        double maxDiff = 0.0;
        for (juce::int64 pos = 0; pos < a->lengthInSamples;)
        {
            auto n = (int) juce::jmin ((juce::int64) (300 + rng.nextInt (3000)), a->lengthInSamples - pos);
            live.clear();
            a->read (&live, 0, n, pos, true, true);
            if (a->numChannels == 1)
                live.copyFrom (1, 0, live, 0, 0, n);
            fx.process (live, n);
            b->read (&ref, 0, n, pos, true, true);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    maxDiff = juce::jmax (maxDiff, (double) std::abs (live.getSample (ch, i) - ref.getSample (ch, i)));
            pos += n;
        }
        return maxDiff;
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    auto& presets = sonidus::FxSettings::presets();
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    if (args.contains ("--list") || args.size() < 3)
    {
        for (int i = 0; i < (int) presets.size(); ++i)
            std::cout << i << ": " << presets[(size_t) i].first.toStdString() << "\n";
        return args.contains ("--list") ? 0 : 1;
    }

    juce::File in (args[0]), out (args[1]);
    const sonidus::FxSettings* chosen = nullptr;
    for (int i = 0; i < (int) presets.size(); ++i)
        if (presets[(size_t) i].first == args[2] || juce::String (i) == args[2])
            chosen = &presets[(size_t) i].second;
    if (chosen == nullptr)
    {
        std::cerr << "unknown preset\n";
        return 1;
    }

    juce::String error;
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    if (! sonidus::renderFxToFile (in, out, *chosen, {}, error))
    {
        std::cerr << "render failed: " << error.toStdString() << "\n";
        return 2;
    }
    auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    auto before = measure (in), after = measure (out);
    std::cout << "preset=" << chosen->preset.toStdString() << " render_ms=" << (int) ms
              << " in_peak=" << before.peakDb << " in_rms=" << before.rmsDb
              << " out_peak=" << after.peakDb << " out_rms=" << after.rmsDb << " out_overs=" << after.overs
              << " len_in=" << before.length << " len_out=" << after.length
              << " rate_in=" << before.rate << " rate_out=" << after.rate;
    std::cout << " auto_gain_db=" << sonidus::measureLoudnessMatch (in, *chosen);
    if (args.contains ("--live"))
        std::cout << " live_vs_render_maxdiff=" << compareLive (in, out, *chosen);
    std::cout << std::endl;
    return 0;
}
