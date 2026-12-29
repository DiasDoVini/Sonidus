#include "LiveBridge.h"
#include "I18n.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <map>

namespace sonidus
{

static bool readMidiNotes (const juce::File&, const juce::String& kind, double bpm, juce::Array<juce::var>& notes,
                           double& end);


LiveBridge::LiveBridge() : juce::Thread ("Sonidus Live bridge")
{
    startThread (juce::Thread::Priority::low);
}

LiveBridge::~LiveBridge()
{
    stopThread (3000);
}

juce::String LiveBridge::getLiveVersion() const
{
    const juce::ScopedLock sl (lock);
    return liveVersion;
}

std::optional<juce::var> LiveBridge::send (const juce::var& message, int timeoutMs)
{
    juce::StreamingSocket socket;
    if (! socket.connect ("127.0.0.1", port, 300))
        return std::nullopt;

    auto line = juce::JSON::toString (message, true) + "\n";
    if (socket.write (line.toRawUTF8(), (int) line.getNumBytesAsUTF8()) < 0)
        return std::nullopt;

    // The script answers from Live's UI loop (every ~100 ms), so allow for a few ticks.
    juce::MemoryBlock received;
    auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    char buffer[4096];
    while (juce::Time::getMillisecondCounter() < deadline && ! threadShouldExit())
    {
        auto ready = socket.waitUntilReady (true, 100);
        if (ready < 0)
            return std::nullopt;
        if (ready == 0)
            continue;
        auto n = socket.read (buffer, sizeof (buffer), false);
        if (n <= 0)
            break;
        received.append (buffer, (size_t) n);
        if (received.toString().containsChar ('\n'))
            break;
    }

    auto text = juce::String::fromUTF8 (static_cast<const char*> (received.getData()), (int) received.getSize());
    juce::var reply;
    if (text.trim().isEmpty() || juce::JSON::parse (text.trim(), reply).failed())
        return std::nullopt;
    return reply;
}

void LiveBridge::enqueue (juce::var message, Callback done)
{
    {
        const juce::ScopedLock sl (lock);
        queue.push_back ({ std::move (message), std::move (done) });
    }
    notify();
}

void LiveBridge::setSong (double tempo, int signature, const juce::var& locators, Callback done)
{
    auto* m = new juce::DynamicObject();
    m->setProperty ("cmd", "set_song");
    m->setProperty ("tempo", tempo);
    m->setProperty ("signature", signature);
    m->setProperty ("locators", locators);
    enqueue (juce::var (m), std::move (done));
}

void LiveBridge::sessionSong (const juce::String& songName, double tempo, int signature, const juce::var& stems,
                              Callback done)
{
    auto* m = new juce::DynamicObject();
    m->setProperty ("cmd", "session_song");
    m->setProperty ("song", songName);
    if (tempo > 0)
        m->setProperty ("tempo", tempo);
    if (signature > 0)
        m->setProperty ("signature", signature);
    // MIDI stems ({ "midi": path, "kind" }) travel as notes in beats at the song's tempo, which the row switches
    // Live to: then they play in step with the unwarped audio.
    juce::Array<juce::var> out;
    const int bar = signature > 0 ? signature : 4;
    if (auto* list = stems.getArray())
        for (auto& st : *list)
        {
            if (! st.hasProperty ("midi"))
            {
                out.add (st);
                continue;
            }
            juce::Array<juce::var> notes;
            double end = 0.0;
            const auto kind = st.getProperty ("kind", "keys").toString();
            if (! readMidiNotes (juce::File (st.getProperty ("midi", "").toString()), kind, tempo, notes, end))
                continue;
            auto* s = new juce::DynamicObject();
            for (auto& p : st.getDynamicObject()->getProperties())
                if (p.name.toString() != "midi")
                    s->setProperty (p.name, p.value);
            s->setProperty ("notes", notes);
            s->setProperty ("instrument", kind);
            s->setProperty ("length", juce::jmax ((double) bar, std::ceil (end / bar) * bar));
            out.add (juce::var (s));
        }
    m->setProperty ("stems", out);
    enqueue (juce::var (m), std::move (done));
}

void LiveBridge::importAudio (const juce::String& trackName, const juce::File& file, Callback done, bool muted)
{
    auto* m = new juce::DynamicObject();
    m->setProperty ("cmd", "import_audio");
    m->setProperty ("name", trackName);
    m->setProperty ("path", file.getFullPathName());
    m->setProperty ("position", 0.0);
    m->setProperty ("warp", false);
    if (muted)
        m->setProperty ("mute", true);
    enqueue (juce::var (m), std::move (done));
}

namespace
{
    struct PedalSpan { double down, up; };

