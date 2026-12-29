#include "MidiInstruments.h"
#include "I18n.h"
#include "EngineClient.h"
#include "Utf8.h"
#include <array>
#include <mutex>

#if JUCE_MSVC
 #pragma warning (push)
 #pragma warning (disable: 4244 4267 4456 4701 4100 4189 4706)
#endif
#define TSF_IMPLEMENTATION
#define TSF_NO_STDIO // loaded through a JUCE stream (handles non-ASCII paths)
#include "third_party/tsf/tsf.h"
#if JUCE_MSVC
 #pragma warning (pop)
#endif

namespace sonidus
{

//==============================================================================
namespace instruments
{
    const std::vector<Patch>& catalog()
    {
        static const std::vector<Patch> patches {
            { "gm:0",   tr ("Pianos"), tr ("Acoustic piano"), 0, false },
            { "gm:1",   tr ("Pianos"), tr ("Bright piano"), 1, false },
            { "gm:2",   tr ("Pianos"), tr ("Electric grand piano"), 2, false },
            { "gm:4",   tr ("Pianos"), "Rhodes", 4, false },
            { "gm:5",   tr ("Pianos"), tr ("FM electric piano"), 5, false },
            { "gm:6",   tr ("Pianos"), tr ("Harpsichord"), 6, false },
            { "gm:7",   tr ("Pianos"), "Clavinet", 7, false },

            { "gm:16",  tr ("Organs and keys"), tr ("Hammond organ"), 16, false },
            { "gm:17",  tr ("Organs and keys"), tr ("Percussive organ"), 17, false },
            { "gm:18",  tr ("Organs and keys"), tr ("Rock organ"), 18, false },
            { "gm:19",  tr ("Organs and keys"), tr ("Church organ"), 19, false },
            { "gm:21",  tr ("Organs and keys"), tr ("Accordion"), 21, false },
            { "gm:8",   tr ("Organs and keys"), "Celesta", 8, false },
            { "gm:11",  tr ("Organs and keys"), tr ("Vibraphone"), 11, false },
            { "gm:12",  tr ("Organs and keys"), "Marimba", 12, false },
            { "gm:14",  tr ("Organs and keys"), tr ("Bells"), 14, false },

            { "gm:24",  tr ("Acoustic and electric guitars"), tr ("Nylon acoustic guitar"), 24, false },
            { "gm:25",  tr ("Acoustic and electric guitars"), tr ("Steel acoustic guitar"), 25, false },
            { "gm:26",  tr ("Acoustic and electric guitars"), tr ("Jazz guitar"), 26, false },
            { "gm:27",  tr ("Acoustic and electric guitars"), tr ("Clean guitar"), 27, false },
            { "gm:28",  tr ("Acoustic and electric guitars"), tr ("Muted guitar"), 28, false },
            { "gm:29",  tr ("Acoustic and electric guitars"), tr ("Overdrive guitar"), 29, false },
            { "gm:30",  tr ("Acoustic and electric guitars"), tr ("Distortion guitar"), 30, false },

            { "gm:33",  tr ("Basses"), tr ("Electric bass (finger)"), 33, false },
            { "gm:34",  tr ("Basses"), tr ("Electric bass (pick)"), 34, false },
            { "gm:32",  tr ("Basses"), tr ("Acoustic bass"), 32, false },
            { "gm:35",  tr ("Basses"), tr ("Fretless bass"), 35, false },
            { "gm:36",  tr ("Basses"), tr ("Slap bass"), 36, false },
            { "gm:38",  tr ("Basses"), "Synth bass 1", 38, false },
            { "gm:39",  tr ("Basses"), "Synth bass 2", 39, false },

            { "gm:48",  tr ("Strings"), tr ("Strings (ensemble)"), 48, false },
            { "gm:49",  tr ("Strings"), tr ("Slow strings"), 49, false },
            { "gm:50",  tr ("Strings"), "Synth strings", 50, false },
            { "gm:40",  tr ("Strings"), tr ("Violin"), 40, false },
            { "gm:42",  tr ("Strings"), tr ("Cello"), 42, false },
            { "gm:45",  tr ("Strings"), "Pizzicato", 45, false },
            { "gm:46",  tr ("Strings"), tr ("Harp"), 46, false },

            { "gm:61",  tr ("Brass and winds"), tr ("Brass section"), 61, false },
            { "gm:56",  tr ("Brass and winds"), tr ("Trumpet"), 56, false },
            { "gm:57",  tr ("Brass and winds"), "Trombone", 57, false },
            { "gm:60",  tr ("Brass and winds"), tr ("French horn"), 60, false },
            { "gm:65",  tr ("Brass and winds"), tr ("Alto sax"), 65, false },
            { "gm:66",  tr ("Brass and winds"), tr ("Tenor sax"), 66, false },
            { "gm:71",  tr ("Brass and winds"), tr ("Clarinet"), 71, false },
            { "gm:73",  tr ("Brass and winds"), tr ("Flute"), 73, false },

            { "gm:85",  tr ("Voices"), tr ("Voice lead"), 85, false },
            { "gm:53",  tr ("Voices"), tr ("\"Ooh\" voices"), 53, false },
            { "gm:52",  tr ("Voices"), tr ("\"Aah\" choir"), 52, false },
            { "gm:54",  tr ("Voices"), tr ("Synth voice"), 54, false },

            { "gm:80",  "Synths", tr ("Square lead"), 80, false },
            { "gm:81",  "Synths", tr ("Saw lead"), 81, false },
            { "gm:84",  "Synths", "Lead charang", 84, false },
            { "gm:87",  "Synths", tr ("Bass + fifth lead"), 87, false },

            { "gm:89",  "Pads", tr ("Warm pad"), 89, false },
            { "gm:88",  "Pads", "Pad new age", 88, false },
            { "gm:90",  "Pads", "Pad polysynth", 90, false },
            { "gm:91",  "Pads", tr ("Choir pad"), 91, false },
            { "gm:92",  "Pads", tr ("Bowed pad"), 92, false },
            { "gm:94",  "Pads", "Pad halo", 94, false },
            { "gm:95",  "Pads", "Pad sweep", 95, false },

            { "kit:0",  tr ("Drum kits"), tr ("Standard kit"), 0, true },
            { "kit:8",  tr ("Drum kits"), tr ("Room kit"), 8, true },
            { "kit:16", tr ("Drum kits"), tr ("Power kit"), 16, true },
            { "kit:24", tr ("Drum kits"), tr ("Electronic kit"), 24, true },
            { "kit:25", tr ("Drum kits"), "TR-808", 25, true },
            { "kit:32", tr ("Drum kits"), tr ("Jazz kit"), 32, true },
            { "kit:40", tr ("Drum kits"), tr ("Brushes"), 40, true },
            { "kit:48", tr ("Drum kits"), tr ("Orchestra"), 48, true },
        };
        return patches;
    }

