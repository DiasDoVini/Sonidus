#include "Batch.h"
#include "I18n.h"
#include "Session.h"
#include "ui/DropZone.h"
#include "ui/NotesPanel.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace sonidus
{

//==============================================================================
juce::var ChainStep::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", type);
    o->setProperty ("input", input);
    o->setProperty ("label", label);
    o->setProperty ("options", options);
    return juce::var (o);
}

ChainStep ChainStep::fromVar (const juce::var& v)
{
    return { v.getProperty ("type", "").toString(), v.getProperty ("input", "").toString(),
             v.getProperty ("label", "").toString(), v.getProperty ("options", {}) };
}

const std::vector<StepTemplate>& followUpSteps()
{
    // Options mirror what each tool's panel sends, from the same saved settings. Tempo is always detected per
    // song (bpm 0): the host tempo belongs to the Live set, not to every song in the queue.
    static const std::vector<StepTemplate> list {
        { "drums", tr ("Drums → MIDI"), tr ("Transcribes the drums (Drums stem) and splits kick, snare, cymbals..."),
          "drums2midi", "Drums", tr ("Drums → MIDI"),
          [] (const juce::var& s)
          {
              auto* o = new juce::DynamicObject();
              o->setProperty ("source", "drums");
              o->setProperty ("sensitivity", s.getProperty ("drumsSensitivity", 0.5));
              o->setProperty ("export_pieces", s.getProperty ("drumsExportPieces", true));
              o->setProperty ("bpm", 0.0);
              return juce::var (o);
          } },
        { "keys", tr ("Keys → MIDI"), tr ("Transcribes the Piano stem (skipped if the song has no piano)"),
          "notes2midi", "Piano", tr ("Keys → MIDI"),
          [] (const juce::var& s) { return NotesPanel::optionsFor (s, "keys", 0.0); } },
        { "bass", tr ("Bass → MIDI"), tr ("Transcribes the Bass stem"), "notes2midi", "Bass", tr ("Bass → MIDI"),
          [] (const juce::var& s) { return NotesPanel::optionsFor (s, "bass", 0.0); } },
        { "guitar", tr ("Guitar → MIDI"), tr ("Transcribes the Guitar stem (skipped if the song has no guitar)"),
          "notes2midi", "Guitar", tr ("Guitar → MIDI"),
          [] (const juce::var& s) { return NotesPanel::optionsFor (s, "guitar", 0.0); } },
        { "other", tr ("Other → MIDI"), tr ("Transcribes the Other stem (synth, pad, strings)"),
          "notes2midi", "Other", tr ("Other → MIDI"),
          [] (const juce::var& s) { return NotesPanel::optionsFor (s, "other", 0.0); } },
        { "vocals", tr ("Vocals → MIDI"), tr ("Transcribes the lead vocal melody (Lead Vocals or Vocals stem)"),
          "notes2midi", "Lead Vocals|Vocals", tr ("Vocals → MIDI"),
          [] (const juce::var& s) { return NotesPanel::optionsFor (s, "vocals", 0.0); } },
    };
    return list;
}

const std::vector<ChainPreset>& chainPresets()
{
    static const std::vector<ChainPreset> list {
        { "sep", tr ("Separate only"), {}, tr ("Stems only") },
        { "sep_drums", tr ("Separate + Drums → MIDI"), { "drums" }, tr ("+ Drums MIDI") },
        { "sep_keysbass", tr ("Separate + Keys & Bass → MIDI"), { "keys", "bass" }, tr ("+ Keys and bass MIDI") },
        { "sep_all", tr ("Separate + MIDI for everything"), { "drums", "keys", "bass", "guitar", "other", "vocals" }, tr ("+ MIDI for everything") },
    };
    return list;
}

juce::StringArray savedChainSteps (const juce::var& settings)
{
    return juce::StringArray::fromTokens (settings.getProperty ("queueSteps", "").toString(), ",", "");
}

void saveChainSteps (juce::var& settings, const juce::StringArray& stepIds)
{
    if (auto* o = settings.getDynamicObject())
        o->setProperty ("queueSteps", stepIds.joinIntoString (","));
}

