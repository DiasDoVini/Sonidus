#include "EngineClient.h"
#include "I18n.h"

namespace sonidus
{

//==============================================================================
juce::File JobState::outputFolder() const
{
    for (auto& o : outputs)
        if (o.file.existsAsFile())
            return o.file.getParentDirectory();
    return {};
}

void JobState::updateFromEngine (const juce::var& json)
{
    engineId = json.getProperty ("id", engineId).toString();
    status   = json.getProperty ("status", status).toString();
    message  = json.getProperty ("message", message).toString();
    progress = (float) (double) json.getProperty ("progress", progress);

    auto err = json.getProperty ("error", {});
    error = err.isVoid() || err.isUndefined() ? juce::String() : err.toString();

    outputs.clear();
    if (auto* arr = json.getProperty ("outputs", {}).getArray())
        for (auto& o : *arr)
            outputs.push_back ({ o.getProperty ("kind", "").toString(),
                                 o.getProperty ("name", "").toString(),
                                 juce::File (o.getProperty ("path", "").toString()) });
}

juce::var JobState::toVar() const
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("localId", localId);
    obj->setProperty ("engineId", engineId);
    obj->setProperty ("type", type);
    obj->setProperty ("title", title);
    obj->setProperty ("input", input.getFullPathName());
    obj->setProperty ("options", options);
    obj->setProperty ("status", status);
    obj->setProperty ("message", message);
    obj->setProperty ("error", error);
    obj->setProperty ("progress", progress);
    if (group.isNotEmpty())
        obj->setProperty ("group", group);

    juce::Array<juce::var> outs;
    for (auto& o : outputs)
    {
        auto* oo = new juce::DynamicObject();
        oo->setProperty ("kind", o.kind);
        oo->setProperty ("name", o.name);
        oo->setProperty ("path", o.file.getFullPathName());
        outs.add (juce::var (oo));
    }
    obj->setProperty ("outputs", outs);
    return juce::var (obj);
}

JobState JobState::fromVar (const juce::var& v)
{
    JobState j;
    j.localId  = v.getProperty ("localId", "").toString();
    j.engineId = v.getProperty ("engineId", "").toString();
    j.type     = v.getProperty ("type", "").toString();
    j.title    = v.getProperty ("title", "").toString();
    j.input    = juce::File (v.getProperty ("input", "").toString());
    j.options  = v.getProperty ("options", {});
    j.status   = v.getProperty ("status", "done").toString();
    j.message  = v.getProperty ("message", "").toString();
    j.error    = v.getProperty ("error", "").toString();
    j.progress = (float) (double) v.getProperty ("progress", 0.0);
    j.group    = v.getProperty ("group", "").toString();

    if (auto* arr = v.getProperty ("outputs", {}).getArray())
        for (auto& o : *arr)
            j.outputs.push_back ({ o.getProperty ("kind", "").toString(),
                                   o.getProperty ("name", "").toString(),
                                   juce::File (o.getProperty ("path", "").toString()) });
    return j;
}

//==============================================================================
std::optional<juce::var> EngineClient::request (const juce::String& path, const juce::String* postBody,
                                                int timeoutMs, int* httpStatus) const
{
    juce::URL url ("http://127.0.0.1:" + juce::String (port) + path);
    if (postBody != nullptr)
        url = url.withPOSTData (*postBody);

    int statusCode = 0;
    auto options = juce::URL::InputStreamOptions (postBody != nullptr ? juce::URL::ParameterHandling::inPostData
                                                                      : juce::URL::ParameterHandling::inAddress)
                       .withConnectionTimeoutMs (timeoutMs)
                       .withExtraHeaders ("Content-Type: application/json")
                       .withStatusCode (&statusCode)
                       .withHttpRequestCmd (postBody != nullptr ? "POST" : "GET");

    auto stream = url.createInputStream (options);
    if (httpStatus != nullptr)
        *httpStatus = statusCode;
    if (stream == nullptr)
        return std::nullopt;

    auto text = stream->readEntireStreamAsString();
    juce::var result;
    if (juce::JSON::parse (text, result).failed())
        return std::nullopt;
    return result;
}

std::optional<EngineInfo> EngineClient::health (int timeoutMs) const
{
    int code = 0;
    auto r = request ("/health", nullptr, timeoutMs, &code);
    if (! r || code != 200 || ! (bool) r->getProperty ("ok", false))
        return std::nullopt;

    EngineInfo info;
    info.version    = r->getProperty ("version", "").toString();
    info.device     = r->getProperty ("device", "").toString();
    info.deviceName = r->getProperty ("name", "").toString();
    info.outputDir  = r->getProperty ("output_dir", "").toString();
    // Engines older than these fields can't say whether their code is current: treat them as stale.
    info.stale      = (bool) r->getProperty ("stale", true);
    if (r->hasProperty ("busy"))
        info.busy = (bool) r->getProperty ("busy", false);
    else if (info.stale)
        if (auto jobs = request ("/jobs", nullptr, timeoutMs); jobs && jobs->isArray())
            for (auto& j : *jobs->getArray())
                if (auto st = j.getProperty ("status", "").toString(); st == "running" || st == "queued")
                    info.busy = true;
    return info;
}

