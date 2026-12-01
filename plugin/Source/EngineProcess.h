#pragma once

#include <juce_core/juce_core.h>

namespace sonidus
{

/** Starts the engine's Python as a detached background process.

    Hosts are hostile parents: Ableton Live embeds its own Python and its environment can carry
    PYTHONHOME/PYTHONPATH, which make a different Python die before running a single line. So on
    Windows the child gets a cleaned environment, inherits none of the host's handles, and its
    stdout/stderr go to a file so a startup crash leaves a trace.

    Destroying this object does not stop the process (it is shared by every plugin instance and
    exits on its own when idle).
*/
class EngineProcess
{
public:
    EngineProcess() = default;
    ~EngineProcess();

    bool start (const juce::StringArray& args, const juce::File& workingDir, const juce::File& outputLog, juce::String& error);
    bool isRunning() const;

private:
   #if JUCE_WINDOWS
    void* processHandle = nullptr;
   #else
    juce::ChildProcess child;
   #endif

    JUCE_DECLARE_NON_COPYABLE (EngineProcess)
};

} // namespace sonidus
