#include "Session.h"
#include "I18n.h"
#include "NoteInstruments.h"

namespace sonidus
{

static juce::String titleFor (const juce::String& type, const juce::File& input, const juce::var& options)
{
    juce::String tool ("Stems");
    if (type == "drums2midi")
        tool = tr ("Drums → MIDI");
    else if (type == "notes2midi")
        tool = noteinstruments::toolLabel (options.getProperty ("instrument", "keys").toString());
    else if (type == "midi2sheet")
        tool = tr ("Sheet music");
    else if (type == "analyze")
        tool = tr ("BPM and key");
    else if (type == "chords")
        tool = tr ("BPM, key and chords");
    else if (type == "click")
        tool = tr ("Click and guides");
    else if (type == "vsexport")
        tool = tr ("Export VS");
    else if (type == "enhance")
        tool = tr ("Audio treatment");
    else if (type == "fx")
        tool = tr ("Effects: ") + options.getProperty ("preset", "").toString().upToFirstOccurrenceOf (" *", false, false);
    else if (type == "transpose")
    {
        const int n = (int) options.getProperty ("semitones", 0);
        tool = tr ("Transpose (") + (n > 0 ? "+" : "") + juce::String (n) + ")";
        if (options.hasProperty ("base"))
            return options.getProperty ("base", "").toString() + "  ·  "_u + tool;
    }
    auto song = options.getProperty ("title", "").toString();
    if (song.isNotEmpty())
        return song + "  ·  "_u + tool;
    return input.getFileNameWithoutExtension() + "  ·  "_u + tool;
}

Session::Session() : juce::Thread ("Sonidus jobs")
{
    startThread (juce::Thread::Priority::low);
}

Session::~Session()
{
    stopThread (3000);
}

void Session::submit (const juce::String& type, const juce::File& input, const juce::var& options)
{
    JobState job;
    job.type = type;
    job.input = input;
    job.options = options;
    job.title = titleFor (type, input, options);
    job.status = "pending";
    job.message = tr ("Waiting for the AI engine");

    {
        const juce::ScopedLock sl (lock);
        job.localId = "job" + juce::String (nextId++) + "_" + juce::String (juce::Time::currentTimeMillis());
        jobs.insert (jobs.begin(), std::move (job));
    }
    engine->ensureRunning();
    changed();
    notify();
}

void Session::cancel (const juce::String& localId)
{
    juce::String engineId;
    {
        const juce::ScopedLock sl (lock);
        for (auto& j : jobs)
        {
            if (j.localId != localId || ! j.isActive())
                continue;
            if (j.engineId.isEmpty())
            {
                j.status = "cancelled";
                j.message = tr ("Cancelled");
            }
            else
            {
                engineId = j.engineId;
                j.message = tr ("Cancelling…");
            }
        }
    }
    changed();
    if (engineId.isNotEmpty())
    {
        // Network call off the message thread.
        juce::Thread::launch ([engineId, mgr = engine] { mgr->getClient().cancel (engineId); });
    }
}

void Session::remove (const juce::String& localId)
{
    const juce::ScopedLock sl (lock);
    jobs.erase (std::remove_if (jobs.begin(), jobs.end(),
                                [&] (const JobState& j) { return j.localId == localId && ! j.isActive(); }),
                jobs.end());
    changed();
}

void Session::clearFinished()
{
    const juce::ScopedLock sl (lock);
    jobs.erase (std::remove_if (jobs.begin(), jobs.end(), [] (const JobState& j) { return ! j.isActive(); }),
                jobs.end());
    changed();
}

std::vector<JobState> Session::snapshot() const
{
    const juce::ScopedLock sl (lock);
    return jobs;
}

juce::var Session::toVar() const
{
    juce::Array<juce::var> arr;
    const juce::ScopedLock sl (lock);
    for (auto& j : jobs)
        if (j.status == "done")
            arr.add (j.toVar());
    return arr;
}

void Session::restore (const juce::var& v)
{
    const juce::ScopedLock sl (lock);
    jobs.clear();
    if (auto* arr = v.getArray())
        for (auto& item : *arr)
        {
            auto j = JobState::fromVar (item);
            if (j.localId.isEmpty())
                j.localId = "job" + juce::String (nextId++);
            jobs.push_back (std::move (j));
        }
    changed();
}

void Session::run()
{
    while (! threadShouldExit())
    {
        advanceBatch();

        std::vector<JobState> active;
        {
            const juce::ScopedLock sl (lock);
            for (auto& j : jobs)
                if (j.isActive())
                    active.push_back (j);
        }

        if (active.empty())
        {
            wait (1000);
            continue;
        }

        const auto engineStatus = engine->getStatus();
        const bool online = engineStatus == EngineManager::Status::online;
        // Only wake an idle engine; a failed one waits for the user to retry (new job or the status pill),
        // otherwise a broken environment is relaunched every few hundred ms and the job never shows why.
        if (engineStatus == EngineManager::Status::idle)
            engine->ensureRunning();

        for (auto& job : active)
        {
            if (threadShouldExit())
                return;

            JobState updated = job;
            if (job.engineId.isEmpty())
            {
                if (! online)
                {
                    auto st = engine->getStatus();
                    updated.message = st == EngineManager::Status::failed ? tr ("Engine unavailable: ") + engine->getLastError()
                                                                          : juce::String (tr ("Starting the AI engine…"));
                    if (st == EngineManager::Status::failed)
                    {
                        updated.status = "error";
                        updated.error = engine->getLastError();
                    }
                }
                else
                {
                    juce::String err;
                    if (auto r = engine->getClient().submit (job, err))
                        updated.updateFromEngine (*r);
                    else
                    {
                        updated.status = "error";
                        updated.error = err;
                        updated.message = tr ("Error");
                    }
                }
            }
            else if (online)
            {
                int code = 0;
                if (auto r = engine->getClient().getJob (job.engineId, &code); r && code == 200)
                    updated.updateFromEngine (*r);
                else if (code == 404 && job.group.isNotEmpty() && job.resubmits < 2)
                {
                    updated.engineId.clear();
                    updated.status = "pending";
                    updated.message = tr ("The engine restarted; sending again");
                    ++updated.resubmits;
                }
                else if (code == 404)
                {
                    updated.status = "error";
                    updated.error = tr ("The engine was restarted and lost this job");
                    updated.message = tr ("Error");
                }
            }

            const juce::ScopedLock sl (lock);
            for (auto& j : jobs)
            {
                // Keep a local cancel request; the engine confirms it on its next poll.
                if (j.localId == job.localId && j.status != "cancelled")
                {
                    auto keepMessage = j.message == tr ("Cancelling…") && updated.isActive();
                    auto msg = j.message;
                    j = updated;
                    if (keepMessage)
                        j.message = msg;
                }
            }
            changed();
        }

        wait (400);
    }
}

} // namespace sonidus