    /** Sustain pedal (CC64) down/up spans of one track, in ticks. */
    std::vector<PedalSpan> sustainSpans (const juce::MidiMessageSequence& seq)
    {
        std::vector<PedalSpan> spans;
        double downAt = -1.0, last = 0.0;
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto& m = seq.getEventPointer (i)->message;
            last = juce::jmax (last, m.getTimeStamp());
            if (! m.isController() || m.getControllerNumber() != 64)
                continue;
            const bool down = m.getControllerValue() >= 64;
            if (down && downAt < 0.0)
                downAt = m.getTimeStamp();
            else if (! down && downAt >= 0.0)
            {
                spans.push_back ({ downAt, m.getTimeStamp() });
                downAt = -1.0;
            }
        }
        if (downAt >= 0.0)
            spans.push_back ({ downAt, last });
        return spans;
    }
}

/** Notes of a .mid as [pitch, start, length, velocity] in beats (`end` = last note-off, in beats). With bpm > 0
    the times go through the file's own tempo map to seconds and then to beats at `bpm`, so the notes line up with
    audio played at that tempo; with bpm == 0 the file's beats are used as they are. */
static bool readMidiNotes (const juce::File& midiFile, const juce::String& kind, double bpm,
                           juce::Array<juce::var>& notes, double& end)
{
    juce::FileInputStream in (midiFile);
    juce::MidiFile midi;
    if (! in.openedOk() || ! midi.readFrom (in))
        return false;

    const double tpq = midi.getTimeFormat() > 0 ? (double) midi.getTimeFormat() : 960.0;
    double unitsPerBeat = tpq; // timestamps are ticks...
    if (bpm > 0.0)
    {
        midi.convertTimestampTicksToSeconds(); // ...or seconds
        unitsPerBeat = 60.0 / bpm;
    }
    end = 0.0;
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*midi.getTrack (t));
        seq.updateMatchedPairs();
        const auto pedal = kind == "keys" ? sustainSpans (seq) : std::vector<PedalSpan>();

        struct N { int pitch; double start, off; int velocity; };
        std::vector<N> trackNotes;
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            auto* ev = seq.getEventPointer (i);
            if (! ev->message.isNoteOn())
                continue;
            const double start = ev->message.getTimeStamp();
            double off = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() : start + unitsPerBeat / 8.0;
            // A key released while the pedal is down keeps sounding until the pedal comes up.
            for (auto& p : pedal)
                if (off > p.down && off < p.up)
                    off = p.up;
            trackNotes.push_back ({ ev->message.getNoteNumber(), start, off, (int) ev->message.getVelocity() });
        }
        // ...but not past the next strike of the same key.
        std::map<int, size_t> lastOfPitch;
        for (size_t i = 0; i < trackNotes.size(); ++i)
        {
            auto& n = trackNotes[i];
            if (auto it = lastOfPitch.find (n.pitch); it != lastOfPitch.end())
                trackNotes[it->second].off = juce::jmin (trackNotes[it->second].off, n.start);
            lastOfPitch[n.pitch] = i;
        }
        for (auto& n : trackNotes)
        {
            const double start = n.start / unitsPerBeat, off = n.off / unitsPerBeat;
            notes.add (juce::Array<juce::var> { n.pitch, start, juce::jmax (0.01, off - start), n.velocity });
            end = juce::jmax (end, off);
        }
    }
    return true;
}

void LiveBridge::importMidi (const juce::String& trackName, const juce::File& midiFile, const juce::String& kind,
                             Callback done)
{
    // Our MIDI files are written at the project's tempo, so beats map 1:1 onto Live's grid.
    juce::Array<juce::var> notes;
    double end = 0.0;
    if (! readMidiNotes (midiFile, kind, 0.0, notes, end))
    {
        juce::MessageManager::callAsync ([done] { done (false, tr ("Could not read the MIDI")); });
        return;
    }

    auto* m = new juce::DynamicObject();
    m->setProperty ("cmd", "import_midi");
    m->setProperty ("name", trackName);
    m->setProperty ("instrument", kind);
    m->setProperty ("notes", notes);
    m->setProperty ("length", juce::jmax (4.0, std::ceil (end / 4.0) * 4.0));
    enqueue (juce::var (m), std::move (done));
}

void LiveBridge::run()
{
    while (! threadShouldExit())
    {
        std::vector<Request> pending;
        {
            const juce::ScopedLock sl (lock);
            pending.swap (queue);
        }

        for (auto& r : pending)
        {
            auto reply = send (r.message, 20000);
            bool ok = reply && (bool) reply->getProperty ("ok", false);
            juce::String msg = ! reply ? tr ("Live did not respond. Is the \"Sonidus\" Remote Script active?")
                                       : ok ? reply->getProperty ("message", "OK").toString()
                                            : reply->getProperty ("error", tr ("Live error")).toString();
            status = reply ? Status::connected : Status::unavailable;
            if (r.done)
                juce::MessageManager::callAsync ([done = r.done, ok, msg] { done (ok, msg); });
        }

        auto* ping = new juce::DynamicObject();
        ping->setProperty ("cmd", "ping");
        if (auto reply = send (juce::var (ping), 1500))
        {
            status = Status::connected;
            const juce::ScopedLock sl (lock);
            liveVersion = reply->getProperty ("live", "").toString();
        }
        else
        {
            status = Status::unavailable;
        }

        wait (3000);
    }
}

} // namespace sonidus