juce::String presetIdFor (const juce::StringArray& stepIds)
{
    for (auto& p : chainPresets())
        if (p.steps.size() == stepIds.size()
            && std::all_of (stepIds.begin(), stepIds.end(), [&] (const juce::String& id) { return p.steps.contains (id); }))
            return p.id;
    return {};
}

std::vector<ChainStep> buildChain (const juce::var& settings, const juce::String& model, const juce::StringArray& stepIds)
{
    auto* sep = new juce::DynamicObject();
    sep->setProperty ("preset", model.isNotEmpty() ? model : juce::String ("full6"));
    std::vector<ChainStep> chain { { "separate", {}, "Stems", juce::var (sep) } };
    for (auto& t : followUpSteps())
        if (stepIds.contains (t.id))
            chain.push_back (t.make (settings));
    return chain;
}

SongProgress songProgress (const BatchSong& song, const std::vector<JobState>& jobs, const SpeedTable& speeds)
{
    SongProgress p;
    p.state = song.state();
    p.totalSteps = (int) song.steps.size();
    p.finishedSteps = song.countFinished();
    auto progressOf = [&] (const BatchStep& step)
    {
        for (auto& j : jobs)
            if (j.localId == step.localId)
                return j.progress;
        return 0.0f;
    };
    double total = 0;
    p.remaining = estimateRemaining (song, speeds, progressOf, &total);
    p.fraction = p.state == "waiting" ? 0.0f : total > 0 ? (float) juce::jlimit (0.0, 1.0, 1.0 - p.remaining / total) : 1.0f;
    for (auto& step : song.steps)
        if (step.status == "active")
        {
            p.activeLabel = step.label;
            p.activeProgress = progressOf (step);
            for (auto& j : jobs)
                if (j.localId == step.localId)
                    p.activeMessage = j.status == "running" && j.message.isNotEmpty() ? j.message : juce::String (tr ("Waiting for the AI…"));
        }
    return p;
}

juce::String formatEta (double s)
{
    if (s < 1)
        return {};
    if (s < 60)
        return "~" + juce::String ((int) std::ceil (s / 5.0) * 5) + " s";
    if (s < 3600)
        return "~" + juce::String ((int) std::ceil (s / 60.0)) + " min";
    auto m = (int) std::ceil (s / 60.0);
    return "~" + juce::String (m / 60) + " h " + juce::String (m % 60).paddedLeft ('0', 2);
}

//==============================================================================
juce::String BatchSong::state() const
{
    bool anyWaiting = false, anyDone = false, anyFailed = false, allCancelled = ! steps.empty();
    for (auto& s : steps)
    {
        if (s.status == "active")
            return "running";
        anyWaiting |= s.status == "waiting";
        anyDone |= s.status == "done";
        anyFailed |= s.status == "error";
        allCancelled &= s.status == "cancelled" || s.status == "skipped";
    }
    if (anyWaiting)
        return anyDone || anyFailed ? "running" : "waiting"; // between two of its steps
    if (anyFailed)
        return anyDone ? "partial" : "error";
    if (! anyDone && allCancelled)
        return "cancelled";
    return "done";
}

int BatchSong::countFinished() const
{
    int n = 0;
    for (auto& s : steps)
        n += s.isFinished() ? 1 : 0;
    return n;
}

juce::String BatchSong::rootEngineId() const
{
    return ! steps.empty() && steps.front().status == "done" ? steps.front().engineId : juce::String();
}

static juce::var outputsToVar (const std::vector<JobOutput>& outs)
{
    juce::Array<juce::var> arr;
    for (auto& o : outs)
    {
        auto* oo = new juce::DynamicObject();
        oo->setProperty ("kind", o.kind);
        oo->setProperty ("name", o.name);
        oo->setProperty ("path", o.file.getFullPathName());
        arr.add (juce::var (oo));
    }
    return arr;
}

