// Dev tool: renders the plugin editor to a PNG without a host, to check the UI.
//   SonidusSnapshot.exe <out.png> [page=home|library|studio|queue|tools|tool:<id>] [tool=<n>] [studio=<historyId>]
//                       [select=<lane>] [size=<w>x<h>] [click=<button text>#<n>] [session=<jobs.json>] [file=<path>]
// playtest: drives the processor like an audio device. To test the MIDI instruments without the library:
//   playtest midi=<file.mid>[|<patch id>] ... audio=<stem.wav> ... [mutestems] [from=<s>] [seconds=<n>|all]
//            [wav=<out.wav>]   -> renders what the Estudio would play to a WAV and logs CPU time per block.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "MidiInstruments.h"

class SnapshotApp : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override { return "SonidusSnapshot"; }
    const juce::String getApplicationVersion() override { return "1"; }

    void initialise (const juce::String& commandLine) override
    {
        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        out = juce::File (args.isEmpty() ? "snapshot.png" : args[0].unquoted());

        logger.reset (new juce::FileLogger (out.withFileExtension ("log"), "snapshot", 0));
        juce::Logger::setCurrentLogger (logger.get());
        sonidus::EngineManager::launchAllowed = false; // never start an engine on the real port from a dev tool
        processor = std::make_unique<SonidusProcessor>();
        processor->getUiSettings().getDynamicObject()->removeProperty ("toolName"); // tool=<n> below wins
        if (args.contains ("drums"))
            processor->getUiSettings().getDynamicObject()->setProperty ("tool", 1);
        // file=<path>: the panels only restore a remembered file that passes DropZone::isAudioFile,
        // so the snapshot shows whether that file would be accepted by drag & drop / the chooser.
        for (auto a : args)
        {
            a = a.unquoted();
            if (a.startsWith ("tool="))
                processor->getUiSettings().getDynamicObject()->setProperty ("tool", a.fromFirstOccurrenceOf ("=", false, false).getIntValue());
            if (a.startsWith ("page=")) // home | library | studio | queue | tools | tool:<action id>
                processor->getUiSettings().getDynamicObject()->setProperty ("page", a.fromFirstOccurrenceOf ("=", false, false));
            if (a.startsWith ("size=")) // e.g. size=760x520, to check small plugin windows
                snapshotSize = { a.fromFirstOccurrenceOf ("=", false, false).upToFirstOccurrenceOf ("x", false, true).getIntValue(),
                                 a.fromFirstOccurrenceOf ("x", false, true).getIntValue() };
            if (a.startsWith ("select=")) // select=<lane index> in the Estudio
                selectLane = a.fromFirstOccurrenceOf ("=", false, false).getIntValue();
            if (a.startsWith ("studio="))
            {
                processor->getUiSettings().getDynamicObject()->setProperty ("studioEntry", a.fromFirstOccurrenceOf ("=", false, false));
                processor->getUiSettings().getDynamicObject()->setProperty ("tool", 4);
            }
            if (a == "audiotest")
                audioTest = true;
            if (a == "playtest")
                playTest = true;
            if (a.startsWith ("click="))
                clickButton = a.fromFirstOccurrenceOf ("=", false, false);
            if (a.startsWith ("play="))
                playAt = a.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
            if (a.startsWith ("midi="))
                midiArgs.add (a.fromFirstOccurrenceOf ("=", false, false));
            if (a.startsWith ("audio="))
                audioArgs.add (a.fromFirstOccurrenceOf ("=", false, false));
            if (a.startsWith ("wav="))
                wavOut = juce::File (a.fromFirstOccurrenceOf ("=", false, false));
            if (a.startsWith ("from="))
                playFrom = a.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
            if (a.startsWith ("seconds="))
                playSeconds = a.fromFirstOccurrenceOf ("=", false, false) == "all" ? -1.0
                                                                                    : a.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
            if (a == "mutestems")
                muteStems = true;
            if (a.startsWith ("prefstest=")) // lane choices saved next to a song: write, then read back
            {
                juce::File dir (a.fromFirstOccurrenceOf ("=", false, false)), mid (dir.getChildFile ("x.mid"));
                sonidus::lanePrefs::write (dir, mid, "instrument", "gm:4");
                sonidus::lanePrefs::write (dir, mid, "mute", false);
                sonidus::lanePrefs::write (dir, mid, "gain", 0.5);
                juce::Logger::writeToLog ("prefs read back: " + juce::JSON::toString (sonidus::lanePrefs::read (dir, mid), true)
                                          + " file: " + dir.getChildFile ("sonidus-studio.json").loadFileAsString());
            }
        }
        for (auto a : args)
            if ((a = a.unquoted()).startsWith ("file="))
            {
                auto path = a.fromFirstOccurrenceOf ("file=", false, false);
                processor->getUiSettings().getDynamicObject()->setProperty ("lastSeparateFile", path);
                processor->getUiSettings().getDynamicObject()->setProperty ("lastDrumsFile", path);
            }

        // Fake history so the results list has content.
        auto demo = juce::JSON::parse (juce::String::fromUTF8 (R"json([
          {"localId":"a","type":"separate","title":"Aquele Abraço  ·  Stems","status":"done","message":"Concluído · sem conteúdo: Piano",
           "outputs":[{"kind":"audio","name":"Lead Vocals","path":"C:/x/a.wav"},{"kind":"audio","name":"Backing Vocals","path":"C:/x/b.wav"},
                      {"kind":"audio","name":"Drums","path":"C:/x/c.wav"},{"kind":"audio","name":"Bass","path":"C:/x/d.wav"},
                      {"kind":"audio","name":"Guitar","path":"C:/x/e.wav"},{"kind":"audio","name":"Other","path":"C:/x/f.wav"}]},
          {"localId":"b","type":"drums2midi","title":"Aquele Abraço  ·  Bateria → MIDI","status":"done","message":"Concluído",
           "outputs":[{"kind":"midi","name":"Drums MIDI (2669 notas, 116.0 BPM)","path":"C:/x/g.mid"},{"kind":"audio","name":"Kick","path":"C:/x/h.wav"}]}
        ])json"));
        for (auto a : args)
            if ((a = a.unquoted()).startsWith ("session="))
                demo = juce::JSON::parse (juce::File (a.fromFirstOccurrenceOf ("=", false, false)));
        processor->getSession().restore (demo);
        processor->getSession().submit ("separate", juce::File ("C:/Musicas/Ao Vivo - Ensaio.wav"), juce::var (new juce::DynamicObject()));

        editor.reset (processor->createEditor());
        editor->setSize (snapshotSize.x, snapshotSize.y);
        if (playAt >= 0)
            processor->getPlayer().setPosition (playAt);
        window = std::make_unique<juce::DocumentWindow> ("snap", juce::Colours::black, 0);
        window->setContentNonOwned (editor.get(), true);
        window->setTopLeftPosition (-3000, -3000); // off-screen
        window->setVisible (true);
        startTimer (2500);
    }

    // click=<button text>#<n>: presses the n-th button with that text, like a user would, before the snapshot.
    void clickNamedButton()
    {
        auto text = clickButton.upToFirstOccurrenceOf ("#", false, false);
        auto n = clickButton.contains ("#") ? clickButton.fromFirstOccurrenceOf ("#", false, false).getIntValue() : 0;
        std::vector<juce::Button*> found;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == text && b->isShowing())
                found.push_back (b);
            for (auto* child : c.getChildren())
                walk (*child);
        };
        walk (*editor);
        juce::Logger::writeToLog ("buttons found: " + juce::String ((int) found.size()));
        if (juce::isPositiveAndBelow (n, (int) found.size()))
            found[(size_t) n]->triggerClick();
    }

    void walkStudio (juce::Component& c)
    {
        if (auto* studio = dynamic_cast<sonidus::StudioView*> (&c))
            studio->selectTrack (selectLane);
        for (auto* child : c.getChildren())
            walkStudio (*child);
    }

    // Drives the processor like an audio device would and reports what the Studio player outputs.
    void runPlayTest()
    {
        auto& player = processor->getPlayer();
        processor->prepareToPlay (48000.0, 512);
        if (! midiArgs.isEmpty() || ! audioArgs.isEmpty())
        {
            juce::Array<juce::File> audio;
            for (auto& a : audioArgs)
                audio.add (juce::File (a));
            player.load (audio);
            auto t0 = juce::Time::getMillisecondCounterHiRes();
            auto lanes = std::make_unique<sonidus::MidiLanes>();
            for (auto& m : midiArgs)
            {
                juce::File f (m.upToFirstOccurrenceOf ("|", false, false));
                auto patch = m.contains ("|") ? m.fromFirstOccurrenceOf ("|", false, false)
                                              : sonidus::instruments::defaultFor ({}, f.getFileNameWithoutExtension());
                juce::Logger::writeToLog ("lane " + juce::String (lanes->addLane (f, patch)) + " " + f.getFileName() + " -> " + patch);
            }
            juce::Logger::writeToLog ("soundfont=" + (lanes->usesSoundFont() ? sonidus::SoundBank::locate().getFullPathName() : juce::String ("<none: fallback synth>"))
                                      + " setupMs=" + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 1));
            player.setMidiLanes (std::move (lanes));
            if (muteStems)
                for (int i = 0; i < audio.size(); ++i)
                    player.setStemMute (i, true);
        }
        juce::Logger::writeToLog ("stems=" + juce::String (player.getNumStems()) + " length=" + juce::String (player.getLength()));
        if (playFrom > 0)
            player.setPosition (playFrom);
        player.play();

        const double rate = 48000.0;
        const int blockSize = 512;
        const double seconds = playSeconds < 0 ? player.getLength() - playFrom : playSeconds;
        const int numBlocks = (int) std::ceil (seconds * rate / blockSize);
        std::unique_ptr<juce::AudioFormatWriter> writer;
        if (wavOut != juce::File())
        {
            wavOut.deleteFile();
            std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (wavOut);
            writer = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rate)
                                                                     .withNumChannels (2).withBitsPerSample (24));
        }

        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        double sumSq = 0.0, peak = 0.0, busy = 0.0, worst = 0.0;
        juce::int64 n = 0;
        for (int block = 0; block < numBlocks; ++block)
        {
            buffer.clear();
            auto start = juce::Time::getHighResolutionTicks();
            processor->processBlock (buffer, midi);
            auto secs = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
            busy += secs;
            worst = juce::jmax (worst, secs);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < blockSize; ++i)
                {
                    auto s = buffer.getSample (ch, i);
                    sumSq += s * s, ++n;
                    peak = juce::jmax (peak, (double) std::abs (s));
                }
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (buffer, 0, blockSize);
            if (block % 60 == 0)
                juce::Thread::sleep (20); // give the read-ahead thread time, like real time would
        }
        writer.reset();
        const double audioSecs = numBlocks * (double) blockSize / rate;
        juce::Logger::writeToLog ("playing=" + juce::String ((int) player.isPlaying()) + " position=" + juce::String (player.getPosition())
                                  + " rmsDb=" + juce::String (juce::Decibels::gainToDecibels (std::sqrt (sumSq / (double) juce::jmax ((juce::int64) 1, n))))
                                  + " peakDb=" + juce::String (juce::Decibels::gainToDecibels (peak)));
        juce::Logger::writeToLog ("cpu: rendered " + juce::String (audioSecs, 1) + " s in " + juce::String (busy * 1000.0, 1)
                                  + " ms of processBlock = " + juce::String (100.0 * busy / audioSecs, 2) + "% of real time; worst block "
                                  + juce::String (worst * 1000.0, 3) + " ms (budget " + juce::String (1000.0 * blockSize / rate, 2) + " ms)");
    }

    // Opens the default audio devices the way the standalone app does (2 in / 2 out), then output-only.
    void runAudioTest()
    {
        {
            juce::AudioDeviceManager dm;
            for (auto* type : dm.getAvailableDeviceTypes())
            {
                type->scanForDevices();
                juce::Logger::writeToLog ("TYPE " + type->getTypeName() + " outs=[" + type->getDeviceNames (false).joinIntoString (" | ")
                                          + "] defaultOut=" + juce::String (type->getDefaultDeviceIndex (false))
                                          + " ins=[" + type->getDeviceNames (true).joinIntoString (" | ") + "]");
            }
        }
        for (int inputs : { 2, 0 })
        {
            juce::AudioDeviceManager dm;
            auto err = dm.initialiseWithDefaultDevices (inputs, 2);
            auto* dev = dm.getCurrentAudioDevice();
            juce::Logger::writeToLog ("in=" + juce::String (inputs) + " type=" + dm.getCurrentAudioDeviceType()
                                      + " error='" + err + "' device=" + (dev ? dev->getName() : juce::String ("<none>"))
                                      + " rate=" + juce::String (dev ? dev->getCurrentSampleRate() : 0.0)
                                      + " outs=" + juce::String (dev ? dev->getActiveOutputChannels().countNumberOfSetBits() : 0)
                                      + " ins=" + juce::String (dev ? dev->getActiveInputChannels().countNumberOfSetBits() : 0));
            juce::AudioDeviceManager::AudioDeviceSetup setup;
            dm.getAudioDeviceSetup (setup);
            juce::Logger::writeToLog ("   setup in='" + setup.inputDeviceName + "' out='" + setup.outputDeviceName + "'");
        }
    }

    void timerCallback() override
    {
        stopTimer();
        if (audioTest)
        {
            audioTest = false;
            runAudioTest();
        }
        if (playTest)
        {
            playTest = false;
            runPlayTest();
        }
        if (selectLane >= 0)
        {
            walkStudio (*editor);
            selectLane = -1;
            startTimer (800);
            return;
        }
        if (clickButton.isNotEmpty() && ! clicked)
        {
            clicked = true;
            clickNamedButton();
            startTimer (2500);
            return;
        }
        // Debug aid: SONIDUS_PROBE=x,y logs every visible component under that editor pixel
        // (handy for finding which component paints a stray mark in a render).
        if (auto probe = juce::SystemStats::getEnvironmentVariable ("SONIDUS_PROBE", ""); probe.isNotEmpty())
        {
            juce::Point<int> pt (probe.upToFirstOccurrenceOf (",", false, false).getIntValue(), probe.fromFirstOccurrenceOf (",", false, false).getIntValue());
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                if (c.isShowing() && editor->getLocalArea (&c, c.getLocalBounds()).contains (pt))
                    juce::Logger::writeToLog ("probe: " + juce::String (typeid (c).name()) + " '" + c.getName() + "' " + editor->getLocalArea (&c, c.getLocalBounds()).toString());
                for (auto* child : c.getChildren())
                    walk (*child);
            };
            walk (*editor);
        }
        auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (img, os);
        os.flush();
        quit();
    }

    void shutdown() override
    {
        window.reset();
        editor.reset();
        processor.reset();
        juce::Logger::setCurrentLogger (nullptr);
    }

private:
    juce::File out;
    std::unique_ptr<juce::FileLogger> logger;
    double playAt = -1.0;
    juce::Point<int> snapshotSize { 1200, 800 };
    int selectLane = -1;
    double playFrom = 0.0, playSeconds = 4.0;
    juce::StringArray midiArgs, audioArgs;
    juce::File wavOut;
    bool muteStems = false;
    juce::String clickButton;
    bool clicked = false;
    bool playTest = false;
    bool audioTest = false;
    std::unique_ptr<SonidusProcessor> processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::unique_ptr<juce::DocumentWindow> window;
};

START_JUCE_APPLICATION (SnapshotApp)
