"""The song's beat grid (every beat and downbeat, following the band's real tempo drift).

`analysis.analyze_rhythm` (the BPM / key / chords tool) is the preferred analyzer. This module wraps it and falls
back to its own tracker when that module isn't available, so Click e guias works on either branch.
"""

import logging
from dataclasses import dataclass, field
from pathlib import Path

import librosa
import numpy as np

from . import audio_utils

log = logging.getLogger("sonidus.beatgrid")

SR = 22050
HOP = 256  # ~11.6 ms for tracking
FINE_SR = 44100
FINE_HOP = 64  # ~1.5 ms for placing each beat on its attack


@dataclass
class Grid:
    bpm: float
    beats: list[float]
    downbeats: list[float]
    time_signature: int = 4
    analyzer: str = "simple"
    beat_in_bar: list[int] = field(default_factory=list)  # 1 = downbeat

    def to_dict(self) -> dict:
        return {"bpm": round(self.bpm, 2), "time_signature": self.time_signature, "analyzer": self.analyzer,
                "beats": [round(b, 4) for b in self.beats], "downbeats": [round(d, 4) for d in self.downbeats]}

    @staticmethod
    def from_dict(d: dict) -> "Grid":
        g = Grid(float(d.get("bpm", 120.0)), [float(b) for b in d.get("beats", [])],
                 [float(x) for x in d.get("downbeats", [])], int(d.get("time_signature", 4) or 4),
                 d.get("analyzer", "simple"))
        g.number_beats()
        return g

    def number_beats(self) -> None:
        """Position of every beat in its bar (1..n), from the downbeats."""
        ts = self.time_signature
        db = np.asarray(self.downbeats)
        out = []
        for b in self.beats:
            prev = db[db <= b + 1e-3]
            if len(prev) == 0:
                # Pickup beats before the first downbeat count backwards from it.
                after = sum(1 for x in self.beats if b < x < (db[0] if len(db) else b) - 1e-3)
                out.append(((ts - 1 - after) % ts) + 1)
            else:
                out.append(sum(1 for x in self.beats if prev[-1] - 1e-3 <= x < b - 1e-3) % ts + 1)
        self.beat_in_bar = out

    def set_downbeat(self, at: float) -> None:
        """Makes the beat nearest `at` a "1" and re-counts every bar from it."""
        if not self.beats:
            return
        b = np.asarray(self.beats)
        a = int(np.argmin(np.abs(b - at)))
        ts = self.time_signature
        self.downbeats = [float(x) for i, x in enumerate(self.beats) if (i - a) % ts == 0]
        self.number_beats()

    def rescale(self, factor: float) -> None:
        """Half or double pulse, for when the tracker counted eighth notes of a ballad (or half notes)."""
        if len(self.beats) < 4 or factor == 1:
            return
        anchor = self.downbeats[0] if self.downbeats else self.beats[0]
        b = np.asarray(self.beats)
        if factor < 1:
            a = int(np.argmin(np.abs(b - anchor)))
            new = b[a % 2::2]
        else:
            mids = (b[:-1] + b[1:]) / 2
            new = np.sort(np.concatenate([b, mids, [b[-1] + (b[-1] - b[-2]) / 2]]))
        self.beats = [float(x) for x in new]
        self.bpm *= factor
        self.set_downbeat(anchor)

    def bar_period(self, at: float) -> float:
        return self.beat_period(at) * self.time_signature

    def beat_period(self, at: float) -> float:
        """Local beat length around `at` (median of the nearest intervals)."""
        b = np.asarray(self.beats)
        if len(b) < 2:
            return 60.0 / max(self.bpm, 1.0)
        i = int(np.clip(np.searchsorted(b, at), 1, len(b) - 1))
        lo, hi = max(1, i - 4), min(len(b), i + 4)
        return float(np.median(np.diff(b[lo - 1:hi])))


def analyze(rhythm_source: Path, extra_sources: list[Path] | None = None) -> Grid:
    """Grid from the most rhythmic audio (the Drums stem when there is one).

    `extra_sources` (bass, keys, guitar...) help where the drums are silent and to find the downbeats.
    """
    try:
        from .analysis import _mix_of, rhythm_of_signal  # provided by the BPM/key/chords tool
    except ImportError:
        rhythm_of_signal = None
    if rhythm_of_signal is not None:
        try:
            # The band together, as the BPM e tom tool hears it: Beat This! on the drums alone tends to count
            # half notes (Asa Morena: 60 BPM in 2/4 from the drums, 120 in 4/4 from the stems summed).
            r = rhythm_of_signal(_mix_of([rhythm_source, *(extra_sources or [])]))
            ts = r.get("time_signature") or 4
            beats_per_bar = int(ts[0] if isinstance(ts, (list, tuple)) else ts)  # [num, den] per analysis.py
            g = Grid(float(r["bpm"]), [float(b) for b in r["beats"]], [float(d) for d in r["downbeats"]],
                     beats_per_bar, "analysis")
            if len(g.beats) >= 8 and len(g.downbeats) >= 2:
                g.number_beats()
                return g
            log.warning("analyze_rhythm devolveu uma grade vazia; usando o rastreador próprio")
        except Exception:
            log.exception("analyze_rhythm falhou; usando o rastreador próprio")
    return track(rhythm_source, extra_sources or [])