juce::var BatchSong::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("file", file.getFullPathName());
    o->setProperty ("seconds", seconds);
    juce::Array<juce::var> arr;
    for (auto& s : steps)
    {
        auto v = s.ChainStep::toVar();
        auto* so = v.getDynamicObject();
        so->setProperty ("status", s.status);
        so->setProperty ("note", s.note);
        so->setProperty ("localId", s.localId);
        so->setProperty ("engineId", s.engineId);
        so->setProperty ("startedMs", s.startedMs);
        so->setProperty ("finishedMs", s.finishedMs);
        so->setProperty ("outputs", outputsToVar (s.outputs));
        arr.add (v);
    }
    o->setProperty ("steps", arr);
    return juce::var (o);
}

BatchSong BatchSong::fromVar (const juce::var& v)
{
    BatchSong song;
    song.id = v.getProperty ("id", "").toString();
    song.file = juce::File (v.getProperty ("file", "").toString());
    song.seconds = (double) v.getProperty ("seconds", 0.0);
    if (auto* arr = v.getProperty ("steps", {}).getArray())
        for (auto& sv : *arr)
        {
            BatchStep s;
            static_cast<ChainStep&> (s) = ChainStep::fromVar (sv);
            s.status = sv.getProperty ("status", "waiting").toString();
            s.note = sv.getProperty ("note", "").toString();
            s.localId = sv.getProperty ("localId", "").toString();
            s.engineId = sv.getProperty ("engineId", "").toString();
            s.startedMs = (double) sv.getProperty ("startedMs", 0.0);
            s.finishedMs = (double) sv.getProperty ("finishedMs", 0.0);
            if (auto* outs = sv.getProperty ("outputs", {}).getArray())
                for (auto& o : *outs)
                    s.outputs.push_back ({ o.getProperty ("kind", "").toString(), o.getProperty ("name", "").toString(),
                                           juce::File (o.getProperty ("path", "").toString()) });
            song.steps.push_back (std::move (s));
        }
    return song;
}

//==============================================================================
juce::String speedKey (const ChainStep& s)
{
    auto variant = s.options.getProperty ("preset", s.options.getProperty ("instrument", "")).toString();
    return variant.isEmpty() ? s.type : s.type + "/" + variant;
}

double estimateStepSeconds (const BatchStep& step, double songSeconds, const SpeedTable& learned)
{
    // Measured on an RTX 5070 Ti (seconds of work per second of audio, model loading included).
    // Replaced by what this machine actually does as soon as one step of the kind finishes.
    static const SpeedTable defaults {
        { "separate/full6", 0.16 }, { "separate/full6_bv", 0.25 }, { "separate/fast4", 0.10 },
        { "separate/vocals2", 0.08 }, { "drums2midi", 0.12 }, { "notes2midi/keys", 0.06 }, { "notes2midi/bass", 0.025 },
    };
    auto key = speedKey (step);
    double speed = 0.15;
    if (auto it = learned.find (key); it != learned.end())
        speed = it->second;
    else if (auto d = defaults.find (key); d != defaults.end())
        speed = d->second;
    else if (auto t = defaults.find (step.type); t != defaults.end())
        speed = t->second;
    return speed * (songSeconds > 0 ? songSeconds : 240.0);
}

double estimateRemaining (const BatchSong& song, const SpeedTable& speeds,
                          const std::function<float (const BatchStep&)>& progressOf, double* totalOut)
{
    double remaining = 0, total = 0;
    const auto now = (double) juce::Time::currentTimeMillis();
    for (auto& s : song.steps)
    {
        if (s.status == "skipped" || s.status == "cancelled")
            continue;
        auto est = estimateStepSeconds (s, song.seconds, speeds);
        if (s.status == "done" || s.status == "error")
        {
            total += s.finishedMs > s.startedMs && s.startedMs > 0 ? (s.finishedMs - s.startedMs) / 1000.0 : est;
            continue;
        }
        if (s.status == "active")
        {
            auto p = (double) juce::jlimit (0.0f, 1.0f, progressOf (s));
            if (s.startedMs > 0 && p > 0.03)
            {
                // Trust the job's own pace more as it advances.
                auto projected = (now - s.startedMs) / 1000.0 / p;
                auto w = juce::jlimit (0.0, 1.0, p * 2.0);
                est = (1.0 - w) * est + w * projected;
            }
            total += est;
            remaining += est * (1.0 - p);
            continue;
        }
        total += est;
        remaining += est;
    }
    if (totalOut != nullptr)
        *totalOut = total;
    return remaining;
}