std::optional<juce::var> EngineClient::submit (const JobState& job, juce::String& error) const
{
    auto* body = new juce::DynamicObject();
    body->setProperty ("type", job.type);
    body->setProperty ("input", job.input.getFullPathName());
    body->setProperty ("options", job.options.isObject() ? job.options : juce::var (new juce::DynamicObject()));
    auto json = juce::JSON::toString (juce::var (body), true);

    int code = 0;
    auto r = request ("/jobs", &json, 5000, &code);
    if (! r)
    {
        error = tr ("No response from the engine");
        return std::nullopt;
    }
    if (code != 200)
    {
        error = r->getProperty ("detail", tr ("Error ") + juce::String (code)).toString();
        return std::nullopt;
    }
    return r;
}

std::optional<juce::var> EngineClient::getJob (const juce::String& engineId, int* httpStatus) const
{
    return request ("/jobs/" + engineId, nullptr, 2000, httpStatus);
}

void EngineClient::cancel (const juce::String& engineId) const
{
    juce::String body ("{}");
    request ("/jobs/" + engineId + "/cancel", &body, 2000);
}

//==============================================================================
static int enginePort()
{
    // Dev/testing only: talk to a test engine on another port instead of the user's.
    auto env = juce::SystemStats::getEnvironmentVariable ("SONIDUS_ENGINE_PORT", {}).getIntValue();
    return env > 0 ? env : EngineClient::defaultPort;
}

EngineManager::EngineManager() : juce::Thread ("Sonidus engine monitor"), client (enginePort())
{
    startThread (juce::Thread::Priority::low);
}

EngineManager::~EngineManager()
{
    stopThread (3000);
}

void EngineManager::ensureRunning()
{
    auto expected = Status::failed;
    status.compare_exchange_strong (expected, Status::idle); // a new request retries after a failure
    wanted = true;
    notify();
}

EngineInfo EngineManager::getInfo() const
{
    const juce::ScopedLock sl (lock);
    return info;
}

juce::String EngineManager::getLastError() const
{
    const juce::ScopedLock sl (lock);
    return lastError;
}

void EngineManager::setError (const juce::String& e)
{
    const juce::ScopedLock sl (lock);
    lastError = e;
}

juce::File EngineManager::getDataDir()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Sonidus");
}

juce::File EngineManager::getLogFile()
{
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Sonidus/engine.log");
   #else
    return getDataDir().getChildFile ("engine.log");
   #endif
}

juce::File EngineManager::getStartupLogFile()
{
    return getLogFile().getSiblingFile ("engine-startup.log");
}

static bool hasEnvironment (const juce::File& dir)
{
   #if JUCE_WINDOWS
    return dir.getChildFile (".venv/Scripts/python.exe").existsAsFile();
   #else
    return dir.getChildFile (".venv/bin/python").existsAsFile();
   #endif
}

juce::File EngineManager::getInstalledEngineDir()
{
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Sonidus/engine");
   #else
    return getDataDir().getChildFile ("engine");
   #endif
}

juce::File EngineManager::getEngineDir()
{
    // settings.json can point anywhere (scripts\setup-engine.ps1 points it at the source tree while developing).
    auto settings = getDataDir().getChildFile ("settings.json");
    if (settings.existsAsFile())
    {
        auto v = juce::JSON::parse (settings);
        auto dir = v.getProperty ("engineDir", "").toString();
        if (dir.isNotEmpty() && juce::File (dir).isDirectory())
            return juce::File (dir);
    }
    auto installed = getInstalledEngineDir();
    if (hasEnvironment (installed))
        return installed;
   #ifdef SONIDUS_ENGINE_DIR
    // Development builds only (CMake option SONIDUS_DEV_ENGINE): a release build must not depend on the folder it
    // was built in.
    if (juce::File dev (SONIDUS_ENGINE_DIR); hasEnvironment (dev))
        return dev;
   #endif
    return installed;
}