# -- own tracker ----------------------------------------------------------------------------------------------------

def _load_mono(path: Path, sr: int) -> np.ndarray:
    y, _ = audio_utils.load(path, sr=sr, mono=True)
    return y[0]


def _norm(env: np.ndarray) -> np.ndarray:
    ref = np.percentile(env, 95) if env.size else 0.0
    return env / ref if ref > 1e-9 else env * 0.0


def _fit(a: np.ndarray, n: int) -> np.ndarray:
    return np.pad(a, (0, max(0, n - len(a))))[:n]


def _onset_env(y: np.ndarray, sr: int, hop: int, fmax: float | None = None, n_fft: int = 1024) -> np.ndarray:
    S = np.abs(librosa.stft(y, n_fft=n_fft, hop_length=hop))
    if fmax is not None:
        freqs = librosa.fft_frequencies(sr=sr, n_fft=(S.shape[0] - 1) * 2)
        S = S[freqs <= fmax]
    S = librosa.amplitude_to_db(S, ref=np.max)
    flux = np.maximum(0.0, np.diff(S, axis=1, prepend=S[:, :1]))
    return flux.mean(axis=0)


def _pick_tempo(env: np.ndarray) -> float:
    """Global tempo, preferring 70-160 BPM (where a worship band's click lives) over half/double readings."""
    tempi = librosa.feature.tempo(onset_envelope=env, sr=SR, hop_length=HOP, aggregate=None, start_bpm=110,
                                  max_tempo=240)
    t = float(np.median(tempi))
    while t > 160:
        t /= 2
    while t < 70:
        t *= 2
    return t


def track(rhythm_source: Path, extra_sources: list[Path]) -> Grid:
    y = _load_mono(rhythm_source, SR)
    env_main = _norm(_onset_env(y, SR, HOP))
    # Other instruments carry the pulse where the drums are silent (intros, breaks).
    env_other = np.zeros_like(env_main)
    harm_frames = []
    for p in extra_sources:
        try:
            yo = _load_mono(p, SR)
        except Exception:
            continue
        n = min(len(yo), len(y))
        e = _onset_env(yo[:n], SR, HOP)
        e = np.pad(e, (0, max(0, len(env_other) - len(e))))[: len(env_other)]
        env_other += _norm(e)
        harm_frames.append(yo[:n])
    if extra_sources:
        env_other = _norm(env_other)
    drums_level = _norm(librosa.feature.rms(y=y, frame_length=2048, hop_length=HOP)[0])
    drums_level = np.pad(drums_level, (0, max(0, len(env_main) - len(drums_level))))[: len(env_main)]
    # Where the drums play, they define the beat; elsewhere the band does.
    w = np.clip(drums_level * 4.0, 0.0, 1.0)
    env = w * env_main + (1.0 - w) * 0.6 * env_other

    bpm = _pick_tempo(env)
    _, frames = librosa.beat.beat_track(onset_envelope=env, sr=SR, hop_length=HOP, bpm=bpm, tightness=120,
                                        trim=False, units="frames")
    beats = librosa.frames_to_time(frames, sr=SR, hop_length=HOP)
    # No click before the music starts or after it ends (the tracker happily keeps going through silence).
    level = drums_level.copy()
    for h in harm_frames:
        level = np.maximum(level, _fit(_norm(librosa.feature.rms(y=h, frame_length=2048, hop_length=HOP)[0]), len(level)))
    audible = np.flatnonzero(level > 0.03)
    if len(audible):
        t0, t1 = audible[0] * HOP / SR, audible[-1] * HOP / SR
        beats = beats[(beats >= t0 - 0.15) & (beats <= t1 + 0.05)]
    beats = _fill_gaps(beats, bpm)
    beats = _refine(beats, rhythm_source, extra_sources)
    period = float(np.median(np.diff(beats))) if len(beats) > 1 else 60.0 / bpm
    bpm = 60.0 / period

    ts, phase = _meter_and_phase(beats, rhythm_source, extra_sources)
    downbeats = [float(b) for i, b in enumerate(beats) if (i - phase) % ts == 0]
    g = Grid(bpm, [float(b) for b in beats], downbeats, ts, "simple")
    g.number_beats()
    log.info("Grade: %.1f BPM, %d tempos, %d compassos de %d", bpm, len(beats), len(downbeats), ts)
    return g


def _fill_gaps(beats: np.ndarray, bpm: float) -> np.ndarray:
    """The tracker sometimes skips beats in a break; put them back evenly so the click never stops."""
    if len(beats) < 3:
        return beats
    out = [beats[0]]
    for a, b in zip(beats[:-1], beats[1:]):
        period = float(np.median(np.diff(out[-9:]))) if len(out) > 2 else 60.0 / bpm
        n = int(round((b - a) / period))
        if n >= 2:
            out.extend(a + (b - a) * k / n for k in range(1, n))
        out.append(b)
    return np.asarray(out)