    const Patch* find (const juce::String& id)
    {
        for (auto& p : catalog())
            if (id == p.id)
                return &p;
        return nullptr;
    }

    juce::String defaultFor (const juce::String& midiKind, const juce::String& laneName)
    {
        auto pick = [] (const juce::String& s) -> juce::String
        {
            auto k = s.toLowerCase();
            if (k.contains ("drum") || k.contains ("bateria") || k.contains ("percuss"))  return "kit:0";
            if (k.contains ("bass") || k.contains ("baixo"))                              return "gm:33";
            if (k.contains ("guitar") || k.contains ("violão") || k.contains ("violao"))  return "gm:27";
            if (k.contains ("vocal") || k.contains ("voice") || k.contains ("voz") || k.contains ("vozes")
                || k.contains ("melod") || k.contains ("sing"))                            return "gm:85";
            if (k.contains ("other") || k.contains ("outro") || k.contains ("pad") || k.contains ("string")
                || k.contains ("cordas") || k.contains ("synth"))                         return "gm:89";
            if (k.contains ("piano") || k.contains ("keys") || k.contains ("teclad"))     return "gm:0";
            return {};
        };
        // The kind decides; the name only helps when the kind is generic ("keys" is also the old catch-all).
        auto byKind = pick (midiKind);
        auto byName = pick (laneName);
        if (byKind.isNotEmpty() && ! (byKind == "gm:0" && byName.isNotEmpty()))
            return byKind;
        return byName.isNotEmpty() ? byName : juce::String ("gm:0");
    }

