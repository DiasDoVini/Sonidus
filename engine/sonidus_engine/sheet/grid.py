"""Where the beats and bar lines are.

Our transcriptions store notes at their real times, at one detected tempo that is often off (or just the 120 BPM
default), with beat 1 wherever the audio happened to start. So the grid is estimated from the notes themselves:
tempo and beat positions (beat tracking on an onset envelope built from the MIDI, preferring the drums), the feel
(straight, swung or compound), the meter and which beat is the downbeat (kick, crash, bass notes and chord changes
fall on it; the snare's backbeat does not).

A file that already sits on a grid (exported from a DAW or notation program) is trusted as it is.
"""

import logging
import math
from dataclasses import dataclass

import numpy as np

from ..i18n import t
from .midi_in import MidiData, is_quantized

log = logging.getLogger("sonidus.sheet")

FPS = 100  # onset envelope frame rate

KICKS = {35, 36}
SNARES = {37, 38, 39, 40}
CRASHES = {49, 52, 55, 57}
TOMS = {41, 43, 45, 47, 48, 50}


@dataclass
class Grid:
    pulses_per_bar: int
    compound: bool          # pulse = dotted quarter (6/8, 12/8) instead of quarter
    bar0: int               # pulse index of the first bar line
    pickup: int             # pulses actually shown in bar 0 when it is an anacrusis (0 = full first bar)
    swing8: float | None    # where swung off-beat eighths fall (None = straight); written straight + "Swing"
    swing16: float | None   # same for sixteenths (samba, funk): written straight
    bpm: float              # pulses per minute, for the tempo mark
    from_ticks: bool        # positions come from the file's ticks (already quantized)
    beat_times: np.ndarray | None = None  # seconds of pulse 0, 1, 2... (performance files)
    steady: bool = True     # one constant tempo fits the whole file

    @property
    def swing(self) -> bool:
        return self.swing8 is not None

    def straighten(self, p: float) -> float:
        """Moves swung off-beats back to where they are written."""
        k = math.floor(p)
        x = p - k
        if self.swing8:
            s = self.swing8
            x = x * 0.5 / s if x < s else 0.5 + (x - s) * 0.5 / (1 - s)
        elif self.swing16:
            s = self.swing16
            h = 0.5 if x >= 0.5 else 0.0
            y = x - h
            y = y * 0.25 / s if y < s else 0.25 + (y - s) * 0.25 / (0.5 - s)
            x = h + y
        return k + x

    @property
    def pulse_ticks(self) -> int:
        return 18 if self.compound else 12  # divisions: 12 per quarter note

    @property
    def bar_ticks(self) -> int:
        return self.pulse_ticks * self.pulses_per_bar

    @property
    def time_signature(self) -> tuple[int, int]:
        return (self.pulses_per_bar * 3, 8) if self.compound else (self.pulses_per_bar, 4)

    def pos(self, seconds: float, quarters: float) -> float:
        """Position in pulses of a note."""
        if self.from_ticks:
            return quarters / (1.5 if self.compound else 1.0)
        bt = self.beat_times
        if seconds <= bt[0]:
            return (seconds - bt[0]) / (bt[1] - bt[0])
        if seconds >= bt[-1]:
            return len(bt) - 1 + (seconds - bt[-1]) / (bt[-1] - bt[-2])
        return float(np.interp(seconds, bt, np.arange(len(bt))))


# -- onsets -------------------------------------------------------------------------------------------------------

def _onsets(data: MidiData, kind: str) -> list[tuple[float, float, int, int]]:
    """(seconds, weight for the beat tracker, pitch, velocity) per note onset."""
    out = []
    for n in data.notes:
        v = n.velocity / 100.0
        if kind == "drums":
            w = 1.0 if n.pitch in KICKS else 0.9 if n.pitch in SNARES else 0.8 if n.pitch in CRASHES \
                else 0.6 if n.pitch in TOMS else 0.35
        else:
            low = min(max((64 - n.pitch) / 24.0, 0.0), 1.0)
            w = 0.4 + 0.6 * low
        out.append((n.start, w * max(v, 0.3), n.pitch, n.velocity))
    return out