double audioFileSeconds (const juce::File& f)
{
    static juce::CriticalSection formatsLock;
    {
        const juce::ScopedLock sl (formatsLock);
        static std::unique_ptr<juce::AudioFormatManager> formats;
        if (formats == nullptr)
        {
            formats = std::make_unique<juce::AudioFormatManager>();
            formats->registerBasicFormats();
        }
        if (std::unique_ptr<juce::AudioFormatReader> r { formats->createReaderFor (f) }; r != nullptr && r->sampleRate > 0)
            return (double) r->lengthInSamples / r->sampleRate;
    }
    // Compressed formats JUCE doesn't decode here (mp3, m4a): ~192 kbit/s is close enough for an estimate.
    if (! f.hasFileExtension (".wav;.aif;.aiff;.flac"))
        return (double) f.getSize() / 24000.0;
    return 0.0;
}

juce::Array<juce::File> collectAudioFiles (const juce::StringArray& paths)
{
    juce::Array<juce::File> result;
    for (auto& p : paths)
    {
        juce::File f (p);
        if (f.isDirectory())
        {
            auto found = f.findChildFiles (juce::File::findFiles, true, "*");
            juce::Array<juce::File> audio;
            for (auto& c : found)
                if (DropZone::isAudioFile (c))
                    audio.add (c);
            // Natural order, like Explorer: "2 - x" before "10 - x".
            std::sort (audio.begin(), audio.end(), [] (const juce::File& a, const juce::File& b)
                       { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });
            result.addArray (audio);
        }
        else if (DropZone::isAudioFile (f))
            result.add (f);
    }
    // Same song twice (a folder and a file inside it) only once.
    juce::Array<juce::File> unique;
    for (auto& f : result)
        if (! unique.contains (f))
            unique.add (f);
    return unique;
}

//==============================================================================
// Session: the queue part.

namespace
{
    bool outputMatches (const JobOutput& o, const juce::String& name)
    {
        return o.name.equalsIgnoreCase (name) || o.name.startsWithIgnoreCase (name + " (");
    }

    /** The file a step runs on, or a note saying why there is none. */
    juce::File resolveInput (const BatchSong& song, size_t index, juce::String& whyNot)
    {
        auto& step = song.steps[index];
        if (step.input.isEmpty())
            return song.file;

        bool earlierFailed = false;
        for (auto& name : juce::StringArray::fromTokens (step.input, "|", ""))
            for (size_t i = 0; i < index; ++i)
            {
                auto& prev = song.steps[i];
                earlierFailed |= prev.status == "error" || prev.status == "cancelled";
                for (auto& o : prev.outputs)
                    if (o.kind == "audio" && outputMatches (o, name) && o.file.existsAsFile())
                        return o.file;
            }
        whyNot = earlierFailed ? juce::String (tr ("the previous step did not finish"))
                               : tr ("no stem ") + step.input.replace ("|", " / ") + tr (" in this song");
        return {};
    }
}

void Session::enqueue (const juce::Array<juce::File>& songs, const std::vector<ChainStep>& chain)
{
    if (songs.isEmpty() || chain.empty())
        return;
    std::vector<double> lengths; // header reads stay outside the lock the polling thread needs
    for (auto& f : songs)
        lengths.push_back (audioFileSeconds (f));
    {
        const juce::ScopedLock sl (lock);
        for (int n = 0; n < songs.size(); ++n)
        {
            auto& f = songs.getReference (n);
            BatchSong song;
            song.id = "song" + juce::String (nextSongId++) + "_" + juce::String (juce::Time::currentTimeMillis());
            song.file = f;
            song.seconds = lengths[(size_t) n];
            for (auto& c : chain)
            {
                BatchStep s;
                static_cast<ChainStep&> (s) = c;
                song.steps.push_back (std::move (s));
            }
            batch.push_back (std::move (song));
        }
    }
    engine->ensureRunning();
    changed();
    notify();
}