    juce::PopupMenu buildMenu (const juce::String& currentId, std::function<void (const juce::String&)> onPick)
    {
        juce::PopupMenu menu;
        juce::StringArray order;
        for (auto& p : catalog())
            order.addIfNotAlreadyThere (p.category);
        for (auto& category : order)
        {
            juce::PopupMenu sub;
            bool holdsCurrent = false;
            for (auto& p : catalog())
            {
                if (p.category != category)
                    continue;
                const bool ticked = currentId == p.id;
                holdsCurrent = holdsCurrent || ticked;
                sub.addItem (p.name, true, ticked, [onPick, id = juce::String (p.id)] { onPick (id); });
            }
            menu.addSubMenu (category, sub, true, nullptr, holdsCurrent);
        }
        return menu;
    }
}

//==============================================================================
namespace
{
    std::mutex bankMutex;
    std::shared_ptr<SoundBank> loadedBank;

    juce::File firstSf2In (const juce::File& dir)
    {
        if (! dir.isDirectory())
            return {};
        auto preferred = dir.getChildFile ("GeneralUser-GS.sf2");
        if (preferred.existsAsFile())
            return preferred;
        auto all = dir.findChildFiles (juce::File::findFiles, false, "*.sf2");
        all.sort();
        return all.isEmpty() ? juce::File() : all.getFirst();
    }