def _envelope(onsets: list[tuple[float, float, int, int]], length: float) -> np.ndarray:
    env = np.zeros(int((length + 4) * FPS) + 1)
    for t, w, _, _ in onsets:
        f = int(round(t * FPS))
        if 0 <= f < len(env):
            env[f] += w
    k = np.exp(-0.5 * (np.arange(-6, 7) / 2.0) ** 2)
    return np.convolve(env, k / k.sum(), mode="same")


# -- tempo & beats ------------------------------------------------------------------------------------------------

def _track_beats(env: np.ndarray, start_bpm: float, fixed_bpm: float | None) -> tuple[np.ndarray, float]:
    import librosa

    if fixed_bpm:
        bpm = fixed_bpm
    else:
        tempo = librosa.feature.tempo(onset_envelope=env, sr=FPS, hop_length=1, start_bpm=start_bpm)
        bpm = float(np.atleast_1d(tempo)[0])
        while bpm > 165:
            bpm /= 2
        while bpm < 55:
            bpm *= 2
    _, beats = librosa.beat.beat_track(onset_envelope=env, sr=FPS, hop_length=1, bpm=bpm, tightness=300,
                                       trim=False, units="time")
    return np.asarray(beats, dtype=float), bpm


def _repair(beats: np.ndarray) -> np.ndarray:
    """Fill beats the tracker skipped and drop ones it doubled."""
    if len(beats) < 4:
        return beats
    ibi = float(np.median(np.diff(beats)))
    out = [beats[0]]
    for b in beats[1:]:
        gap = b - out[-1]
        if gap < 0.6 * ibi:
            continue
        n = int(round(gap / ibi))
        for j in range(1, n):
            out.append(out[-1] + gap / n if j == 1 else out[-1] + gap / n)
        out.append(b)
    return np.asarray(out)


def _regularize(beats: np.ndarray, onsets, length: float) -> tuple[np.ndarray, bool]:
    """A straight line through the beats when the song keeps one tempo (played to a click), a smoothed curve
    when it drifts. Then nudges the phase onto the strong onsets and extends the grid over the whole file."""
    idx = np.arange(len(beats))
    p, c = np.polyfit(idx, beats, 1)
    resid = beats - (p * idx + c)
    rms = float(np.sqrt(np.mean(resid ** 2)))
    steady = rms < max(0.02, 0.05 * p)
    if steady:
        fitted = p * idx + c
    else:
        from scipy.signal import savgol_filter

        win = min(len(beats) - (1 - len(beats) % 2), 9)
        fitted = savgol_filter(beats, win, 1) if win >= 5 else beats.astype(float)
    log.info("Grid: %.2f BPM, deviation %.0f ms -> %s", 60.0 / p, rms * 1000, "steady tempo" if steady else "free tempo")

    # Extend one pulse at a time with the edge period until the grid covers the file (plus a margin).
    period0 = fitted[1] - fitted[0]
    head = []
    t = fitted[0]
    while t > -2 * period0 * 4:
        t -= period0
        head.append(t)
    period1 = fitted[-1] - fitted[-2]
    tail = []
    t = fitted[-1]
    while t < length + period1 * 8:
        t += period1
        tail.append(t)
    grid = np.concatenate([head[::-1], fitted, tail])

    # Phase: the weighted circular mean of strong onsets relative to the beats.
    def phase_of(g):
        pos = np.interp([o[0] for o in onsets], g, np.arange(len(g)))
        w = np.array([o[1] for o in onsets])
        return np.sum(w * np.exp(2j * np.pi * pos)), w.sum()

    z, wsum = phase_of(grid)
    if wsum > 0 and z.real < -0.15 * wsum:  # the tracker locked onto the off-beats
        grid = grid + 0.5 * np.gradient(grid)
        z, wsum = phase_of(grid)
    turns = float(np.angle(z) / (2 * np.pi))
    if abs(turns) < 0.2:
        grid = grid + turns * np.gradient(grid)
    return grid, steady