void Session::cancelSong (const juce::String& songId)
{
    juce::StringArray toCancel;
    {
        const juce::ScopedLock sl (lock);
        for (auto& song : batch)
        {
            if (songId.isNotEmpty() && song.id != songId)
                continue;
            for (auto& s : song.steps)
            {
                if (s.status == "waiting")
                {
                    s.status = "cancelled";
                    s.note = tr ("Cancelled");
                }
                else if (s.status == "active")
                    toCancel.add (s.localId); // flips to cancelled once the engine confirms
            }
        }
    }
    changed();
    for (auto& id : toCancel)
        cancel (id);
}

void Session::retrySong (const juce::String& songId)
{
    {
        const juce::ScopedLock sl (lock);
        for (auto& song : batch)
        {
            if (song.id != songId || song.state() == "running")
                continue;
            for (auto& s : song.steps)
                if (s.status != "done")
                {
                    s.status = "waiting";
                    s.note.clear();
                    s.localId.clear();
                    s.engineId.clear();
                    s.startedMs = s.finishedMs = 0;
                }
        }
    }
    engine->ensureRunning();
    changed();
    notify();
}

void Session::removeSong (const juce::String& songId)
{
    const juce::ScopedLock sl (lock);
    batch.erase (std::remove_if (batch.begin(), batch.end(),
                                 [&] (const BatchSong& s) { return s.id == songId && s.state() != "running"; }),
                 batch.end());
    changed();
}

void Session::moveSong (const juce::String& songId, int delta)
{
    const juce::ScopedLock sl (lock);
    for (int i = 0; i < (int) batch.size(); ++i)
        if (batch[(size_t) i].id == songId)
        {
            auto j = juce::jlimit (0, (int) batch.size() - 1, i + delta);
            std::swap (batch[(size_t) i], batch[(size_t) j]);
            break;
        }
    changed();
}

void Session::clearFinishedSongs()
{
    const juce::ScopedLock sl (lock);
    batch.erase (std::remove_if (batch.begin(), batch.end(), [] (const BatchSong& s)
                                 { auto st = s.state(); return st != "running" && st != "waiting"; }),
                 batch.end());
    changed();
}

std::vector<BatchSong> Session::batchSnapshot() const
{
    const juce::ScopedLock sl (lock);
    return batch;
}

SpeedTable Session::getSpeeds() const
{
    const juce::ScopedLock sl (lock);
    return speeds;
}

juce::var Session::batchToVar() const
{
    const juce::ScopedLock sl (lock);
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> songs;
    for (auto& s : batch)
        songs.add (s.toVar());
    o->setProperty ("songs", songs);
    auto* sp = new juce::DynamicObject();
    for (auto& [k, v] : speeds)
        sp->setProperty (k, v);
    o->setProperty ("speeds", juce::var (sp));
    return juce::var (o);
}

void Session::restoreBatch (const juce::var& v)
{
    {
        const juce::ScopedLock sl (lock);
        batch.clear();
        if (auto* arr = v.getProperty ("songs", {}).getArray())
            for (auto& sv : *arr)
            {
                auto song = BatchSong::fromVar (sv);
                if (song.id.isEmpty())
                    continue;
                for (auto& s : song.steps)
                {
                    if (s.status != "active")
                        continue;
                    // Saved mid-step: pick the job up again. Polling finds it if the engine still has it (it may even
                    // have finished while the set was closed); otherwise the 404 path submits it again.
                    bool known = false;
                    for (auto& j : jobs)
                        known |= j.localId == s.localId;
                    if (known)
                        continue;
                    juce::String whyNot;
                    JobState job;
                    job.localId = s.localId.isNotEmpty() ? s.localId : "job" + juce::String (nextId++);
                    s.localId = job.localId;
                    job.engineId = s.engineId;
                    job.type = s.type;
                    job.options = s.options;
                    job.group = song.id;
                    job.title = song.file.getFileNameWithoutExtension() + "  ·  "_u + s.label;
                    job.input = resolveInput (song, (size_t) (&s - song.steps.data()), whyNot);
                    job.status = s.engineId.isNotEmpty() ? "queued" : "pending";
                    job.message = tr ("Resuming");
                    jobs.insert (jobs.begin(), std::move (job));
                }
                batch.push_back (std::move (song));
            }
        speeds.clear();
        if (auto* sp = v.getProperty ("speeds", {}).getDynamicObject())
            for (auto& p : sp->getProperties())
                speeds[p.name.toString()] = (double) p.value;
    }
    changed();
    notify();
}