    struct StreamReader
    {
        static int read (void* data, void* ptr, unsigned int size)
        {
            return static_cast<juce::InputStream*> (data)->read (ptr, (int) size);
        }
        static int skip (void* data, unsigned int count)
        {
            auto* in = static_cast<juce::InputStream*> (data);
            return in->setPosition (in->getPosition() + (juce::int64) count) ? 1 : 0;
        }
    };
}

juce::File SoundBank::locate()
{
    auto settings = EngineManager::getDataDir().getChildFile ("settings.json");
    if (settings.existsAsFile())
    {
        auto path = juce::JSON::parse (settings).getProperty ("soundFont", "").toString();
        if (path.isNotEmpty() && juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
            return juce::File (path);
    }
    for (auto dir : { EngineManager::getDataDir().getChildFile ("soundfonts"),
                      EngineManager::getEngineDir().getChildFile ("data/soundfonts") })
        if (auto f = firstSf2In (dir); f.existsAsFile())
            return f;
    return {};
}

std::shared_ptr<SoundBank> SoundBank::get()
{
    const std::lock_guard<std::mutex> guard (bankMutex);
    auto file = locate();
    if (file == juce::File())
        return nullptr;
    if (loadedBank != nullptr && loadedBank->file == file)
        return loadedBank;

    juce::FileInputStream in (file);
    if (! in.openedOk())
        return nullptr;
    auto started = juce::Time::getMillisecondCounterHiRes();
    tsf_stream stream { &in, &StreamReader::read, &StreamReader::skip };
    auto* f = tsf_load (&stream);
    if (f == nullptr)
    {
        juce::Logger::writeToLog ("Sonidus: could not load SoundFont " + file.getFullPathName());
        return nullptr;
    }
    juce::Logger::writeToLog ("Sonidus: loaded SoundFont " + file.getFileName() + " in "
                              + juce::String (juce::Time::getMillisecondCounterHiRes() - started, 0) + " ms");
    std::shared_ptr<SoundBank> bank (new SoundBank());
    bank->file = file;
    bank->master = f;
    loadedBank = bank; // kept for the whole process: reopening songs is instant
    return bank;
}

SoundBank::~SoundBank()
{
    tsf_close (static_cast<tsf*> (master));
}

void* SoundBank::newPlayer() const
{
    return tsf_copy (static_cast<tsf*> (master));
}

//==============================================================================
/** What a lane plays through: the SoundFont, or the fallback synth. Audio thread after prepare(). */
class MidiLanes::Engine
{
public:
    virtual ~Engine() = default;
    virtual void prepare (double sampleRate) = 0;
    virtual void setPatch (const instruments::Patch&) = 0;
    virtual void noteOn (int key, int velocity) = 0;
    virtual void noteOff (int key) = 0;
    virtual void controller (int number, int value) = 0;
    virtual void pitchWheel (int value) = 0;
    virtual void soundsOff() = 0;
    /** Adds `n` samples into L / R. */
    virtual void render (float* left, float* right, int n) = 0;
};

namespace
{
    //==========================================================================
    class SoundFontEngine : public MidiLanes::Engine
    {
    public:
        explicit SoundFontEngine (tsf* player) : f (player) {}
        ~SoundFontEngine() override { tsf_close (f); }

        void prepare (double sampleRate) override
        {
            // Everything that allocates happens here, before the audio thread sees this engine.
            tsf_set_output (f, TSF_STEREO_INTERLEAVED, (int) sampleRate, -4.0f); // GM kits peak near 0 dBFS at full velocity
            tsf_set_max_voices (f, 128);
            tsf_channel_set_presetnumber (f, 0, 0, 0);
            tsf_channel_set_pitchrange (f, 0, 2.0f);
        }

        void setPatch (const instruments::Patch& p) override
        {
            tsf_channel_set_presetnumber (f, 0, p.program, p.drums ? 1 : 0);
        }

        void noteOn (int key, int velocity) override { tsf_channel_note_on (f, 0, key, (float) velocity / 127.0f); }
        void noteOff (int key) override { tsf_channel_note_off (f, 0, key); }
        void controller (int number, int value) override { tsf_channel_midi_control (f, 0, number, value); }
        void pitchWheel (int value) override { tsf_channel_set_pitchwheel (f, 0, value); }

        void soundsOff() override
        {
            tsf_channel_set_sustain (f, 0, 0);
            tsf_channel_sounds_off_all (f, 0);
        }

        void render (float* left, float* right, int n) override
        {
            while (n > 0)
            {
                const int m = juce::jmin (n, chunk);
                tsf_render_float (f, interleaved, m, 0);
                for (int i = 0; i < m; ++i)
                {
                    left[i] += interleaved[2 * i];
                    right[i] += interleaved[2 * i + 1];
                }
                left += m;
                right += m;
                n -= m;
            }
        }

    private:
        static constexpr int chunk = 1024;
        tsf* f;
        float interleaved[2 * chunk] {};
    };

    //==========================================================================
    /** Built-in fallback: simple subtractive / additive voices per GM family plus synthesized drums. */
    struct FallbackSound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    enum class Family { piano, bell, organ, guitar, bass, strings, brass, reed, lead, pad, voice, drums };

    Family familyOf (const instruments::Patch& p)
    {
        if (p.drums) return Family::drums;
        const int g = p.program / 8;
        switch (g)
        {
            case 0:  return Family::piano;
            case 1:  return Family::bell;
            case 2:  return Family::organ;
            case 3:  return Family::guitar;
            case 4:  return Family::bass;
            case 5:  return Family::strings;
            case 6:  return p.program >= 52 && p.program <= 54 ? Family::voice : Family::strings;
            case 7:  return Family::brass;
            case 8: case 9: return Family::reed;
            case 10: return p.program == 85 ? Family::voice : Family::lead;
            case 11: return Family::pad;
            default: return Family::lead;
        }
    }

    class FallbackVoice : public juce::SynthesiserVoice
    {
    public:
        explicit FallbackVoice (const Family& f) : family (f) {}

        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<FallbackSound*> (s) != nullptr; }

        void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
        {
            fam = family;
            const double sr = getSampleRate();
            level = 0.22f * (0.25f + 0.75f * velocity);
            phase = phase2 = 0.0;
            lp = 0.0f;
            t = 0;
            freq = juce::MidiMessage::getMidiNoteInHertz (note);

            if (fam == Family::drums)
            {
                setupDrum (note, sr);
                return;
            }

            juce::ADSR::Parameters a;
            switch (fam)
            {
                case Family::piano:   a = { 0.002f, 1.8f, 0.0f, 0.25f }; break;
                case Family::bell:    a = { 0.001f, 1.2f, 0.0f, 0.4f };  break;
                case Family::organ:   a = { 0.01f, 0.1f, 0.9f, 0.08f };  break;
                case Family::guitar:  a = { 0.002f, 1.2f, 0.0f, 0.15f }; break;
                case Family::bass:    a = { 0.004f, 0.5f, 0.55f, 0.08f }; break;
                case Family::strings: a = { 0.25f, 0.3f, 0.85f, 0.45f }; break;
                case Family::brass:   a = { 0.04f, 0.2f, 0.8f, 0.15f };  break;
                case Family::reed:    a = { 0.03f, 0.1f, 0.85f, 0.1f };  break;
                case Family::lead:    a = { 0.005f, 0.1f, 0.9f, 0.1f };  break;
                case Family::pad:     a = { 0.5f, 0.5f, 0.9f, 0.8f };    break;
                case Family::voice:   a = { 0.08f, 0.2f, 0.9f, 0.3f };   break;
                case Family::drums:   break;
            }
            env.setSampleRate (sr);
            env.setParameters (a);
            env.noteOn();
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (fam == Family::drums)
            {
                if (! allowTailOff)
                    clearCurrentNote();
                return; // one-shot: rings out on its own
            }
            if (allowTailOff)
                env.noteOff();
            else
            {
                env.reset();
                clearCurrentNote();
            }
        }

        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! isVoiceActive())
                return;
            auto* L = out.getWritePointer (0);
            auto* R = out.getWritePointer (out.getNumChannels() > 1 ? 1 : 0);
            const double sr = getSampleRate();
            for (int i = start; i < start + num; ++i)
            {
                float s;
                if (fam == Family::drums)
                {
                    s = drumSample (sr);
                    if (drumDone)
                    {
                        clearCurrentNote();
                        L[i] += s * level;
                        R[i] += s * level;
                        return;
                    }
                }
                else
                {
                    s = toneSample (sr) * env.getNextSample();
                    if (! env.isActive())
                    {
                        clearCurrentNote();
                        return;
                    }
                }
                L[i] += s * level;
                R[i] += s * level;
                ++t;
            }
        }