# -- feel, meter, downbeat ----------------------------------------------------------------------------------------

def _feel(positions: np.ndarray) -> tuple[bool, float | None, float | None]:
    """(compound, swung eighths, swung sixteenths). A swing value is where the off-beat really falls (0.5 / 0.25
    when straight; e.g. 0.64 for a shuffle, 0.31 for the swung sixteenths of samba and funk)."""
    f = positions - np.floor(positions)
    d = lambda x: np.abs(f - x)  # noqa: E731
    trip1 = int(np.sum((d(1 / 3) < 0.05) & (d(0.25) > 0.06)))
    trip2 = int(np.sum((d(2 / 3) < 0.05) & (d(0.75) > 0.06)))
    eighth = int(np.sum(d(0.5) < 0.06))

    # Off-beat sixteenths, both halves of the beat folded together: straight ones sit at 0.25.
    a = f[(f > 0.18) & (f < 0.43)]
    b = f[(f > 0.68) & (f < 0.93)] - 0.5
    x16 = np.concatenate([a, b])
    swing16 = None
    if len(x16) >= 24 and len(b) >= 0.4 * len(a):
        med = float(np.median(x16))
        if 0.285 <= med <= 0.375:
            swing16 = med

    # Off-beat eighths: straight ones sit at 0.5, swung ones later.
    x8 = f[(f > 0.44) & (f < 0.76)]
    swing8 = None
    if len(x8) >= 24 and swing16 is None:
        med = float(np.median(x8))
        if 0.57 <= med <= 0.72 and trip1 < 0.35 * max(trip2, 1):
            swing8 = med

    compound = (trip1 + trip2) >= 24 and trip1 > 0.35 * trip2 and (trip1 + trip2) > 1.3 * eighth \
        and swing16 is None
    if compound:
        swing8 = None
    log.info("Subdivisions: 1/3=%d 2/3=%d 1/2=%d sw8=%s sw16=%s -> %s", trip1, trip2, eighth,
             f"{swing8:.2f}" if swing8 else "-", f"{swing16:.2f}" if swing16 else "-",
             "compound" if compound else "swing" if swing8 else "binary")
    return compound, swing8, swing16


def _accents(parts, grid_pos, n_pulses: int) -> np.ndarray:
    """How much each pulse sounds like a downbeat."""
    acc = np.zeros(n_pulses + 1)
    chroma = np.zeros((n_pulses + 1, 12))
    for data, kind in parts:
        for n in data.notes:
            p = grid_pos(n)
            k = int(round(p))
            if not 0 <= k <= n_pulses:
                continue
            on_beat = abs(p - k) < 0.15
            v = n.velocity / 100.0
            if kind == "drums":
                if on_beat:
                    acc[k] += (1.0 if n.pitch in KICKS else 1.6 if n.pitch in CRASHES
                               else -0.7 if n.pitch in SNARES else 0.0) * max(v, 0.4)
                continue
            if on_beat:
                acc[k] += (1.0 if kind == "bass" else 0.5 if n.pitch < 55 else 0.15) * max(v, 0.4)
            # Harmony: which pitch classes sound in each pulse (duration-weighted).
            e = grid_pos(n, end=True)
            for j in range(max(int(math.floor(p)), 0), min(int(math.ceil(e)), n_pulses + 1)):
                chroma[j, n.pitch % 12] += 1.0
    # Chords change on downbeats.
    norm = np.linalg.norm(chroma, axis=1) + 1e-9
    c = chroma / norm[:, None]
    change = np.zeros(n_pulses + 1)
    change[1:] = 1.0 - np.sum(c[1:] * c[:-1], axis=1)
    change[norm < 1e-3] = 0.0
    return acc + 1.2 * change


def _best_phase(acc: np.ndarray, m: int) -> tuple[int, float]:
    scores = [float(np.mean(acc[ph::m])) for ph in range(m)]
    ph = int(np.argmax(scores))
    spread = float(np.std(acc)) + 1e-9
    return ph, (scores[ph] - float(np.mean(acc))) / spread


# -- entry point --------------------------------------------------------------------------------------------------

