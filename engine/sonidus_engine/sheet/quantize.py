"""Snaps notes onto the grid, choosing a subdivision per beat so triplets stay triplets only where they are real."""

import math
from dataclasses import dataclass

from .grid import Grid
from .midi_in import MNote

# Subdivisions of one pulse, by quantization setting. Simple meter: the pulse is a quarter (12 ticks);
# compound: a dotted quarter (18 ticks), whose natural subdivisions are 3 eighths / 6 sixteenths.
GRIDS = {
    (False, "auto"): (1, 2, 4, 3, 6),
    (False, "16"): (1, 2, 4),
    (False, "8"): (1, 2),
    (True, "auto"): (1, 3, 6),
    (True, "16"): (1, 3, 6),
    (True, "8"): (1, 3),
}
# How much evidence a subdivision needs before it is used (in units of squared timing error / sigma^2).
PENALTY = {1: 0.0, 2: 0.6, 3: 3.0, 4: 2.2, 6: 9.0}


@dataclass
class QNote:
    start: int    # ticks from the first bar line (12 per quarter)
    end: int
    pitch: int
    velocity: int


def quantize(notes: list[MNote], grid: Grid, quant: str = "auto", min_ticks: int = 0) -> list[QNote]:
    if not notes:
        return []
    choices = GRIDS[(grid.compound, quant if quant in ("16", "8") else "auto")]
    pt = grid.pulse_ticks

    # Timing tolerance in pulses: ~30 ms of human / detection jitter, never tighter than 4% of a pulse.
    pulse_sec = 60.0 / grid.bpm
    sigma = max(0.03 / pulse_sec, 0.04)

    starts = [grid.pos(n.start, n.start_q) for n in notes]
    ends = [grid.pos(n.end, n.end_q) for n in notes]
    if (grid.swing8 or grid.swing16) and not grid.compound:
        starts = [grid.straighten(p) for p in starts]
        ends = [grid.straighten(p) for p in ends]

    # Onsets by pulse (an onset just before a beat belongs to that beat).
    by_pulse: dict[int, list[float]] = {}
    for p in starts:
        k = int(math.floor(p + 1 / 24))
        by_pulse.setdefault(k, []).append(p - k)

    trip_share = 0.0
    if 3 in choices and not grid.compound:
        offs = [f for fs in by_pulse.values() for f in fs if abs(f) > 0.1 and abs(f - 1) > 0.1]
        if offs:
            trip_share = sum(1 for f in offs if min(abs(f - 1 / 3), abs(f - 2 / 3)) < 0.05) / len(offs)

    def penalty(g: int) -> float:
        pen = PENALTY[g]
        if g in (3, 6) and not grid.compound:
            pen += 4.0 * (1.0 - min(trip_share * 3, 1.0))  # triplets are rare in this song: be stricter
        return pen

    if 6 in choices and not grid.compound and trip_share < 0.25:
        choices = tuple(g for g in choices if g != 6)  # sixteenth-note sextuplets only in songs full of triplets

    division: dict[int, int] = {}
    for k, fs in by_pulse.items():
        best, best_cost = 1, float("inf")
        distinct = sorted(fs)
        for g in choices:
            slots = [min(range(g + 1), key=lambda q: abs(f - q / g)) for f in distinct]
            if g in (3, 6) and not grid.compound:
                # A triplet beat needs a triplet figure: two or more notes, one of them off the duple grid.
                if len(distinct) < 2 or not any((q * 12 // g) % 3 for q in slots if q < g):
                    continue
            err = sum((f - q / g) ** 2 for f, q in zip(distinct, slots)) / sigma ** 2
            # Two separate notes forced onto one grid point: the grid is too coarse for this beat.
            clashes = sum(1 for i in range(1, len(slots))
                          if slots[i] == slots[i - 1] and distinct[i] - distinct[i - 1] > 0.06)
            cost = err + penalty(g) + 6.0 * clashes
            if cost < best_cost:
                best, best_cost = g, cost
        division[k] = best

    def snap(p: float, for_end: bool) -> int:
        k = int(math.floor(p + 1 / 24))
        g = division.get(k, 1)
        if for_end and g not in (3, 6):
            g = max(g, 2 if grid.compound is False else 3)
        f = p - k
        q = min(range(g + 1), key=lambda i: abs(f - i / g))
        return (k - grid.bar0) * pt + q * pt // g

    out: list[QNote] = []
    for n, s, e in zip(notes, starts, ends):
        qs = snap(s, False)
        qe = snap(e, True)
        k = int(math.floor(s + 1 / 24))
        g = division.get(k, 1)
        step = pt // max(g, 2) if g not in (3, 6) else pt // g
        qe = max(qe, qs + max(step, min_ticks))
        out.append(QNote(qs, qe, n.pitch, n.velocity))
    return out


def dedupe(notes: list[QNote]) -> list[QNote]:
    """Same pitch twice at the same tick (a flam, a re-detected note): keep one, the loudest and longest."""
    best: dict[tuple[int, int], QNote] = {}
    for n in notes:
        key = (n.start, n.pitch)
        o = best.get(key)
        if o is None:
            best[key] = n
        else:
            o.end = max(o.end, n.end)
            o.velocity = max(o.velocity, n.velocity)
    return sorted(best.values(), key=lambda n: (n.start, n.pitch))