    private:
        static float saw (double ph) { return (float) (2.0 * ph - 1.0); }
        static float square (double ph) { return ph < 0.5 ? 1.0f : -1.0f; }
        static float sine (double ph) { return (float) std::sin (juce::MathConstants<double>::twoPi * ph); }

        float onePole (float& state, float x, double cutoff, double sr)
        {
            const float a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * juce::jmin (cutoff, sr * 0.45) / sr));
            state += a * (x - state);
            return state;
        }

        float toneSample (double sr)
        {
            const double secs = (double) t / sr;
            auto advance = [&] (double& ph, double f) { ph += f / sr; ph -= std::floor (ph); };
            float s = 0.0f;
            switch (fam)
            {
                case Family::piano:
                {
                    const float bright = (float) std::exp (-secs * 3.0);
                    s = sine (phase) + 0.45f * bright * sine (std::fmod (phase * 2.0, 1.0)) + 0.2f * bright * sine (std::fmod (phase * 3.0, 1.0));
                    advance (phase, freq);
                    break;
                }
                case Family::bell:
                    s = sine (phase) + 0.4f * (float) std::exp (-secs * 4.0) * sine (phase2);
                    advance (phase, freq);
                    advance (phase2, freq * 2.76);
                    break;
                case Family::organ:
                    s = 0.6f * sine (phase) + 0.35f * sine (std::fmod (phase * 2.0, 1.0)) + 0.2f * sine (std::fmod (phase * 4.0, 1.0));
                    advance (phase, freq);
                    break;
                case Family::guitar:
                    s = onePole (lp, saw (phase), freq * (1.5 + 10.0 * std::exp (-secs * 6.0)), sr);
                    advance (phase, freq);
                    break;
                case Family::bass:
                    s = onePole (lp, saw (phase), freq * 4.0 + 150.0, sr) * 1.4f;
                    advance (phase, freq);
                    break;
                case Family::strings:
                case Family::pad:
                    s = onePole (lp, 0.5f * (saw (phase) + saw (phase2)), fam == Family::pad ? 1200.0 : 2500.0, sr);
                    advance (phase, freq * 1.003);
                    advance (phase2, freq * 0.997);
                    break;
                case Family::brass:
                    s = onePole (lp, saw (phase), freq * (3.0 + 3.0 * juce::jmin (1.0, secs * 8.0)), sr);
                    advance (phase, freq);
                    break;
                case Family::reed:
                    s = onePole (lp, 0.6f * square (phase) + 0.4f * sine (phase), freq * 5.0, sr);
                    advance (phase, freq);
                    break;
                case Family::lead:
                    s = onePole (lp, 0.7f * square (phase), 4000.0, sr);
                    advance (phase, freq);
                    break;
                case Family::voice:
                {
                    const double vib = 1.0 + 0.004 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * secs) * juce::jmin (1.0, secs * 2.0);
                    s = onePole (lp, 0.7f * sine (phase) + 0.3f * saw (phase), 1400.0, sr);
                    advance (phase, freq * vib);
                    break;
                }
                case Family::drums:
                    break;
            }
            return s;
        }

        // Drums: a few synthesized pieces chosen by GM note number.
        enum class Piece { kick, snare, closedHat, openHat, tom, crash, ride, click };

        void setupDrum (int note, double sr)
        {
            drumDone = false;
            switch (note)
            {
                case 35: case 36: piece = Piece::kick; break;
                case 37: case 38: case 39: case 40: piece = Piece::snare; break;
                case 42: case 44: piece = Piece::closedHat; break;
                case 46: piece = Piece::openHat; break;
                case 41: case 43: case 45: case 47: case 48: case 50: piece = Piece::tom; break;
                case 49: case 52: case 55: case 57: piece = Piece::crash; break;
                case 51: case 53: case 59: piece = Piece::ride; break;
                default: piece = Piece::click; break;
            }
            // Toms: low (41) to high (50).
            freq = piece == Piece::tom ? 70.0 + (note - 41) * 14.0 : 0.0;
            decay = piece == Piece::kick ? 0.32 : piece == Piece::snare ? 0.17 : piece == Piece::closedHat ? 0.045
                  : piece == Piece::openHat ? 0.35 : piece == Piece::tom ? 0.3 : piece == Piece::crash ? 1.3
                  : piece == Piece::ride ? 0.8 : 0.06;
            juce::ignoreUnused (sr);
        }

        float drumSample (double sr)
        {
            const double secs = (double) t / sr;
            const float amp = (float) std::exp (-secs / decay * 4.6); // -40 dB at `decay`
            if (secs > decay * 1.5)
                drumDone = true;
            const float noise = rng.nextFloat() * 2.0f - 1.0f;
            auto hp = [&] (float x, double cutoff) { return x - onePole (lp, x, cutoff, sr); };
            float s = 0.0f;
            switch (piece)
            {
                case Piece::kick:
                {
                    const double f = 45.0 + 110.0 * std::exp (-secs * 30.0);
                    phase += f / sr;
                    s = 1.6f * sine (std::fmod (phase, 1.0)) * amp + (secs < 0.003 ? 0.5f * noise : 0.0f);
                    break;
                }
                case Piece::snare:
                    phase += 185.0 / sr;
                    s = 0.6f * sine (std::fmod (phase, 1.0)) * (float) std::exp (-secs * 30.0) + 0.9f * hp (noise, 1500.0) * amp;
                    break;
                case Piece::closedHat:
                case Piece::openHat:
                    s = 0.55f * hp (noise, 7000.0) * amp;
                    break;
                case Piece::tom:
                {
                    const double f = freq * (1.0 + 0.5 * std::exp (-secs * 25.0));
                    phase += f / sr;
                    s = 1.2f * sine (std::fmod (phase, 1.0)) * amp;
                    break;
                }
                case Piece::crash:
                    s = 0.45f * hp (noise, 5000.0) * amp;
                    break;
                case Piece::ride:
                    phase += 4200.0 / sr;
                    s = 0.3f * hp (noise, 6000.0) * amp + 0.12f * sine (std::fmod (phase, 1.0)) * amp;
                    break;
                case Piece::click:
                    s = 0.5f * hp (noise, 2500.0) * amp;
                    break;
            }
            return s;
        }

        const Family& family;
        Family fam = Family::piano;
        double freq = 440.0, phase = 0.0, phase2 = 0.0, decay = 0.1;
        float level = 0.2f, lp = 0.0f;
        juce::int64 t = 0;
        juce::ADSR env;
        Piece piece = Piece::click;
        bool drumDone = false;
        juce::Random rng;
    };

    class FallbackEngine : public MidiLanes::Engine
    {
    public:
        FallbackEngine()
        {
            for (int i = 0; i < 24; ++i)
                synth.addVoice (new FallbackVoice (family));
            synth.addSound (new FallbackSound());
        }

        void prepare (double sampleRate) override { synth.setCurrentPlaybackSampleRate (sampleRate); }
        void setPatch (const instruments::Patch& p) override { family = familyOf (p); }
        void noteOn (int key, int velocity) override { synth.noteOn (1, key, (float) velocity / 127.0f); }
        void noteOff (int key) override { synth.noteOff (1, key, 0.0f, true); }

        void controller (int number, int value) override
        {
            if (number == 64)
                synth.handleSustainPedal (1, value >= 64);
            else
                synth.handleController (1, number, value);
        }

        void pitchWheel (int value) override { synth.handlePitchWheel (1, value); }

        void soundsOff() override
        {
            synth.handleSustainPedal (1, false);
            synth.allNotesOff (0, false);
        }

        void render (float* left, float* right, int n) override
        {
            float* chans[] = { left, right };
            juce::AudioBuffer<float> view (chans, 2, n);
            synth.renderNextBlock (view, empty, 0, n);
        }

    private:
        Family family = Family::piano;
        juce::Synthesiser synth;
        juce::MidiBuffer empty;
    };
}