def estimate(context: list[tuple[MidiData, str]], grid_source: tuple[MidiData, str] | None,
             bpm: float | None = None, time_signature: str | None = None) -> Grid:
    """`context`: every (file, kind) of the song, not only the ones going into this score, so separate
    conversions of the same song get the same bars. `grid_source`: the song's drums when available."""
    all_notes = [n for d, _ in context for n in d.notes]
    if not all_notes:
        raise ValueError(t("The MIDI has no notes"))

    forced_m, forced_compound = None, None
    if time_signature and time_signature != "auto":
        num, den = (int(x) for x in time_signature.split("/"))
        forced_compound = den == 8 and num % 3 == 0
        forced_m = num // 3 if forced_compound else num

    if all(is_quantized(d) for d, _ in context) and not bpm:
        ts = next((d.time_signature for d, _ in context if d.time_signature), (4, 4))
        compound = forced_compound if forced_compound is not None else (ts[1] == 8 and ts[0] % 3 == 0)
        m = forced_m or (ts[0] // 3 if compound else ts[0] if ts[1] == 4 else 4)
        first = min(n.start_q for n in all_notes) / (1.5 if compound else 1.0)
        bar0 = int(math.floor(first / m + 1e-6)) * m
        return Grid(m, compound, bar0, 0, None, None, context[0][0].bpm / (1.5 if compound else 1.0), True)

    src_data, src_kind = grid_source if grid_source else (None, None)
    onsets = _onsets(src_data, src_kind) if src_data is not None and len(src_data.notes) >= 32 else []
    if not onsets:
        onsets = [o for d, k in context for o in _onsets(d, k)]
    length = max(max(n.end for n in all_notes), max(o[0] for o in onsets))

    env = _envelope(onsets, length)
    file_bpm = context[0][0].bpm
    beats, _ = _track_beats(env, file_bpm if 55 <= file_bpm <= 180 else 110.0, bpm)
    if len(beats) < 8:  # too few notes to track: trust the file's tempo
        period = 60.0 / (bpm or file_bpm)
        beats = np.arange(0, length + period, period)
    beats, steady = _regularize(_repair(beats), onsets, length)

    def make_pos(b):
        idx = np.arange(len(b))

        def gpos(n, end=False):
            t = n.end if end else n.start
            return float(np.interp(t, b, idx))
        return gpos

    gpos = make_pos(beats)
    positions = np.array([gpos(n) for n in all_notes])
    compound, swing8, swing16 = _feel(positions)
    if forced_compound is not None:
        compound = forced_compound
        if compound:
            swing8 = swing16 = None

    if compound:
        # Pulse = dotted quarter. If the tracker followed the eighth notes, every third beat is a pulse.
        ibi = float(np.median(np.diff(beats)))
        if 60.0 / ibi > 110:
            ph, _ = _best_phase(_accents(context, gpos, len(beats) - 1), 3)
            beats = beats[ph::3]
            gpos = make_pos(beats)

    n_pulses = len(beats) - 1
    acc = _accents(context, gpos, n_pulses)
    if forced_m:
        m = forced_m
        phase, _ = _best_phase(acc, m)
    else:
        cands = [4, 2] if compound else [4, 3]
        best = {mm: _best_phase(acc, mm) for mm in cands}
        m = cands[0]
        if best[cands[1]][1] > 1.3 * max(best[cands[0]][1], 0.05):
            m = cands[1]
        phase = best[m][0]

    first = min(gpos(n) for n in all_notes)
    first_pulse = int(math.floor(first + 0.12))
    bar0 = phase + m * int(math.floor((first_pulse - phase) / m))
    pickup = (bar0 + m - first_pulse) if first_pulse > bar0 else 0

    ibi = float(np.median(np.diff(beats)))
    grid = Grid(m, compound, bar0, pickup, swing8, swing16, 60.0 / ibi, False, beats, steady)
    log.info("Meter %d/%d, pickup %d, swing %s/%s, %.1f BPM", *grid.time_signature, pickup, swing8, swing16,
             grid.bpm)
    return grid
