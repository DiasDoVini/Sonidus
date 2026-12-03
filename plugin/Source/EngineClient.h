#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <optional>
#include "Utf8.h"
#include "EngineProcess.h"

namespace sonidus
{

struct EngineInfo
{
    juce::String version, device, deviceName, outputDir;
    bool stale = false; // its code on disk changed since it started (it may not know newer job types)
    bool busy = false;  // a job is running or queued
};

struct JobOutput
{
    juce::String kind; // "audio" | "midi" | "score" (.musicxml sheet music)
    juce::String name;
    juce::File file;
};

struct JobState
{
    juce::String localId;   // stable id inside the plugin
    juce::String engineId;  // id assigned by the engine once submitted
    juce::String type;      // "separate" | "drums2midi" | "notes2midi" | "midi2sheet"
    juce::String title;
    juce::File input;
    juce::var options;

    juce::String status = "pending"; // pending | queued | running | done | error | cancelled
    juce::String message;
    juce::String error;
    float progress = 0.0f;
    std::vector<JobOutput> outputs;

    juce::String group; // the queue song this job belongs to (empty for jobs started from a tool panel)
    int resubmits = 0;  // queue jobs are sent again when a restarted engine lost them

    bool isActive() const { return status == "pending" || status == "queued" || status == "running"; }
    juce::File outputFolder() const;

    void updateFromEngine (const juce::var& json);
    juce::var toVar() const;
    static JobState fromVar (const juce::var& v);
};

/** Thin synchronous HTTP client for the local engine. Call from background threads only. */
class EngineClient
{
public:
    static constexpr int defaultPort = 47821;

    explicit EngineClient (int port = defaultPort) : port (port) {}

    std::optional<EngineInfo> health (int timeoutMs = 1000) const;
    std::optional<juce::var> submit (const JobState& job, juce::String& error) const;
    std::optional<juce::var> getJob (const juce::String& engineId, int* httpStatus = nullptr) const;
    void cancel (const juce::String& engineId) const;

    int getPort() const { return port; }

    /** GET when postBody is null, otherwise POST with that JSON body. */
    std::optional<juce::var> request (const juce::String& path, const juce::String* postBody,
                                      int timeoutMs, int* httpStatus = nullptr) const;

private:
    int port;
};

/** One engine process shared by every plugin instance in the host. Starts it on demand and tracks its health. */
class EngineManager : private juce::Thread
{
public:
    enum class Status { idle, starting, online, failed };

    EngineManager();
    ~EngineManager() override;

    /** Asks for the engine to be running; launches the Python process if nothing answers on the port. */
    void ensureRunning();

    /** Dev tools (UI snapshots) set this so they talk to a running engine but never start or replace one. */
    static inline std::atomic<bool> launchAllowed { true };

    Status getStatus() const { return status.load(); }
    EngineInfo getInfo() const;
    juce::String getLastError() const;
    const EngineClient& getClient() const { return client; }

    /** Where the engine is: settings.json "engineDir", else the per-user install (getInstalledEngineDir), else,
        in a development build, the source tree's engine/ folder. When none has an environment, the install folder
        (so an error names the place the installer uses). */
    static juce::File getEngineDir();
    /** %LOCALAPPDATA%\Sonidus\engine: where scripts\install-engine.ps1 and the installer put the engine. */
    static juce::File getInstalledEngineDir();
    static juce::File getDataDir();
    static juce::File getLogFile();
    /** stdout/stderr of the engine process: where a crash before its own logging starts ends up. */
    static juce::File getStartupLogFile();

private:
    void run() override;
    bool launch (juce::String& error);
    void setError (const juce::String& e);

    EngineClient client;
    std::unique_ptr<EngineProcess> process;
    std::atomic<Status> status { Status::idle };
    std::atomic<bool> wanted { false };
    juce::int64 launchedAtMs = 0;
    juce::int64 staleRestartAtMs = 0; // last time a stale engine was replaced (at most once a minute)

    mutable juce::CriticalSection lock;
    EngineInfo info;
    juce::String lastError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EngineManager)
};

} // namespace sonidus
