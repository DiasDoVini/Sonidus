"""Turns quantized notes into written measures: voices and staves, note values that show the beat, ties, rests,
beams and tuplets. Durations are in divisions of 12 per quarter note."""

from dataclasses import dataclass, field

from .quantize import QNote

# Written value (no tuplet) -> (type, dots).
VALUES = {72: ("whole", 1), 48: ("whole", 0), 36: ("half", 1), 24: ("half", 0), 18: ("quarter", 1),
          12: ("quarter", 0), 9: ("eighth", 1), 6: ("eighth", 0), 3: ("16th", 0)}
# Inside a 3:2 / 6:4 beat: real duration -> written (type, dots).
TUPLET_VALUES = {8: ("quarter", 0), 6: ("eighth", 1), 4: ("eighth", 0), 2: ("16th", 0)}
BEAM_LEVEL = {"eighth": 1, "16th": 2}


@dataclass
class Seg:
    """One written note, chord or rest."""
    start: int                      # ticks from the bar line (metric position)
    dur: int
    pitches: list[int]              # empty = rest
    velocity: int = 80
    type: str = "quarter"
    dots: int = 0
    tuplet: tuple[int, int] | None = None   # (actual, normal) notes, e.g. (3, 2)
    tuplet_mark: list[str] = field(default_factory=list)  # "start" / "stop"
    tie_start: bool = False
    tie_stop: bool = False
    beams: dict[int, str] = field(default_factory=dict)
    measure_rest: bool = False
    pedal: list[str] = field(default_factory=list)


@dataclass
class Voice:
    staff: int
    number: int
    stem: str | None = None         # "up" / "down" for the two drum voices
    secondary: bool = False         # not written at all in measures where it has nothing


@dataclass
class Meter:
    pulse: int          # ticks per pulse (12 or 18)
    pulses: int         # per bar
    compound: bool
    division: dict[int, int]  # pulse index (from the first bar line) -> subdivision chosen by the quantizer

    @property
    def bar(self) -> int:
        return self.pulse * self.pulses

    def triplet_pulse(self, k: int) -> bool:
        return not self.compound and self.division.get(k, 1) in (3, 6)


# -- notes -> voice events ----------------------------------------------------------------------------------------

@dataclass
class Event:
    start: int
    end: int
    pitches: list[int]
    velocity: int


