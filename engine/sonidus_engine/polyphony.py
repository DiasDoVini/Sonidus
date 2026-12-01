"""Clean-up for polyphonic transcriptions of guitar and "other" (synths, pads, strings) stems.

Basic Pitch hears every string of a strum as its own note, a few milliseconds apart, and on a separated stem it
also picks up overtones and bleed as extra soft notes stacked on the real ones.
"""

from __future__ import annotations

from typing import Protocol


class _Note(Protocol):
    start: float
    end: float
    pitch: int
    amplitude: float


def align_strums(notes: list, window: float = 0.04) -> list:
    """A strummed chord reaches the strings over 10-40 ms; Basic Pitch gives each string its own onset. Starts that
    close together become one chord starting at its first string, so the MIDI reads (and quantizes) as a chord.
    Notes are grouped from the group's first onset, so a fast run of single notes isn't glued into one block."""
    if not notes:
        return notes
    notes = sorted(notes, key=lambda n: (n.start, n.pitch))
    group_start = notes[0].start
    for n in notes:
        if n.start - group_start <= window:
            n.start = group_start
        else:
            group_start = n.start
    return [n for n in notes if n.end - n.start > 0.02]


def prune_overtones(notes: list, ratio: float = 0.45) -> list:
    """A soft note an octave, a 12th or two octaves above a louder one that starts with it and lasts at least as long
    is the louder note's overtone (distorted guitars, brassy synths), not something played."""
    notes = sorted(notes, key=lambda n: (n.start, n.pitch))
    drop = set()
    for i, n in enumerate(notes):
        for j in range(i - 1, -1, -1):
            o = notes[j]
            if n.start - o.start > 0.06:
                break
            if (n.pitch - o.pitch) in (12, 19, 24) and n.amplitude < ratio * o.amplitude and o.end >= n.end - 0.05:
                drop.add(i)
                break
        # Notes starting at the same time but sorted after this one can't be lower in pitch: nothing more to check.
    return [n for i, n in enumerate(notes) if i not in drop]


def limit_polyphony(notes: list, max_voices: int) -> list:
    """At most `max_voices` notes at once (6 strings on a guitar): when a new note would exceed it, the weakest of
    the sounding notes gives way — it is cut short if it started earlier, dropped if it starts with the new one."""
    notes = sorted(notes, key=lambda n: (n.start, -n.amplitude))
    active: list = []
    kept: list = []
    removed = set()
    for n in notes:
        active = [a for a in active if a.end > n.start + 1e-4 and id(a) not in removed]
        if len(active) >= max_voices:
            weakest = min(active, key=lambda a: a.amplitude)
            if weakest.amplitude >= n.amplitude:
                continue
            if weakest.start >= n.start - 0.03:
                removed.add(id(weakest))
            else:
                weakest.end = n.start
            active.remove(weakest)
        active.append(n)
        kept.append(n)
    return [n for n in kept if id(n) not in removed and n.end - n.start > 0.02]