def _refine(beats: np.ndarray, rhythm_source: Path, extra_sources: list[Path]) -> np.ndarray:
    """Moves each beat onto the attack it belongs to (the tracker works on an ~12 ms grid and lags slightly),
    then smooths, so a flam or a pushed note doesn't make the click jitter while slow tempo drift is kept."""
    y = _load_mono(rhythm_source, FINE_SR)
    # A short window: a long one sees the attack coming and puts the peak early.
    env = _onset_env(y, FINE_SR, FINE_HOP, fmax=10000, n_fft=512)
    t_env = np.arange(len(env)) * FINE_HOP / FINE_SR
    win = 0.035
    target = beats.copy()
    weight = np.zeros(len(beats))
    floor = np.percentile(env, 60)
    for i, b in enumerate(beats):
        lo, hi = np.searchsorted(t_env, [b - win, b + win])
        if hi - lo < 3:
            continue
        seg = env[lo:hi]
        k = int(np.argmax(seg))
        strength = seg[k] - floor
        if strength <= 0:
            continue
        target[i] = t_env[lo + k]
        weight[i] = strength
    if weight.max() <= 0:
        return beats
    weight = weight / np.percentile(weight[weight > 0], 90)
    weight = np.clip(weight, 0.0, 1.0)

    # Local linear fit over +-4 beats: keeps drift, removes per-hit jitter.
    out = beats.copy()
    idx = np.arange(len(beats), dtype=float)
    for i in range(len(beats)):
        lo, hi = max(0, i - 4), min(len(beats), i + 5)
        w = weight[lo:hi] + 1e-3
        x, t = idx[lo:hi], target[lo:hi]
        if (weight[lo:hi] > 0.05).sum() < 3:
            out[i] = target[i] if weight[i] > 0.3 else beats[i]
            continue
        A = np.vstack([x, np.ones_like(x)]).T
        coef, *_ = np.linalg.lstsq(A * w[:, None], t * w, rcond=None)
        fit = coef[0] * i + coef[1]
        # A strong, close attack wins over the fit (the drummer really played it there).
        out[i] = fit if weight[i] < 0.5 or abs(target[i] - fit) > 0.02 else 0.5 * (fit + target[i])
    return np.maximum.accumulate(out)


def _beat_features(beats: np.ndarray, rhythm_source: Path, extra_sources: list[Path]) -> np.ndarray:
    """Per beat: kick-band attack and harmonic change, the two cues that mark a bar's first beat."""
    y = _load_mono(rhythm_source, SR)
    low = _onset_env(y, SR, HOP, fmax=150)
    t = np.arange(len(low)) * HOP / SR
    feats = np.zeros((len(beats), 2))
    for i, b in enumerate(beats):
        lo, hi = np.searchsorted(t, [b - 0.05, b + 0.05])
        feats[i, 0] = low[lo:hi].max() if hi > lo else 0.0
    if extra_sources:
        harm = None
        for p in extra_sources:
            try:
                yo = _load_mono(p, SR)
            except Exception:
                continue
            c = librosa.feature.chroma_cqt(y=yo, sr=SR, hop_length=512)
            c = c * librosa.feature.rms(y=yo, hop_length=512)[0][None, : c.shape[1]]
            harm = c if harm is None else harm[:, : c.shape[1]] + c[:, : harm.shape[1]]
        if harm is not None:
            bf = librosa.time_to_frames(beats, sr=SR, hop_length=512)
            bf = np.clip(bf, 0, harm.shape[1] - 1)
            sync = librosa.util.sync(harm, np.concatenate([bf, [harm.shape[1]]]), aggregate=np.median)
            sync = sync[:, 1: len(beats) + 1]
            sync = sync / (np.linalg.norm(sync, axis=0, keepdims=True) + 1e-9)
            change = np.zeros(len(beats))
            change[1:] = 1.0 - np.sum(sync[:, 1:] * sync[:, :-1], axis=0)
            feats[:, 1] = change[: len(beats)]
    for k in range(feats.shape[1]):
        col = feats[:, k]
        s = col.std()
        feats[:, k] = (col - col.mean()) / s if s > 1e-9 else 0.0
    return feats


def _meter_and_phase(beats: np.ndarray, rhythm_source: Path, extra_sources: list[Path]) -> tuple[int, int]:
    if len(beats) < 16:
        return 4, 0
    f = _beat_features(beats, rhythm_source, extra_sources)
    score = f[:, 0] + 1.2 * f[:, 1]
    best = {}
    for ts in (4, 3):
        means = [score[p::ts].mean() for p in range(ts)]
        p = int(np.argmax(means))
        others = [m for q, m in enumerate(means) if q != p]
        best[ts] = (means[p] - max(others), p)
    # 3/4 only when it is clearly the better fit: most worship songs are in 4.
    ts = 3 if best[3][0] > best[4][0] * 1.5 + 0.15 else 4
    log.info("Compasso: 4/4 contraste %.2f, 3/4 contraste %.2f -> %d", best[4][0], best[3][0], ts)
    return ts, best[ts][1]
