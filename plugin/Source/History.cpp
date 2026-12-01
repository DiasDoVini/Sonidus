#include "History.h"
#include "NoteInstruments.h"

namespace sonidus
{

juce::String HistoryEntry::typeLabel() const
{
    if (type == "separate")
        return "Stems";
    if (type == "drums2midi")
        return "Bateria → MIDI"_u;
    if (type == "notes2midi")
        return noteinstruments::toolLabel (options.getProperty ("instrument", "keys").toString(),
                                           juce::File (source).getFileNameWithoutExtension());
    if (type == "midi2sheet")
        return "Partitura";
    if (type == "analyze")
        return "BPM e tom";
    if (type == "chords")
        return "BPM, tom e acordes";
    if (type == "click")
        return "Click e guias";
    if (type == "vsexport")
        return "Exportar VS";
    if (type == "enhance")
        return "Tratamento de áudio"_u;
    if (type == "fx")
        return "Efeitos"_u;
    if (type == "transpose")
    {
        const int n = (int) options.getProperty ("semitones", 0);
        return "Transposta ("_u + (n > 0 ? "+" : "") + juce::String (n) + ")";
    }
    return type;
}

bool HistoryEntry::isTranscription() const
{
    return type == "drums2midi" || type == "notes2midi"
        || type == "analyze" || type == "chords"; // the analysed audio is the reference lane
}

juce::File HistoryEntry::folder() const
{
    for (auto& o : outputs)
        if (o.file.existsAsFile())
            return o.file.getParentDirectory();
    return outputs.empty() ? juce::File() : outputs.front().file.getParentDirectory();
}

const JobOutput* HistoryEntry::findOutput (const juce::String& name) const
{
    for (auto& o : outputs)
        if (o.name.equalsIgnoreCase (name))
            return &o;
    return nullptr;
}

//==============================================================================
HistoryStore::HistoryStore()
{
    reload();
    startTimer (1000); // the engine rewrites the file whenever a job finishes or something is deleted
}

HistoryStore::~HistoryStore()
{
    stopTimer();
}

juce::File HistoryStore::getFile()
{
    if (fileOverride != juce::File())
        return fileOverride;
    // Same override as the engine's DATA_DIR (dev tools and tests use their own library).
    if (auto dir = juce::SystemStats::getEnvironmentVariable ("SONIDUS_DATA_DIR", {}); dir.isNotEmpty())
        return juce::File (dir).getChildFile ("history.json");
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Sonidus/history.json");
   #else
    return EngineManager::getDataDir().getChildFile ("history.json");
   #endif
}

void HistoryStore::timerCallback()
{
    auto f = getFile();
    if (f.getLastModificationTime() != lastModified || f.getSize() != lastSize)
        reload();
}

void HistoryStore::reload()
{
    auto f = getFile();
    lastModified = f.getLastModificationTime();
    lastSize = f.getSize();

    std::vector<HistoryEntry> loaded;
    auto root = juce::JSON::parse (f.loadFileAsString());
    if (auto* arr = root.getProperty ("entries", {}).getArray())
    {
        for (auto& v : *arr)
        {
            HistoryEntry e;
            e.id       = v.getProperty ("id", "").toString();
            e.type     = v.getProperty ("type", "").toString();
            e.title    = v.getProperty ("title", "").toString();
            e.source   = v.getProperty ("source", "").toString();
            auto parent = v.getProperty ("parent", {});
            e.parent   = parent.isString() ? parent.toString() : juce::String();
            e.message  = v.getProperty ("message", "").toString();
            e.created  = (double) v.getProperty ("created", 0.0);
            e.finished = (double) v.getProperty ("finished", 0.0);
            e.options  = v.getProperty ("options", {});
            if (auto* outs = v.getProperty ("outputs", {}).getArray())
                for (auto& o : *outs)
                    e.outputs.push_back ({ o.getProperty ("kind", "").toString(),
                                           o.getProperty ("name", "").toString(),
                                           juce::File (o.getProperty ("path", "").toString()) });
            if (e.id.isNotEmpty())
                loaded.push_back (std::move (e));
        }
    }
    // A partially written file never happens (the engine writes atomically), but an unreadable one
    // shouldn't wipe what is on screen.
    if (loaded.empty() && f.existsAsFile() && f.getSize() > 64)
        return;

    entries = std::move (loaded);
    for (auto it = pendingDelete.begin(); it != pendingDelete.end();)
        it = find (*it) == nullptr ? pendingDelete.erase (it) : std::next (it);
    sendChangeMessage();
}

std::vector<const HistoryEntry*> HistoryStore::getEntries() const
{
    std::vector<const HistoryEntry*> result;
    for (auto& e : entries)
        if (pendingDelete.count (e.id) == 0 && pendingDelete.count (e.parent) == 0)
            result.push_back (&e);
    return result;
}

const HistoryEntry* HistoryStore::find (const juce::String& id) const
{
    for (auto& e : entries)
        if (e.id == id)
            return &e;
    return nullptr;
}

const HistoryEntry* HistoryStore::findByOutput (const juce::File& file) const
{
    for (auto* e : getEntries())
        for (auto& o : e->outputs)
            if (o.file == file)
                return e;
    return nullptr;
}

std::vector<const HistoryEntry*> HistoryStore::childrenOf (const juce::String& id) const
{
    std::vector<const HistoryEntry*> result;
    for (auto& e : entries)
        if (e.parent == id && pendingDelete.count (e.id) == 0)
            result.push_back (&e);
    return result;
}

std::vector<std::pair<const HistoryEntry*, const JobOutput*>> HistoryStore::findOutputs (const juce::String& name) const
{
    std::vector<std::pair<const HistoryEntry*, const JobOutput*>> result;
    for (auto* e : getEntries())
        for (auto& o : e->outputs)
            if (o.kind == "audio" && o.name.equalsIgnoreCase (name) && o.file.existsAsFile())
                result.push_back ({ e, &o });
    return result;
}

void HistoryStore::remove (const juce::String& id, bool deleteFiles)
{
    pendingDelete.insert (id);
    sendChangeMessage();

    // The engine owns the file; start it if needed and let the file watcher pick up the result.
    juce::Thread::launch ([mgr = engine, id, deleteFiles]
    {
        mgr->ensureRunning();
        for (int i = 0; i < 240 && mgr->getStatus() != EngineManager::Status::online; ++i)
        {
            if (mgr->getStatus() == EngineManager::Status::failed)
                return;
            juce::Thread::sleep (500);
        }
        juce::String body = deleteFiles ? "{\"delete_files\": true}" : "{\"delete_files\": false}";
        mgr->getClient().request ("/history/" + id + "/delete", &body, 10000);
    });
}

} // namespace sonidus
