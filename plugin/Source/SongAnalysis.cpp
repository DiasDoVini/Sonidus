#include "SongAnalysis.h"
#include "I18n.h"

namespace sonidus
{

namespace
{
    std::vector<double> readTimes (const juce::var& v)
    {
        std::vector<double> out;
        if (auto* a = v.getArray())
        {
            out.reserve ((size_t) a->size());
            for (auto& t : *a)
                out.push_back ((double) t);
        }
        return out;
    }

    juce::var readJson (const juce::File& f)
    {
        if (! f.existsAsFile())
            return {};
        return juce::JSON::parse (f.loadFileAsString());
    }
}

juce::String SongAnalysis::keyShort() const
{
    return key.isEmpty() ? juce::String() : key + (mode == "minor" ? "m" : "");
}

juce::String SongAnalysis::modeText() const
{
    return mode == "minor" ? "menor" : mode == "major" ? "maior" : juce::String();
}

juce::String SongAnalysis::summary() const
{
    juce::StringArray parts;
    if (bpm > 0)
        parts.add (juce::String (bpm, bpm == std::round (bpm) ? 0 : 1) + " BPM");
    if (key.isNotEmpty())
        parts.add (tr ("Key ") + keyShort());
    if (bpm > 0)
        parts.add (juce::String (beatsPerBar) + "/" + juce::String (beatUnit));
    return parts.joinIntoString ("  ·  "_u);
}

int SongAnalysis::chordAt (double seconds) const
{
    // Chords are sorted and contiguous: binary search on the start.
    auto it = std::upper_bound (chords.begin(), chords.end(), seconds,
                                [] (double t, const Chord& c) { return t < c.start; });
    if (it == chords.begin())
        return -1;
    --it;
    return seconds < it->end ? (int) std::distance (chords.begin(), it) : -1;
}

SongAnalysis SongAnalysis::fromEntry (const HistoryEntry& e)
{
    SongAnalysis a;
    for (auto& o : e.outputs)
    {
        if (o.kind == "analysis" && o.file.existsAsFile())
        {
            auto v = readJson (o.file);
            if (! v.isObject())
                continue;
            a.entryId = e.id;
            a.analysisFile = o.file;
            a.bpm = (double) v.getProperty ("bpm", 0.0);
            a.duration = (double) v.getProperty ("duration", 0.0);
            a.beats = readTimes (v.getProperty ("beats", {}));
            a.downbeats = readTimes (v.getProperty ("downbeats", {}));
            if (auto* ts = v.getProperty ("time_signature", {}).getArray(); ts != nullptr && ts->size() == 2)
            {
                a.beatsPerBar = juce::jlimit (1, 16, (int) (*ts)[0]);
                a.beatUnit = juce::jlimit (1, 32, (int) (*ts)[1]);
            }
            a.key = v.getProperty ("key", "").toString();
            a.mode = v.getProperty ("mode", "").toString();
            a.keyConfidence = (double) v.getProperty ("confidence", 0.0);
        }
        else if (o.kind == "chords" && o.file.existsAsFile())
        {
            auto v = readJson (o.file);
            if (auto* list = v.getProperty ("chords", {}).getArray())
            {
                a.chordsId = e.id;
                a.chordsFile = o.file;
                for (auto& c : *list)
                    a.chords.push_back ({ (double) c.getProperty ("start", 0.0), (double) c.getProperty ("end", 0.0),
                                          c.getProperty ("label", "").toString() });
                std::sort (a.chords.begin(), a.chords.end(), [] (const Chord& x, const Chord& y) { return x.start < y.start; });
            }
        }
        else if (o.kind == "text" && o.file.hasFileExtension ("txt") && o.file.existsAsFile())
        {
            a.chartFile = o.file;
        }
    }
    return a;
}

void SongAnalysis::mergeFrom (const SongAnalysis& o)
{
    if (! hasRhythm() && o.hasRhythm())
    {
        auto keepChords = std::move (chords);
        auto keepChordsId = chordsId;
        auto keepChordsFile = chordsFile;
        auto keepChart = chartFile;
        *this = o;
        if (! keepChords.empty())
        {
            chords = std::move (keepChords);
            chordsId = keepChordsId;
            chordsFile = keepChordsFile;
            chartFile = keepChart;
        }
    }
    if (! hasChords() && o.hasChords())
    {
        chords = o.chords;
        chordsId = o.chordsId;
        chordsFile = o.chordsFile;
        chartFile = o.chartFile;
    }
}

SongAnalysis SongAnalysis::loadFor (const HistoryStore& history, const HistoryEntry& entry)
{
    // Newest first: childrenOf() keeps the library order (newest first); the entry itself last.
    std::vector<const HistoryEntry*> candidates;
    for (auto* c : history.childrenOf (entry.id))
        if (isAnalysisType (c->type))
            candidates.push_back (c);
    candidates.push_back (&entry); // an analysis job, or a song that carries its own (a transposed copy)

    SongAnalysis result;
    for (auto* c : candidates)
    {
        result.mergeFrom (fromEntry (*c));
        if (result.hasRhythm() && result.hasChords())
            break;
    }
    return result;
}

SongAnalysis SongAnalysis::loadForSource (const HistoryStore& history, const juce::File& file)
{
    SongAnalysis result;
    if (file == juce::File())
        return result;
    for (auto* e : history.getEntries())
        if (isAnalysisType (e->type) && juce::File (e->source) == file)
        {
            result.mergeFrom (fromEntry (*e));
            if (result.hasRhythm() && result.hasChords())
                break;
        }
    return result;
}

juce::File SongAnalysis::inputForEntry (const HistoryEntry& e)
{
    // Any stem works (the engine finds its siblings); the Bass stem is the one it reads most from.
    for (auto* name : { "Bass", "Instrumental", "Drums" })
        if (auto* o = e.findOutput (name); o != nullptr && o->kind == "audio" && o->file.existsAsFile())
            return o->file;
    for (auto& o : e.outputs)
        if (o.kind == "audio" && o.file.existsAsFile())
            return o.file;
    if (juce::File (e.source).existsAsFile())
        return juce::File (e.source);
    return {};
}

juce::var SongAnalysis::optionsForEntry (const HistoryEntry& e, bool chords, bool simplify)
{
    auto* opts = new juce::DynamicObject();
    if (chords)
        opts->setProperty ("simplify", simplify);
    juce::Array<juce::var> stems;
    for (auto& o : e.outputs)
        if (o.kind == "audio" && o.file.existsAsFile())
            stems.add (o.file.getFullPathName());
    if (! stems.isEmpty())
        opts->setProperty ("stems", stems);
    return juce::var (opts);
}

} // namespace sonidus
