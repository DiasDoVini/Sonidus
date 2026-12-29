#include "StandaloneAudio.h"
#include "I18n.h"
#include "Utf8.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace sonidus
{

namespace
{
    void log (const juce::String& line)
    {
       #if JUCE_WINDOWS
        auto f = juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Sonidus/standalone-audio.log");
       #else
        auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Sonidus/standalone-audio.log");
       #endif
        f.getParentDirectory().createDirectory();
        if (f.getSize() > 256 * 1024)
            f.deleteFile();
        f.appendText (juce::Time::getCurrentTime().toString (true, true) + "  " + line + "\n");
    }

    juce::String describe (juce::AudioDeviceManager& dm)
    {
        auto* dev = dm.getCurrentAudioDevice();
        if (dev == nullptr)
            return "type=" + dm.getCurrentAudioDeviceType() + " device=<none>";
        return "type=" + dm.getCurrentAudioDeviceType() + " device='" + dev->getName() + "' outs="
               + juce::String (dev->getActiveOutputChannels().countNumberOfSetBits()) + " ins="
               + juce::String (dev->getActiveInputChannels().countNumberOfSetBits()) + " rate="
               + juce::String (dev->getCurrentSampleRate());
    }

    bool hasOutput (juce::AudioDeviceManager& dm)
    {
        auto* dev = dm.getCurrentAudioDevice();
        return dev != nullptr && dev->getActiveOutputChannels().countNumberOfSetBits() > 0;
    }

    /** Endpoints Windows reports without a friendly name come out as "" or " (2)" and can't be opened by name. */
    bool isUsableName (const juce::String& name)
    {
        auto t = name.trim();
        return t.isNotEmpty() && ! t.startsWithChar ('(');
    }

    juce::AudioDeviceManager* deviceManager()
    {
        auto* holder = juce::StandalonePluginHolder::getInstance();
        return holder != nullptr ? &holder->deviceManager : nullptr;
    }

    bool open (juce::AudioDeviceManager& dm, const AudioOutputChoice& choice, juce::String& error)
    {
        dm.setCurrentAudioDeviceType (choice.type, true);
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        dm.getAudioDeviceSetup (setup);
        setup.outputDeviceName = choice.name;
        setup.inputDeviceName = {};
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.useDefaultOutputChannels = true;
        error = dm.setAudioDeviceSetup (setup, true);
        log ("open '" + choice.label() + "' -> " + (error.isEmpty() ? juce::String ("ok") : error) + "  " + describe (dm));
        if (error.isEmpty() && ! hasOutput (dm))
            error = tr ("The device opened without output channels");
        return error.isEmpty();
    }
}

std::vector<AudioOutputChoice> listStandaloneOutputs()
{
    std::vector<AudioOutputChoice> result;
    auto* dm = deviceManager();
    if (dm == nullptr)
        return result;
    for (auto* type : dm->getAvailableDeviceTypes())
    {
        auto typeName = type->getTypeName();
        // Shared-mode WASAPI and DirectSound cover every output; the exclusive/low-latency WASAPI
        // variants list the same devices again.
        if (typeName != "Windows Audio" && typeName != "DirectSound" && typeName != "ASIO")
            continue;
        type->scanForDevices();
        for (auto& name : type->getDeviceNames (false))
            if (isUsableName (name))
                result.push_back ({ typeName, name });
    }
    return result;
}

AudioOutputChoice currentStandaloneOutput()
{
    auto* dm = deviceManager();
    if (dm == nullptr || ! hasOutput (*dm))
        return {};
    return { dm->getCurrentAudioDeviceType(), dm->getCurrentAudioDevice()->getName() };
}

bool selectStandaloneOutput (const AudioOutputChoice& choice, juce::String& error)
{
    auto* dm = deviceManager();
    if (dm == nullptr)
        return false;
    if (! open (*dm, choice, error))
        return false;
    juce::StandalonePluginHolder::getInstance()->saveAudioDeviceState();
    return true;
}

juce::String ensureStandaloneAudioOutput (juce::String& problem)
{
    auto* dm = deviceManager();
    if (dm == nullptr)
        return {};

    log ("start: " + describe (*dm));
    if (! hasOutput (*dm))
    {
        // Candidates in order: the current type's default output (if it has a name), then any named
        // WASAPI output except S/PDIF, then the other types (DirectSound, ASIO).
        std::vector<AudioOutputChoice> candidates;
        if (auto* type = dm->getCurrentDeviceTypeObject())
        {
            type->scanForDevices();
            auto names = type->getDeviceNames (false);
            auto def = type->getDefaultDeviceIndex (false);
            if (juce::isPositiveAndBelow (def, names.size()) && isUsableName (names[def]))
                candidates.push_back ({ type->getTypeName(), names[def] });
        }
        auto all = listStandaloneOutputs();
        for (auto& c : all)
            if (c.type == "Windows Audio" && ! c.name.containsIgnoreCase ("Digital"))
                candidates.push_back (c);
        for (auto& c : all)
            if (c.type != "Windows Audio")
                candidates.push_back (c);
        log ("no output; candidates: " + juce::String ((int) candidates.size()));

        for (auto& c : candidates)
        {
            juce::String error;
            if (open (*dm, c, error))
            {
                juce::StandalonePluginHolder::getInstance()->saveAudioDeviceState();
                break;
            }
        }
    }

    if (hasOutput (*dm))
        return dm->getCurrentAudioDevice()->getName();

    problem = tr ("No audio output opened. Choose one under Settings → Studio audio output.");
    return {};
}

} // namespace sonidus