//==============================================================================
struct MidiLanes::Lane
{
    struct Event
    {
        double time;
        juce::int64 sample;
        juce::uint8 status, d1, d2;
    };

    std::vector<Event> events;
    std::unique_ptr<Engine> engine;
    std::atomic<const instruments::Patch*> pending { nullptr };
    const instruments::Patch* patch = nullptr;
    size_t cursor = 0;
    juce::int64 pos = 0;

    void apply (const instruments::Patch& p)
    {
        patch = &p;
        engine->setPatch (p);
    }

    void handle (const Event& e)
    {
        switch (e.status & 0xF0)
        {
            case 0x90:
                if (e.d2 > 0)
                {
                    engine->noteOn (e.d1, e.d2);
                    break;
                }
                [[fallthrough]];
            case 0x80:
                if (! patch->drums) // drum hits ring out (a short note-off would choke cymbals)
                    engine->noteOff (e.d1);
                break;
            case 0xB0:
                if (e.d1 != 0 && e.d1 != 32) // bank select would fight the lane's chosen instrument
                    engine->controller (e.d1, e.d2);
                break;
            case 0xE0:
                engine->pitchWheel (e.d1 | (e.d2 << 7));
                break;
            default:
                break; // program changes etc.: the lane's instrument is chosen in the Studio
        }
    }
};