void Session::advanceBatch()
{
    const bool engineFailed = engine->getStatus() == EngineManager::Status::failed;
    const auto now = (double) juce::Time::currentTimeMillis();
    bool any = false;

    const juce::ScopedLock sl (lock);
    if (batch.empty())
        return;

    auto findJob = [this] (const juce::String& id) -> JobState*
    {
        for (auto& j : jobs)
            if (j.localId == id)
                return &j;
        return nullptr;
    };

    // 1. Follow the step that is running.
    bool busy = false;
    for (auto& song : batch)
        for (size_t i = 0; i < song.steps.size(); ++i)
        {
            auto& step = song.steps[i];
            if (step.status != "active")
                continue;
            auto* job = findJob (step.localId);
            if (job == nullptr)
            {
                // Removed from the results list by hand (only possible once finished): nothing left to follow.
                step.status = "error";
                step.note = tr ("Removed from the list");
                any = true;
                continue;
            }
            if (step.engineId != job->engineId)
                step.engineId = job->engineId, any = true;
            if (step.startedMs <= 0 && job->status == "running")
                step.startedMs = now, any = true;

            if (job->status == "done")
            {
                step.status = "done";
                step.outputs = job->outputs;
                step.finishedMs = now;
                if (step.startedMs > 0 && song.seconds > 1.0)
                {
                    auto speed = (now - step.startedMs) / 1000.0 / song.seconds;
                    auto key = speedKey (step);
                    auto it = speeds.find (key);
                    speeds[key] = it == speeds.end() ? speed : 0.5 * it->second + 0.5 * speed;
                }
                any = true;
            }
            else if (job->status == "error")
            {
                step.status = "error";
                step.note = job->error.isNotEmpty() ? job->error : job->message;
                step.finishedMs = now;
                any = true;
            }
            else if (job->status == "cancelled")
            {
                step.status = "cancelled";
                step.note = tr ("Cancelled");
                for (auto& later : song.steps) // cancelling a song's job cancels the rest of that song
                    if (later.status == "waiting")
                        later.status = "cancelled", later.note = tr ("Cancelled");
                any = true;
            }
            else
                busy = true;
        }

    // 2. Start the next step: one queue job in the engine at a time, so songs finish in order (the first song is
    //    ready while the rest still run) and cancelling or reordering never has to chase jobs in the engine.
    //    A failed engine pauses the queue instead of failing every remaining song.
    if (! busy && ! engineFailed)
    {
        for (auto& song : batch)
        {
            for (size_t i = 0; i < song.steps.size() && ! busy; ++i)
            {
                auto& step = song.steps[i];
                if (step.status != "waiting")
                    continue;
                juce::String whyNot;
                auto input = resolveInput (song, i, whyNot);
                if (input == juce::File() || ! input.existsAsFile())
                {
                    step.status = "skipped";
                    step.note = input == juce::File() ? whyNot : tr ("file not found: ") + input.getFileName();
                    any = true;
                    continue;
                }
                JobState job;
                job.localId = "job" + juce::String (nextId++) + "_" + juce::String (juce::Time::currentTimeMillis());
                job.type = step.type;
                job.input = input;
                job.options = step.options;
                job.group = song.id;
                job.title = song.file.getFileNameWithoutExtension() + "  ·  "_u + step.label;
                job.status = "pending";
                job.message = tr ("Waiting for the AI engine");
                step.status = "active";
                step.localId = job.localId;
                step.engineId.clear();
                step.startedMs = step.finishedMs = 0;
                jobs.insert (jobs.begin(), std::move (job));
                busy = any = true;
            }
            if (busy)
                break;
        }
        if (busy)
            engine->ensureRunning();
    }

    if (any)
        changed();
}

} // namespace sonidus