def chords(notes: list[QNote], *, fill_gap: int, cap=None, lowest_only=False, highest_only=False,
           round_end: int = 0) -> list[Event]:
    """One voice: notes starting together form a chord that lasts until the next chord (one voice per staff keeps
    the page readable); gaps up to `fill_gap` ticks are closed so short detection gaps don't become rests, and with
    `round_end` a note that ends mid-beat rings to the end of that beat (no 16th rests after short chords)."""
    groups: dict[int, list[QNote]] = {}
    for n in notes:
        groups.setdefault(n.start, []).append(n)
    starts = sorted(groups)
    events = []
    for i, s in enumerate(starts):
        g = groups[s]
        pitches = sorted({n.pitch for n in g})
        if lowest_only:
            pitches = pitches[:1]
        elif highest_only:
            pitches = pitches[-1:]
        end = max(n.end for n in g)
        nxt = starts[i + 1] if i + 1 < len(starts) else None
        if cap is not None:
            end = cap(s, end)
        if round_end:
            boundary = -(-end // round_end) * round_end
            if nxt is None or nxt >= boundary:
                end = boundary
        if nxt is not None:
            if end > nxt or nxt - end <= fill_gap:
                end = nxt
        events.append(Event(s, max(end, s + 1), pitches, max(n.velocity for n in g)))
    return events


def drum_cap(pulse: int):
    """Drum notes ring at most to the next beat: a hit on "1&" is an eighth followed by a rest, not a long note."""
    def cap(start: int, _end: int) -> int:
        if start % pulse == 0:
            return start + pulse
        return (start // pulse + 1) * pulse
    return cap


def split_hands(notes: list[QNote]) -> tuple[list[QNote], list[QNote]]:
    """Piano: right hand (treble staff) / left hand (bass staff). Each chord is cut where it best fits two hands
    that move with the music (each tracked by its recent average pitch), with no hand spanning more than a tenth."""
    groups: dict[int, list[QNote]] = {}
    for n in notes:
        groups.setdefault(n.start, []).append(n)
    rh_c, lh_c = 67.0, 48.0
    rh, lh = [], []
    for s in sorted(groups):
        g = sorted(groups[s], key=lambda n: n.pitch)
        best, best_cost = 0, float("inf")
        for cut in range(len(g) + 1):
            left, right = g[:cut], g[cut:]
            cost = sum((n.pitch - lh_c) ** 2 for n in left) + sum((n.pitch - rh_c) ** 2 for n in right)
            for hand in (left, right):
                if hand and hand[-1].pitch - hand[0].pitch > 16:
                    cost += 1e5
            cost += sum(400 for n in left if n.pitch > 64) + sum(400 for n in right if n.pitch < 55)
            if cost < best_cost:
                best, best_cost = cut, cost
        left, right = g[:best], g[best:]
        lh.extend(left)
        rh.extend(right)
        if left:
            lh_c = 0.7 * lh_c + 0.3 * sum(n.pitch for n in left) / len(left)
            lh_c = min(max(lh_c, 36.0), 57.0)
        if right:
            rh_c = 0.7 * rh_c + 0.3 * sum(n.pitch for n in right) / len(right)
            rh_c = max(min(rh_c, 84.0), 62.0)
    return rh, lh


# -- events -> written segments -----------------------------------------------------------------------------------

def _within_pulse_lengths(meter: Meter, k: int, off: int) -> list[tuple[int, bool]]:
    """Writable (length, is_tuplet) starting at `off` ticks into pulse k, longest first."""
    if meter.triplet_pulse(k):
        cands = [(8, off in (0, 4)), (6, off in (0, 6)), (4, off % 2 == 0), (2, True)]
        return [(n, True) for n, ok in cands if ok]
    if meter.compound:
        cands = [(12, off in (0, 6)), (9, off in (0, 9)), (6, off % 3 == 0), (3, True)]
    else:
        cands = [(9, off in (0, 3)), (6, off % 3 == 0), (3, True)]
    return [(n, False) for n, ok in cands if ok]


def _multi_pulse(meter: Meter, k_in_bar: int, n: int, rest: bool) -> bool:
    m = meter.pulses
    if meter.compound:
        return (n == 4 and k_in_bar == 0 and m == 4) or (n == 2 and k_in_bar % 2 == 0)
    if n == 4:
        return k_in_bar == 0 and m == 4
    if n == 3:
        return k_in_bar == 0 and not rest
    if n == 2:
        if m == 4:
            return k_in_bar in (0, 2) or (k_in_bar == 1 and not rest)
        return k_in_bar == 0 or (k_in_bar == 1 and m == 3 and not rest)
    return n == 1


def decompose(meter: Meter, bar_index: int, s: int, e: int, rest: bool) -> list[tuple[int, int, bool]]:
    """Splits [s, e) (metric ticks inside one bar) into writable values: (start, length, tuplet)."""
    pt = meter.pulse
    out = []
    while s < e:
        k_in_bar, off = divmod(s, pt)
        k = bar_index * meter.pulses + k_in_bar
        if off == 0 and e - s >= pt:
            n = (e - s) // pt
            while n > 1 and not _multi_pulse(meter, k_in_bar, n, rest):
                n -= 1
            # A dotted quarter on a strong beat (the "3+3+2" figure), when the next beat is not a triplet beat.
            if (not meter.compound and not rest and n == 1 and e - s >= 18 and not meter.triplet_pulse(k)
                    and not meter.triplet_pulse(k + 1) and k_in_bar + 1 < meter.pulses
                    and (k_in_bar % 2 == 0 or meter.pulses == 3)):
                out.append((s, 18, False))
                s += 18
                continue
            if n * pt in VALUES:
                out.append((s, n * pt, False))
                s += n * pt
                continue
        # Syncopated quarter (eighth - quarter - eighth) when the note is exactly that long.
        if (not meter.compound and not rest and off == pt // 2 and e - s == pt and k_in_bar + 1 < meter.pulses
                and not meter.triplet_pulse(k) and not meter.triplet_pulse(k + 1)):
            out.append((s, pt, False))
            s += pt
            continue
        limit = min(e, (s // pt + 1) * pt) - s
        for length, tup in _within_pulse_lengths(meter, k, off):
            if length <= limit:
                out.append((s, length, tup))
                s += length
                break
        else:  # off the grid (should not happen): take what is left of the beat as is
            out.append((s, limit, False))
            s += limit
    return out


def write_voice(meter: Meter, events: list[Event], n_bars: int, first_bar_start: int, voice: Voice,
                drums: bool = False) -> list[list[Seg]]:
    """Segments of one voice for every bar. Bar 0 starts at `first_bar_start` (an anacrusis starts late)."""
    bar = meter.bar
    bars: list[list[Seg]] = [[] for _ in range(n_bars)]
    # Clip events to bars (ties across the bar line).
    pieces: list[list[tuple[int, int, Event, bool, bool]]] = [[] for _ in range(n_bars)]
    for ev in events:
        s, e = max(ev.start, first_bar_start), ev.end
        first = True
        while s < e:
            b = s // bar
            if b >= n_bars:
                break
            be = (b + 1) * bar
            ce = min(e, be)
            pieces[b].append((s - b * bar, ce - b * bar, ev, not first, ce < e))
            first = False
            s = ce
            if drums:
                break  # a drum hit never continues into the next bar

    for b in range(n_bars):
        bstart = first_bar_start if b == 0 else 0
        if not pieces[b]:
            if not voice.secondary:
                bars[b].append(Seg(bstart, bar - bstart, [], measure_rest=True, type="whole"))
            continue
        cursor = bstart
        segs: list[Seg] = []
        for s, e, ev, cont, more in sorted(pieces[b], key=lambda p: p[0]):
            if s < cursor:  # overlap left by rounding: start where the previous one ended
                s = cursor
                if s >= e:
                    continue
            if s > cursor:
                segs += _segs(meter, b, cursor, s, None, False, False, drums)
            segs += _segs(meter, b, s, e, ev, cont, more, drums)
            cursor = e
        if cursor < bar:
            segs += _segs(meter, b, cursor, bar, None, False, False, drums)
        bars[b] = segs
        _tuplets(meter, b, segs)
        _beams(meter, segs)
    return bars


def _segs(meter, b, s, e, ev: Event | None, tie_in: bool, tie_out: bool, drums: bool) -> list[Seg]:
    parts = decompose(meter, b, s, e, ev is None)
    out = []
    for i, (ps, pl, tup) in enumerate(parts):
        if ev is not None and drums and i > 0:
            ev_here = None  # the rest of a drum note's time is silence
        else:
            ev_here = ev
        if tup:
            typ, dots = TUPLET_VALUES.get(pl, ("eighth", 0))
            k = b * meter.pulses + ps // meter.pulse
            tuplet = (6, 4) if meter.division.get(k) == 6 else (3, 2)
        else:
            typ, dots = VALUES.get(pl, ("16th", 0))
            tuplet = None
        seg = Seg(ps, pl, list(ev_here.pitches) if ev_here else [], ev_here.velocity if ev_here else 80,
                  typ, dots, tuplet)
        if ev_here is not None and not drums:
            seg.tie_stop = tie_in or i > 0
            seg.tie_start = tie_out or i < len(parts) - 1
        out.append(seg)
    # Consecutive rests from a drum note's tail and the following gap would read better merged; keep it simple.
    return out


def _tuplets(meter: Meter, b: int, segs: list[Seg]) -> None:
    by_pulse: dict[int, list[Seg]] = {}
    for s in segs:
        if s.tuplet:
            by_pulse.setdefault(s.start // meter.pulse, []).append(s)
    for group in by_pulse.values():
        group[0].tuplet_mark.append("start")
        group[-1].tuplet_mark.append("stop")


def _beams(meter: Meter, segs: list[Seg]) -> None:
    """Beams within each beat; rests break them."""
    groups: list[list[Seg]] = []
    cur: list[Seg] = []
    cur_pulse = None
    for s in segs:
        pulse = s.start // meter.pulse
        beamable = s.pitches and s.type in BEAM_LEVEL and (s.start + s.dur - 1) // meter.pulse == pulse
        if beamable and (pulse == cur_pulse):
            cur.append(s)
            continue
        if len(cur) > 1:
            groups.append(cur)
        cur = [s] if beamable else []
        cur_pulse = pulse if beamable else None
    if len(cur) > 1:
        groups.append(cur)

    for g in groups:
        levels = [BEAM_LEVEL[s.type] for s in g]
        for lvl in (1, 2):
            i = 0
            while i < len(g):
                if levels[i] < lvl:
                    i += 1
                    continue
                j = i
                while j + 1 < len(g) and levels[j + 1] >= lvl:
                    j += 1
                if lvl == 1 or j > i:
                    if j == i:
                        g[i].beams[lvl] = "forward hook" if i == 0 else "backward hook"
                    else:
                        g[i].beams[lvl] = "begin"
                        for x in range(i + 1, j):
                            g[x].beams[lvl] = "continue"
                        g[j].beams[lvl] = "end"
                else:
                    g[i].beams[lvl] = "forward hook" if i == 0 else "backward hook"
                i = j + 1