MidiLanes::MidiLanes() : bank (SoundBank::get()) {}
MidiLanes::~MidiLanes() = default;

int MidiLanes::addLane (const juce::File& midiFile, const juce::String& patchId)
{
    juce::FileInputStream in (midiFile);
    juce::MidiFile midi;
    if (! in.openedOk() || ! midi.readFrom (in))
        return -1;
    midi.convertTimestampTicksToSeconds(); // honours the file's tempo map

    auto lane = std::make_unique<Lane>();
    for (int tr = 0; tr < midi.getNumTracks(); ++tr)
        for (auto* ev : *midi.getTrack (tr))
        {
            auto& m = ev->message;
            if (m.isNoteOnOrOff() || m.isController() || m.isPitchWheel())
            {
                auto* raw = m.getRawData();
                lane->events.push_back ({ m.getTimeStamp(), 0, (juce::uint8) (raw[0] & 0xF0),
                                          (juce::uint8) (m.getRawDataSize() > 1 ? raw[1] : 0),
                                          (juce::uint8) (m.getRawDataSize() > 2 ? raw[2] : 0) });
            }
        }
    // Same instant: note-offs, then controllers, then note-ons (a repeated note isn't cut by its own previous end).
    auto order = [] (const Lane::Event& e)
    {
        const int type = e.status & 0xF0;
        return type == 0x80 || (type == 0x90 && e.d2 == 0) ? 0 : type == 0x90 ? 2 : 1;
    };
    std::stable_sort (lane->events.begin(), lane->events.end(), [&] (const Lane::Event& a, const Lane::Event& b)
    {
        return a.time != b.time ? a.time < b.time : order (a) < order (b);
    });

    if (bank != nullptr)
        if (auto* player = static_cast<tsf*> (bank->newPlayer()))
            lane->engine = std::make_unique<SoundFontEngine> (player);
    if (lane->engine == nullptr)
        lane->engine = std::make_unique<FallbackEngine>();

    auto* p = instruments::find (patchId);
    lane->patch = p != nullptr ? p : instruments::find ("gm:0");
    lanes.push_back (std::move (lane));
    return (int) lanes.size() - 1;
}

double MidiLanes::getLengthSeconds() const
{
    double len = 0.0;
    for (auto& l : lanes)
        if (! l->events.empty())
            len = juce::jmax (len, l->events.back().time + (l->patch->drums ? 1.5 : 0.5)); // let the last hit ring
    return len;
}

void MidiLanes::setPatch (int lane, const juce::String& patchId)
{
    if (juce::isPositiveAndBelow (lane, (int) lanes.size()))
        if (auto* p = instruments::find (patchId))
            lanes[(size_t) lane]->pending = p;
}

void MidiLanes::prepare (double sampleRate, int)
{
    rate = sampleRate > 0 ? sampleRate : 44100.0;
    for (auto& l : lanes)
    {
        for (auto& e : l->events)
            e.sample = (juce::int64) std::llround (e.time * rate);
        l->engine->prepare (rate);
        l->apply (*l->patch);
    }
    seek (0);
}