bool EngineManager::launch (juce::String& error)
{
    if (! launchAllowed)
    {
        error = tr ("Engine disabled in this development tool");
        return false;
    }
    auto dir = getEngineDir();
   #if JUCE_WINDOWS
    auto python = dir.getChildFile (".venv/Scripts/python.exe");
   #else
    auto python = dir.getChildFile (".venv/bin/python");
   #endif
    if (! python.existsAsFile())
    {
        error = tr ("Engine not found in ") + dir.getFullPathName()
                + tr (" (reinstall Sonidus, or run scripts\\install-engine.ps1)");
        return false;
    }

    // A venv's python.exe is only a launcher for the interpreter named in pyvenv.cfg ("home"). If that one is
    // gone, the launcher dies at once with "No Python at ..."; say so plainly instead.
    auto venvConfig = dir.getChildFile (".venv/pyvenv.cfg");
    for (auto& line : juce::StringArray::fromLines (venvConfig.loadFileAsString()))
    {
        if (! line.trimStart().startsWithIgnoreCase ("home"))
            continue;
        auto home = juce::File (line.fromFirstOccurrenceOf ("=", false, false).trim());
       #if JUCE_WINDOWS
        auto basePython = home.getChildFile ("python.exe");
       #else
        auto basePython = home.getChildFile ("python3");
       #endif
        if (! basePython.existsAsFile())
        {
            error = tr ("The engine's Python does not exist in ") + home.getFullPathName()
                    + tr (" (reinstall Sonidus, or run scripts\\install-engine.ps1)");
            return false;
        }
        break;
    }

    auto logFile = getLogFile();
    logFile.getParentDirectory().createDirectory();

    // -E: ignore PYTHONHOME/PYTHONPATH & co. that the host may export for its own embedded Python.
    juce::StringArray args { python.getFullPathName(), "-E", "-m", "sonidus_engine.server",
                             "--port", juce::String (client.getPort()),
                             "--idle-timeout", "1800",
                             "--log-file", logFile.getFullPathName() };

    auto startupLog = getStartupLogFile();
    if (startupLog.getSize() > 1024 * 1024)
        startupLog.deleteFile();

    process = std::make_unique<EngineProcess>();
    if (! process->start (args, dir, startupLog, error))
    {
        process.reset();
        return false;
    }
    launchedAtMs = juce::Time::currentTimeMillis();
    return true;
}

void EngineManager::run()
{
    constexpr juce::int64 startupTimeoutMs = 120000;

    while (! threadShouldExit())
    {
        if (auto h = client.health (800))
        {
            if (launchAllowed && h->stale && ! h->busy && juce::Time::currentTimeMillis() - staleRestartAtMs > 60000)
            {
                staleRestartAtMs = juce::Time::currentTimeMillis();
                const juce::String emptyBody ("{}");
                // An engine left running from before an update (it idles for 30 min) rejects job types it
                // doesn't know ("Tipo de job desconhecido"). Replace it; queued jobs wait for the new one.
                juce::Logger::writeToLog ("Sonidus: engine desatualizada, reiniciando");
                status = Status::starting;
                client.request ("/shutdown", &emptyBody, 2000);
                for (int i = 0; i < 20 && ! threadShouldExit() && client.health (300); ++i)
                    wait (250);
                process.reset();
                status = Status::idle;
                wanted = true;
                continue;
            }
            {
                const juce::ScopedLock sl (lock);
                info = *h;
                lastError.clear();
            }
            status = Status::online;
            wait (3000);
            continue;
        }

        if (! wanted)
        {
            // A failure stays visible until someone explicitly retries (ensureRunning); flipping it back to
            // idle here made every poller relaunch the engine forever and hid the error behind "Iniciando…".
            if (status != Status::failed)
                status = Status::idle;
            wait (3000);
            continue;
        }

        const auto now = juce::Time::currentTimeMillis();
        const bool processAlive = process != nullptr && process->isRunning();

        if (status == Status::starting && processAlive)
        {
            if (now - launchedAtMs < startupTimeoutMs)
            {
                wait (500); // still loading torch / CUDA
                continue;
            }
            // Don't start a second engine next to one that is still alive: it would only fight over the port.
            // The health check above still flips us to online if this one answers later.
            setError (tr ("The engine did not respond within 2 minutes (log: ") + getStartupLogFile().getFullPathName() + ")");
            status = Status::failed;
            wanted = false;
            continue;
        }

        if (status == Status::starting && process != nullptr && ! processAlive)
        {
            // Show the tail of what Python printed: usually the exact reason (import error, bad environment...).
            juce::StringArray lines;
            lines.addLines (getStartupLogFile().loadFileAsString());
            lines.removeEmptyStrings();
            juce::StringArray tail;
            for (int i = juce::jmax (0, lines.size() - 3); i < lines.size(); ++i)
                tail.add (lines[i].trim());
            setError (tr ("The engine exited on startup: ") + tail.joinIntoString (" | ")
                      + tr ("  (log: ") + getStartupLogFile().getFullPathName() + ")");
            status = Status::failed;
            wanted = false;
            continue;
        }

        if (status == Status::failed)
        {
            wait (2000);
            continue;
        }

        juce::String err;
        if (launch (err))
            status = Status::starting;
        else
        {
            setError (err);
            status = Status::failed;
            wanted = false;
        }
        wait (500);
    }
}

} // namespace sonidus
