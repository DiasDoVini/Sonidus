#pragma once

#include "History.h"

namespace sonidus
{

/** BPM, beat grid, key and chords of a song, read from the JSON files the engine's "analyze" / "chords"
    jobs write ("<song> - Analise.json", "<song> - Acordes.json"). */
struct SongAnalysis
{
    struct Chord
    {
        double start = 0, end = 0;
        juce::String label; // "Am7", "G/B"; "N" = no chord
        bool isChord() const { return label.isNotEmpty() && label != "N"; }
    };

    juce::String entryId;   // library entry the rhythm/key came from ("" = none)
    juce::String chordsId;  // library entry the chords came from
    double bpm = 0, keyConfidence = 0, duration = 0;
    int beatsPerBar = 4, beatUnit = 4;
    juce::String key, mode; // "A", "minor"
    std::vector<double> beats, downbeats;
    std::vector<Chord> chords;
    juce::File chartFile;   // the .txt chord chart, when there is one
    juce::File analysisFile, chordsFile;

    bool hasRhythm() const { return bpm > 0; }
    bool hasChords() const { return ! chords.empty(); }

    /** "Am" / "D" */
    juce::String keyShort() const;
    /** "maior" / "menor" */
    juce::String modeText() const;
    /** "75 BPM  ·  Tom D  ·  4/4" */
    juce::String summary() const;
    /** Index of the chord sounding at `seconds`, or -1. */
    int chordAt (double seconds) const;

    static bool isAnalysisType (const juce::String& type) { return type == "analyze" || type == "chords"; }

    /** The newest analysis among `entry` itself and the entries derived from it (a separation's analysis is
        its child, like its MIDI transcriptions). */
    static SongAnalysis loadFor (const HistoryStore&, const HistoryEntry& entry);
    /** The newest analysis whose input was `file` (an analysis of a dropped mix has no parent entry). */
    static SongAnalysis loadForSource (const HistoryStore&, const juce::File& file);
    /** Reads one analysis entry's files. */
    static SongAnalysis fromEntry (const HistoryEntry&);
    /** Adds what `other` has and this lacks (rhythm/key from an "analyze" job, chords from a "chords" job). */
    void mergeFrom (const SongAnalysis& other);

    /** Engine options for analysing a library entry (a separation): the stems come along, so the engine can
        rebuild the mix and use the Bass stem for the roots. */
    static juce::var optionsForEntry (const HistoryEntry&, bool chords, bool simplify);
    /** The file to submit for an entry: one of its stems (so the result becomes the entry's child). */
    static juce::File inputForEntry (const HistoryEntry&);
};

} // namespace sonidus