void MidiLanes::seek (juce::int64 samplePosition)
{
    for (auto& lp : lanes)
    {
        auto& l = *lp;
        if (auto* p = l.pending.exchange (nullptr))
            l.apply (*p);
        l.engine->soundsOff();
        l.pos = samplePosition;
        l.cursor = (size_t) std::distance (l.events.begin(),
                                           std::lower_bound (l.events.begin(), l.events.end(), samplePosition,
                                                             [] (const Lane::Event& e, juce::int64 s) { return e.sample < s; }));
        if (l.patch->drums)
            continue;

        // Chase: notes still held at the new position sound again, with the pedal / bend they had.
        std::array<juce::uint8, 128> held {};
        int sustain = -1, bend = -1;
        for (size_t i = 0; i < l.cursor; ++i)
        {
            auto& e = l.events[i];
            const int type = e.status & 0xF0;
            if (type == 0x90 && e.d2 > 0)
                held[e.d1] = e.d2;
            else if (type == 0x80 || type == 0x90)
                held[e.d1] = 0;
            else if (type == 0xB0 && e.d1 == 64)
                sustain = e.d2;
            else if (type == 0xE0)
                bend = e.d1 | (e.d2 << 7);
        }
        if (sustain >= 0)
            l.engine->controller (64, sustain);
        if (bend >= 0)
            l.engine->pitchWheel (bend);
        for (int k = 0; k < 128; ++k)
            if (held[(size_t) k] > 0)
                l.engine->noteOn (k, held[(size_t) k]);
    }
}

void MidiLanes::render (int laneIndex, juce::AudioBuffer<float>& out, int numSamples)
{
    auto* L = out.getWritePointer (0);
    auto* R = out.getWritePointer (out.getNumChannels() > 1 ? 1 : 0);
    juce::FloatVectorOperations::clear (L, numSamples);
    if (R != L)
        juce::FloatVectorOperations::clear (R, numSamples);
    if (! juce::isPositiveAndBelow (laneIndex, (int) lanes.size()))
        return;

    auto& l = *lanes[(size_t) laneIndex];
    if (auto* p = l.pending.exchange (nullptr))
        l.apply (*p);

    const auto start = l.pos;
    int done = 0;
    while (l.cursor < l.events.size())
    {
        auto& e = l.events[l.cursor];
        if (e.sample >= start + numSamples)
            break;
        const int at = (int) juce::jlimit ((juce::int64) 0, (juce::int64) numSamples, e.sample - start);
        if (at > done)
        {
            l.engine->render (L + done, R + done, at - done);
            done = at;
        }
        l.handle (e);
        ++l.cursor;
    }
    if (done < numSamples)
        l.engine->render (L + done, R + done, numSamples - done);
    l.pos = start + numSamples;
}

//==============================================================================
namespace lanePrefs
{
    static juce::File fileIn (const juce::File& folder) { return folder.getChildFile ("sonidus-studio.json"); }

    juce::var read (const juce::File& songFolder, const juce::File& midiFile)
    {
        auto f = fileIn (songFolder);
        if (songFolder == juce::File() || ! f.existsAsFile())
            return {};
        return juce::JSON::parse (f).getProperty ("midiLanes", {}).getProperty (midiFile.getFileName(), {});
    }

    void write (const juce::File& songFolder, const juce::File& midiFile, const juce::Identifier& key, const juce::var& value)
    {
        if (songFolder == juce::File() || ! songFolder.isDirectory())
            return;
        auto f = fileIn (songFolder);
        auto root = f.existsAsFile() ? juce::JSON::parse (f) : juce::var();
        if (! root.isObject())
            root = juce::var (new juce::DynamicObject());
        auto lanesVar = root.getProperty ("midiLanes", {});
        if (! lanesVar.isObject())
        {
            lanesVar = juce::var (new juce::DynamicObject());
            root.getDynamicObject()->setProperty ("midiLanes", lanesVar);
        }
        auto lane = lanesVar.getProperty (midiFile.getFileName(), {});
        if (! lane.isObject())
        {
            lane = juce::var (new juce::DynamicObject());
            lanesVar.getDynamicObject()->setProperty (midiFile.getFileName(), lane);
        }
        lane.getDynamicObject()->setProperty (key, value);
        f.replaceWithText (juce::JSON::toString (root, false));
    }
}

} // namespace sonidus
