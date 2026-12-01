#include "EngineProcess.h"
#include "Utf8.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <string>
 #include <vector>
#endif

namespace sonidus
{

#if JUCE_WINDOWS

namespace
{
    /** Variables that point a Python at someone else's installation (the host's embedded one). */
    bool isPythonVariable (std::wstring name)
    {
        for (auto& c : name)
            c = (wchar_t) towupper (c);
        return name.rfind (L"PYTHON", 0) == 0 || name == L"VIRTUAL_ENV" || name == L"__PYVENV_LAUNCHER__"
               || name == L"CONDA_PREFIX" || name == L"CONDA_DEFAULT_ENV";
    }

    std::wstring cleanEnvironmentBlock()
    {
        std::wstring block;
        auto* env = GetEnvironmentStringsW();
        for (auto* p = env; p != nullptr && *p != 0; p += wcslen (p) + 1)
        {
            std::wstring entry (p);
            auto eq = entry.find (L'=', 1); // entries like "=C:=C:\..." start with '='
            if (eq != std::wstring::npos && isPythonVariable (entry.substr (0, eq)))
                continue;
            block += entry;
            block.push_back (L'\0');
        }
        if (env != nullptr)
            FreeEnvironmentStringsW (env);
        block.push_back (L'\0');
        return block;
    }

    /** Quotes one argument the way the MSVC runtime (and Python) parses command lines. */
    juce::String quoteArgument (const juce::String& arg)
    {
        if (arg.isNotEmpty() && ! arg.containsAnyOf (" \t\""))
            return arg;
        juce::String out ("\"");
        int backslashes = 0;
        for (auto c : arg)
        {
            if (c == '\\')
            {
                ++backslashes;
                continue;
            }
            out += juce::String::repeatedString ("\\", c == '"' ? backslashes * 2 + 1 : backslashes);
            backslashes = 0;
            out += juce::String::charToString (c);
        }
        out += juce::String::repeatedString ("\\", backslashes * 2) + "\"";
        return out;
    }
}

EngineProcess::~EngineProcess()
{
    if (processHandle != nullptr)
        CloseHandle ((HANDLE) processHandle);
}

bool EngineProcess::start (const juce::StringArray& args, const juce::File& workingDir, const juce::File& outputLog,
                           juce::String& error)
{
    if (processHandle != nullptr)
    {
        CloseHandle ((HANDLE) processHandle);
        processHandle = nullptr;
    }

    juce::StringArray quoted;
    for (auto& a : args)
        quoted.add (quoteArgument (a));
    std::wstring commandLine (quoted.joinIntoString (" ").toWideCharPointer());

    outputLog.getParentDirectory().createDirectory();
    outputLog.appendText ("\n=== " + juce::Time::getCurrentTime().toString (true, true) + "  " + quoted.joinIntoString (" ") + "\n");

    SECURITY_ATTRIBUTES inherit { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE };
    HANDLE logHandle = CreateFileW (outputLog.getFullPathName().toWideCharPointer(), FILE_APPEND_DATA,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE nulHandle = CreateFileW (L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (logHandle == INVALID_HANDLE_VALUE || nulHandle == INVALID_HANDLE_VALUE)
    {
        if (logHandle != INVALID_HANDLE_VALUE) CloseHandle (logHandle);
        if (nulHandle != INVALID_HANDLE_VALUE) CloseHandle (nulHandle);
        error = "Não consegui criar "_u + outputLog.getFullPathName();
        return false;
    }

    // Only these two handles cross into the child — not the host's sockets, files or pipes.
    HANDLE inheritList[] = { logHandle, nulHandle };
    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList (nullptr, 1, 0, &attrSize);
    std::vector<char> attrBuffer (attrSize);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (attrBuffer.data());
    bool ok = InitializeProcThreadAttributeList (attrs, 1, 0, &attrSize)
              && UpdateProcThreadAttribute (attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inheritList, sizeof (inheritList),
                                            nullptr, nullptr);

    STARTUPINFOEXW si {};
    si.StartupInfo.cb = sizeof (si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nulHandle;
    si.StartupInfo.hStdOutput = logHandle;
    si.StartupInfo.hStdError = logHandle;
    si.lpAttributeList = attrs;

    auto environment = cleanEnvironmentBlock();
    PROCESS_INFORMATION pi {};
    if (ok)
        ok = CreateProcessW (nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                             environment.data(), workingDir.getFullPathName().toWideCharPointer(),
                             &si.StartupInfo, &pi) != FALSE;
    auto lastError = GetLastError();

    DeleteProcThreadAttributeList (attrs);
    CloseHandle (logHandle);
    CloseHandle (nulHandle);

    if (! ok)
    {
        error = "Falha ao iniciar a engine (erro " + juce::String ((int) lastError) + ")";
        return false;
    }
    CloseHandle (pi.hThread);
    processHandle = pi.hProcess;
    return true;
}

bool EngineProcess::isRunning() const
{
    return processHandle != nullptr && WaitForSingleObject ((HANDLE) processHandle, 0) == WAIT_TIMEOUT;
}

#else

EngineProcess::~EngineProcess() = default;

bool EngineProcess::start (const juce::StringArray& args, const juce::File&, const juce::File&, juce::String& error)
{
    if (child.start (args, 0))
        return true;
    error = "Falha ao iniciar " + args[0];
    return false;
}

bool EngineProcess::isRunning() const
{
    return const_cast<juce::ChildProcess&> (child).isRunning();
}

#endif

} // namespace sonidus
