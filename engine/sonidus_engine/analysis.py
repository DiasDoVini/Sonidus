"""Musical analysis of a song: tempo and beat grid, key, and chords.

Public API (other modules call these; keep names and return shapes):
    analyze_rhythm(path) -> {"bpm": float, "beats": [s], "downbeats": [s], "time_signature": [num, den]}
    analyze_key(path)    -> {"key": "A", "mode": "minor", "confidence": float}
    analyze_chords(path, stems=None, ...) -> {"chords": [{"start", "end", "label", "root", "quality", "bass"}], ...}

How:
  * Beats/downbeats: Beat This! (CPJKU, MIT code and weights) when its checkpoint is available, otherwise
    librosa's onset envelope + dynamic-programming beat tracker with our own bar/meter estimate.
  * Pitch content: the vendored Basic Pitch model (Apache-2.0) gives a per-semitone "this note sounds"
    salience, which is much cleaner than a raw chromagram (no overtones, no drums). Folded into a treble
    chroma (harmony) and a bass chroma (root / inversion), beat-synchronous.
  * Key: duration-weighted pitch-class profile matched against major/minor key profiles; the relative
    major/minor ambiguity is settled by which tonic chord the song actually dwells on, starts and ends on.
  * Chords: template matching (triads, sevenths, sus4, dim, half-dim) + bass agreement + a key prior,
    smoothed with Viterbi so the harmony doesn't flicker; slash chords when the bass holds a chord tone.

No non-commercial models: madmom's and Chordino's are not used.
"""

from __future__ import annotations

import json
import logging
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from . import audio_utils
from .config import MODELS_DIR
from .i18n import t
from .jobs import JobContext

log = logging.getLogger("sonidus.analysis")

SR = 22050  # Basic Pitch's rate; also plenty for beat tracking
NOTE_NAMES_SHARP = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
NOTE_NAMES_FLAT = ["C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"]
# Keys written with flats (major tonic pitch classes; minor keys use their relative major).
_FLAT_MAJORS = {5, 10, 3, 8, 1, 6}  # F Bb Eb Ab Db Gb

# Stems that carry harmony, and how much each counts (vocals: the melody is mostly passing tones).
HARMONIC_STEMS = {"Piano": 1.0, "Guitar": 1.0, "Other": 0.8, "Backing Vocals": 0.35, "Vocals": 0.2,
                  "Lead Vocals": 0.15, "Instrumental": 1.0}
MIX_STEMS = ("Vocals", "Lead Vocals", "Backing Vocals", "Drums", "Bass", "Guitar", "Piano", "Other", "Instrumental")


# ================================================================================================================
# audio helpers
# ================================================================================================================

def _load_mono(path: str | Path) -> np.ndarray:
    data, _ = audio_utils.load(path, sr=SR, mono=True)
    return data[0].astype(np.float32)


def _mix_of(paths: list[Path]) -> np.ndarray:
    acc = None
    for p in paths:
        y = _load_mono(p)
        if acc is None:
            acc = y
        else:
            n = max(len(acc), len(y))
            acc = np.pad(acc, (0, n - len(acc))) + np.pad(y, (0, n - len(y)))
    return acc if acc is not None else np.zeros(SR, dtype=np.float32)


def stem_label(path: Path) -> tuple[str, str | None]:
    """"Song - Bass.wav" -> ("Song", "Bass") for our own stems (drum pieces like "Kick" count too)."""
    stem = path.stem
    if " - " in stem:
        base, label = stem.rsplit(" - ", 1)
        label = label.split(" (")[0]  # "Piano (2)"
        if label in MIX_STEMS or label in ("Kick", "Snare", "Toms", "Hi-Hat", "Ride", "Crash"):
            return base, label
    return stem, None


def find_stems(src: Path, explicit: list[str] | None = None) -> dict[str, Path]:
    """Stems of the same song: given explicitly (the plugin passes a separation's outputs) or, when `src` is
    one of our stems, its siblings in the folder. Returns {label: path} for the main stems only."""
    out: dict[str, Path] = {}
    candidates = [Path(p) for p in explicit] if explicit else []
    if not candidates:
        base, label = stem_label(src)
        if label is not None and src.parent.is_dir():
            candidates = [f for f in src.parent.iterdir() if f.suffix.lower() in (".wav", ".flac", ".aif", ".aiff", ".mp3")
                          and stem_label(f)[0] == base]
    for f in sorted(candidates, key=lambda f: len(f.name)):  # "Bass.wav" before "Bass (2).wav"
        _, label = stem_label(f)
        if label in MIX_STEMS and label not in out and f.exists():
            out[label] = f
    # A folder can hold several separations of one song: don't count the voice (or the band) twice.
    if "Lead Vocals" in out or "Backing Vocals" in out:
        out.pop("Vocals", None)
    if len(out.keys() & {"Drums", "Bass", "Guitar", "Piano", "Other"}) >= 2:
        out.pop("Instrumental", None)
    return out


# ================================================================================================================
# rhythm
# ================================================================================================================

# Same file Beat This! itself downloads for checkpoint_path="final0" (its CHECKPOINT_URL + "/final0.ckpt").
BEAT_THIS_URL = "https://cloud.cp.jku.at/public.php/dav/files/7ik4RrBKTS273gp/final0.ckpt"
BEAT_THIS_CKPT = MODELS_DIR / "beat_this-final0.ckpt"
BEAT_THIS_MIN_BYTES = 50_000_000  # the real file is ~81 MB; anything smaller is an error page or a cut download
_beat_this = None              # Audio2Beats once loaded; False = package missing (use librosa for good)
_download_failed_at = 0.0      # offline / server down: retry later, not on every job


def beat_this_available() -> bool:
    """The package is installed (the checkpoint may still need downloading)."""
    import importlib.util

    return importlib.util.find_spec("beat_this") is not None


def beat_this_needs_download() -> bool:
    return beat_this_available() and not BEAT_THIS_CKPT.exists()


def download_beat_this(report=None) -> bool:
    """Fetches the Beat This! checkpoint (MIT, ~81 MB) into MODELS_DIR once. `report(fraction)` gets progress.
    False (and librosa is used) when offline or the download fails; retried after 10 minutes."""
    global _download_failed_at
    import time
    import urllib.request

    if BEAT_THIS_CKPT.exists():
        return True
    if time.time() - _download_failed_at < 600:
        return False
    tmp = BEAT_THIS_CKPT.with_name(BEAT_THIS_CKPT.name + ".part")
    try:
        BEAT_THIS_CKPT.parent.mkdir(parents=True, exist_ok=True)
        log.info("Downloading the Beat This! beat model from %s", BEAT_THIS_URL)
        req = urllib.request.Request(BEAT_THIS_URL, headers={"User-Agent": "sonidus-engine"})
        with urllib.request.urlopen(req, timeout=30) as r, open(tmp, "wb") as f:
            total = int(r.headers.get("Content-Length") or 0) or 81_058_141
            done = 0
            while chunk := r.read(1 << 20):
                f.write(chunk)
                done += len(chunk)
                if report:
                    report(min(1.0, done / total))
        if tmp.stat().st_size < BEAT_THIS_MIN_BYTES:
            raise IOError(f"incomplete download ({tmp.stat().st_size} bytes)")
        tmp.replace(BEAT_THIS_CKPT)
        return True
    except Exception as e:  # offline, server down, disk full: not worth a traceback
        log.warning("Could not download Beat This! (%s); using the librosa detector", e)
        _download_failed_at = time.time()
        tmp.unlink(missing_ok=True)
        return False


def _beat_this_model(report=None):
    """Beat This! (CPJKU, MIT code and weights). None when the package or the checkpoint isn't available."""
    global _beat_this
    if _beat_this is False:
        return None
    if _beat_this is None:
        if not beat_this_available():
            _beat_this = False
            return None
        if not download_beat_this(report):
            return None
        import torch
        from beat_this.inference import Audio2Beats

        device = "cuda" if torch.cuda.is_available() else "cpu"
        try:
            _beat_this = Audio2Beats(checkpoint_path=str(BEAT_THIS_CKPT), device=device, dbn=False)
        except Exception:
            # A corrupt checkpoint: drop it so the next job downloads it again.
            log.exception("Unreadable Beat This! checkpoint; deleting it to download again")
            BEAT_THIS_CKPT.unlink(missing_ok=True)
            return None
    return _beat_this


def _beats_beat_this(y: np.ndarray, report=None) -> tuple[np.ndarray, np.ndarray] | None:
    model = _beat_this_model(report)
    if model is None:
        return None
    a, b = model(y, SR)
    a, b = np.asarray(a, dtype=float).ravel(), np.asarray(b, dtype=float).ravel()
    # (beats, downbeats): the downbeats are the subset, whatever order this version returns them in.
    return (a, b) if len(a) >= len(b) else (b, a)


def _tempo_prior(bpm: np.ndarray) -> np.ndarray:
    # Log-normal around 100 BPM: halves/doubles outside 60..180 are the usual tracker mistakes.
    return np.exp(-0.5 * (np.log2(bpm / 100.0) / 0.6) ** 2)


def _beats_librosa(y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    import librosa

    hop = 256
    env = librosa.onset.onset_strength(y=y, sr=SR, hop_length=hop, aggregate=np.median)
    # Tempo: autocorrelation tempogram, weighted toward the 70-140 BPM range.
    tg = librosa.autocorrelate(env - env.mean())
    lags = np.arange(len(tg))
    fps = SR / hop
    with np.errstate(divide="ignore"):
        bpms = 60.0 * fps / lags
    ok = (bpms >= 50) & (bpms <= 200)
    score = np.where(ok, tg * _tempo_prior(np.where(ok, bpms, 100.0)), -np.inf)
    lag = int(np.argmax(score))
    # Parabolic refinement of the lag for a sub-frame tempo.
    if 1 <= lag < len(tg) - 1:
        a, b, c = tg[lag - 1], tg[lag], tg[lag + 1]
        d = 0.5 * (a - c) / (a - 2 * b + c) if (a - 2 * b + c) != 0 else 0.0
        lag_f = lag + float(np.clip(d, -0.5, 0.5))
    else:
        lag_f = float(lag)
    bpm = 60.0 * fps / lag_f
    _, beat_frames = librosa.beat.beat_track(onset_envelope=env, sr=SR, hop_length=hop, bpm=bpm, tightness=200,
                                             trim=False)
    beats = librosa.frames_to_time(beat_frames, sr=SR, hop_length=hop)
    return beats, np.array([])


def _downbeats_from_audio(y: np.ndarray, beats: np.ndarray) -> np.ndarray:
    """No downbeat model: pick meter (3 or 4) and bar phase where bass onsets and harmonic changes line up."""
    import librosa

    if len(beats) < 8:
        return beats[:1]
    hop = 256
    low = librosa.onset.onset_strength(y=y, sr=SR, hop_length=hop, fmax=200, n_mels=32)
    chroma = librosa.feature.chroma_cqt(y=y, sr=SR, hop_length=hop * 2)
    frames = librosa.time_to_frames(beats, sr=SR, hop_length=hop)
    frames = np.clip(frames, 0, len(low) - 1)
    lo = np.array([low[max(0, f - 2): f + 3].max() for f in frames])
    cf = np.clip(frames // 2, 0, chroma.shape[1] - 1)
    ends = np.r_[cf[1:], chroma.shape[1]]
    sync = np.stack([chroma[:, a:max(b, a + 1)].mean(axis=1) for a, b in zip(cf, ends)], axis=1)
    sync = sync / (np.linalg.norm(sync, axis=0, keepdims=True) + 1e-9)
    change = np.r_[0, 1 - np.sum(sync[:, 1:] * sync[:, :-1], axis=0)][: len(beats)]
    feat = lo / (lo.max() + 1e-9) + change / (change.max() + 1e-9)
    best, best_score = (4, 0), -np.inf
    for m, weight in ((4, 1.0), (3, 0.9)):
        for p in range(m):
            on = feat[p::m].mean()
            off = np.delete(feat, np.arange(p, len(feat), m)).mean()
            s = (on - off) * weight
            if s > best_score:
                best, best_score = (m, p), s
    m, p = best
    return beats[p::m]


def _bpm_from_beats(beats: np.ndarray) -> float:
    if len(beats) < 2:
        return 120.0
    ibi = np.diff(beats)
    med = np.median(ibi)
    ibi = ibi[(ibi > 0.7 * med) & (ibi < 1.3 * med)]  # drop gaps and double hits
    bpm = 60.0 / float(np.mean(ibi)) if len(ibi) else 60.0 / med
    # Most songs are recorded to a click at an integer (or half) BPM.
    if abs(bpm - round(bpm)) < 0.25:
        bpm = float(round(bpm))
    return round(bpm, 1)


def _time_signature(beats: np.ndarray, downbeats: np.ndarray) -> list[int]:
    if len(downbeats) < 3:
        return [4, 4]
    counts = [int(np.sum((beats >= a - 0.02) & (beats < b - 0.02))) for a, b in zip(downbeats[:-1], downbeats[1:])]
    counts = [c for c in counts if 2 <= c <= 7]
    if not counts:
        return [4, 4]
    num = int(np.bincount(counts).argmax())
    return [num, 8] if num in (6, 9, 12) else [num, 4]


def rhythm_of_signal(y: np.ndarray, report=None) -> dict:
    """`report(fraction)`: progress of the one-time Beat This! download, if it happens now."""
    res = None
    try:
        res = _beats_beat_this(y, report)
    except Exception:
        log.exception("Beat This! failed; using the librosa detector")
    if res is None:
        beats, downbeats = _beats_librosa(y)
        downbeats = _downbeats_from_audio(y, beats)
    else:
        beats, downbeats = res
        if len(downbeats) < 2:
            downbeats = _downbeats_from_audio(y, beats)
    return {
        "bpm": _bpm_from_beats(beats),
        "beats": [round(float(b), 3) for b in beats],
        "downbeats": [round(float(b), 3) for b in downbeats],
        "time_signature": _time_signature(beats, downbeats),
    }


def analyze_rhythm(path) -> dict:
    """Tempo and beat grid of an audio file: {"bpm", "beats", "downbeats", "time_signature": [num, den]}."""
    return rhythm_of_signal(_load_mono(path))


# ================================================================================================================
# pitch content
# ================================================================================================================

@dataclass
class PitchContent:
    times: np.ndarray   # frame times (s)
    treble: np.ndarray  # (frames, 12) harmony chroma
    bass: np.ndarray    # (frames, 12) bass chroma
    energy: np.ndarray  # (frames,) how much pitched content there is


def _level_db(y: np.ndarray, n_frames: int) -> np.ndarray:
    """Frame RMS in dB on Basic Pitch's frame grid."""
    from .vendor import basic_pitch as bp

    hop = bp.FFT_HOP
    pad = np.pad(y, (hop, hop + n_frames * hop))
    frames = pad[: (len(pad) // hop) * hop].reshape(-1, hop)
    rms = np.sqrt(np.convolve((frames ** 2).mean(axis=1), np.ones(8) / 8, mode="same"))[:n_frames]
    return 20 * np.log10(np.maximum(rms, 1e-7))


def _salience(y: np.ndarray, ref_db: float | None = None, report=None) -> np.ndarray:
    """(frames, 88) note salience, 0..1. Basic Pitch normalizes its input, so it also "hears" notes in near
    silence (a stem's bleed, the gaps between phrases): weigh each frame by how loud the audio really is,
    relative to `ref_db` (the song's loud level), and drop the model's low-confidence haze."""
    from .vendor import basic_pitch as bp

    n = int(len(y) * bp.ANNOTATIONS_FPS / bp.SAMPLE_RATE)
    peak = float(np.abs(y).max()) if y.size else 0.0
    if peak < 1e-4:
        return np.zeros((n, 88), dtype=np.float32)
    note = bp.run_inference(y / peak * 0.9, progress=report).note
    db = _level_db(y, note.shape[0])
    ref = float(np.percentile(db, 95)) if ref_db is None else ref_db
    gate = np.clip((db - (ref - 40.0)) / 25.0, 0.0, 1.0)
    return (np.clip((note - 0.12) / 0.88, 0.0, 1.0) * gate[:, None]).astype(np.float32)


def _fold(note: np.ndarray, lo: int, hi: int, tilt: float = 0.0) -> np.ndarray:
    """Sum note salience of MIDI pitches lo..hi into 12 pitch classes; `tilt` > 0 favours lower notes."""
    from .vendor.basic_pitch import MIDI_OFFSET

    out = np.zeros((note.shape[0], 12), dtype=np.float32)
    for midi in range(lo, hi + 1):
        b = midi - MIDI_OFFSET
        if 0 <= b < note.shape[1]:
            w = 1.0 / (1.0 + tilt * (midi - lo) / 12.0)
            out[:, midi % 12] += w * note[:, b]
    return out


def _bass_line(note: np.ndarray, lo: int = 28, hi: int = 55) -> np.ndarray:
    """Per frame, the lowest clearly-sounding note's pitch class (the bass voice), as a soft one-hot."""
    from .vendor.basic_pitch import MIDI_OFFSET

    seg = note[:, lo - MIDI_OFFSET: hi - MIDI_OFFSET + 1]
    out = np.zeros((note.shape[0], 12), dtype=np.float32)
    strong = seg >= np.maximum(0.3, 0.5 * seg.max(axis=1, keepdims=True))
    has = strong.any(axis=1)
    idx = np.argmax(strong, axis=1)  # first (lowest) strong bin
    for f in np.nonzero(has)[0]:
        out[f, (lo + idx[f]) % 12] = seg[f, idx[f]]
    return out


# Harmony is read from the mix even when stems exist: the separated harmonic stems lose the notes that
# bleed between them (a pad in "Other", the guitar in "Piano"), and tested worse on real songs. The Bass stem
# does help with the roots.
HARMONY_FROM = "mix"  # "mix" | "stems" | "both"


def pitch_content(mix: np.ndarray, stems: dict[str, np.ndarray] | None = None, report=None) -> PitchContent:
    """Harmony from the harmonic stems when a separation exists (vocal melody and drums out of the way),
    otherwise from the mix. Bass from the Bass stem when there is one."""
    from .vendor import basic_pitch as bp

    stems = stems or {}
    harmonic = {k: v for k, v in stems.items() if k in HARMONIC_STEMS} if HARMONY_FROM != "mix" else {}
    jobs = list(harmonic.items()) + ([("Bass", stems["Bass"])] if "Bass" in stems else [])
    if not harmonic or HARMONY_FROM == "both":
        jobs = [("mix", mix)] + jobs
    n = int(len(mix) * bp.ANNOTATIONS_FPS / bp.SAMPLE_RATE)
    treble = np.zeros((n, 12), dtype=np.float32)
    bass = np.zeros((n, 12), dtype=np.float32)
    times = bp.frames_to_time(n)

    def fit(a: np.ndarray) -> np.ndarray:
        return a[:n] if len(a) >= n else np.pad(a, ((0, n - len(a)), (0, 0)))

    mix_ref = float(np.percentile(_level_db(mix, n), 95)) if n else None
    for i, (label, y) in enumerate(jobs):
        # Stems are gated against the mix's level: a stem that is mostly bleed stays quiet.
        note = fit(_salience(y, None if label == "mix" else mix_ref))
        if report:
            report((i + 1) / len(jobs))
        if label == "Bass":
            bass += _bass_line(note, 26, 60)
        elif label == "mix":
            treble += _fold(note, 48, 96)
            # With a Bass stem, the mix's lowest note still covers the parts where the bass player rests.
            bass += (0.5 if "Bass" in stems else 1.0) * _bass_line(note)
            # Mix only: the low register of the harmony also lives below C3.
            treble += 0.5 * _fold(note, 40, 47)
        else:
            w = HARMONIC_STEMS[label] * (0.5 if HARMONY_FROM == "both" else 1.0)
            treble += w * _fold(note, 40, 96)
            if "Bass" not in stems and label in ("Piano", "Guitar", "Instrumental"):
                bass += 0.5 * w * _bass_line(note, 28, 52)
    energy = treble.sum(axis=1) + bass.sum(axis=1)
    return PitchContent(times, treble, bass, energy)


def _beat_sync(pc: PitchContent, bounds: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Average features between consecutive `bounds` (seconds)."""
    idx = np.searchsorted(pc.times, bounds)
    T, B, E = [], [], []
    for a, b in zip(idx[:-1], idx[1:]):
        b = max(b, a + 1)
        T.append(pc.treble[a:b].mean(axis=0))
        B.append(pc.bass[a:b].mean(axis=0))
        E.append(pc.energy[a:b].mean())
    return np.array(T), np.array(B), np.array(E)


# ================================================================================================================
# key
# ================================================================================================================

# Temperley / Kostka-Payne profiles (major, minor), tonic first.
_MAJOR = np.array([0.748, 0.060, 0.488, 0.082, 0.670, 0.460, 0.096, 0.715, 0.104, 0.366, 0.057, 0.400])
_MINOR = np.array([0.712, 0.084, 0.474, 0.618, 0.049, 0.460, 0.105, 0.747, 0.404, 0.067, 0.133, 0.330])


def _key_scores(profile: np.ndarray) -> np.ndarray:
    """(24,) correlation of a 12-bin pitch-class profile with every key: 0-11 major C..B, 12-23 minor."""
    p = (profile - profile.mean()) / (profile.std() + 1e-9)
    out = np.zeros(24)
    for t in range(12):
        for m, prof in enumerate((_MAJOR, _MINOR)):
            q = np.roll(prof, t)
            q = (q - q.mean()) / q.std()
            out[m * 12 + t] = float(np.dot(p, q) / 12)
    return out


_MINORISH = ("min", "m7", "dim", "m7b5")


def _chord_fit(chords: list[dict], tonic: int, minor: bool) -> float:
    """How well the chord sequence fits a key: time on diatonic chords, on the tonic chord (most of all on the
    first and last chord) and on the dominant."""
    major_tonic = (tonic + 3) % 12 if minor else tonic
    total = sum(c["end"] - c["start"] for c in chords if c["quality"] != "N") or 1.0
    dia = {0: False, 2: True, 4: True, 5: False, 7: False, 9: True, 11: None}  # degree -> is minor (None: dim)
    fit = tonic_w = dom_w = 0.0
    for c in chords:
        if c["quality"] == "N":
            continue
        d = c["end"] - c["start"]
        deg = (c["root_pc"] - major_tonic) % 12
        is_min = c["quality"] in _MINORISH
        want = dia.get(deg, "x")
        if want == "x":
            pass
        elif want is None:
            fit += d * (c["quality"] in ("dim", "m7b5"))
        elif want == is_min:
            fit += d
        if c["root_pc"] == tonic and is_min == minor:
            tonic_w += d
        if c["root_pc"] == (tonic + 7) % 12 and not is_min:
            dom_w += d
    score = fit / total + 1.0 * tonic_w / total + 0.3 * dom_w / total
    named = [c for c in chords if c["quality"] != "N"]
    for c, bonus in ((named[0] if named else None, 0.1), (named[-1] if named else None, 0.15)):
        if c and c["root_pc"] == tonic and (c["quality"] in _MINORISH) == minor:
            score += bonus
    return score


def _estimate_key(pc: PitchContent, chords: list[dict] | None = None) -> dict:
    profile = pc.treble.sum(axis=0) + 1.5 * pc.bass.sum(axis=0)
    scores = _key_scores(profile)
    if chords:
        # Notes alone confuse a key with its relative (C / Am) and its neighbours (C / G); the chords the song
        # actually dwells on, starts and ends on tell them apart.
        scores = scores + 0.6 * np.array([_chord_fit(chords, i % 12, i >= 12) for i in range(24)])
    order = np.argsort(scores)[::-1]
    best = int(order[0])
    tonic, minor = best % 12, best >= 12
    margin = float(scores[order[0]] - scores[order[1]])
    confidence = float(np.clip(0.45 + margin * 2.0, 0.05, 0.99))
    return {"key": spell(tonic, tonic, minor), "mode": "minor" if minor else "major",
            "confidence": round(confidence, 2), "tonic_pc": tonic}


def analyze_key(path) -> dict:
    """Key of an audio file: {"key": "A", "mode": "minor", "confidence": 0..1}."""
    y = _load_mono(path)
    pc = pitch_content(y)
    rhythm = rhythm_of_signal(y)
    chords = _chords(pc, np.array(rhythm["beats"]), len(y) / SR, key=None)
    k = _estimate_key(pc, chords)
    return {"key": k["key"], "mode": k["mode"], "confidence": k["confidence"]}


# ================================================================================================================
# chords
# ================================================================================================================

# quality -> (intervals, extra cost). Sevenths must explain the audio clearly better than the triad.
QUALITIES: dict[str, tuple[tuple[int, ...], float]] = {
    "maj": ((0, 4, 7), 0.0),
    "min": ((0, 3, 7), 0.0),
    "7": ((0, 4, 7, 10), 0.05),
    "maj7": ((0, 4, 7, 11), 0.05),
    "m7": ((0, 3, 7, 10), 0.05),
    "sus4": ((0, 5, 7), 0.12),
    "dim": ((0, 3, 6), 0.08),
    "m7b5": ((0, 3, 6, 10), 0.08),
}
SUFFIX = {"maj": "", "min": "m", "7": "7", "maj7": "7M", "m7": "m7", "sus4": "sus4", "dim": "°", "m7b5": "m7(b5)"}
SIMPLE = {"maj": "maj", "min": "min", "7": "maj", "maj7": "maj", "m7": "min", "sus4": "maj", "dim": "dim",
          "m7b5": "dim"}


_MAJOR_KEY_NAMES = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
_MINOR_KEY_NAMES = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B"]
_LETTERS = "CDEFGAB"
_LETTER_PC = [0, 2, 4, 5, 7, 9, 11]
# Semitones above the tonic -> scale step (b2 and 2 are both "2nd", #4 is a 4th, b7 a 7th...).
_STEP = [0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6]


def spell(pc: int, key_tonic: int | None, minor: bool = False) -> str:
    """Note name as a musician would write it in that key: in D, the bVI chord is Bb, not A#."""
    pc %= 12
    if key_tonic is None:
        return NOTE_NAMES_SHARP[pc]
    tonic_name = (_MINOR_KEY_NAMES if minor else _MAJOR_KEY_NAMES)[key_tonic % 12]
    if pc == key_tonic % 12:
        return tonic_name
    letter_idx = (_LETTERS.index(tonic_name[0]) + _STEP[(pc - key_tonic) % 12]) % 7
    diff = (pc - _LETTER_PC[letter_idx]) % 12
    acc = {0: "", 1: "#", 11: "b"}.get(diff)
    if acc is None:  # would need a double accidental
        major_tonic = (key_tonic + 3) % 12 if minor else key_tonic
        return (NOTE_NAMES_FLAT if major_tonic in _FLAT_MAJORS else NOTE_NAMES_SHARP)[pc]
    name = _LETTERS[letter_idx] + acc
    return {"Cb": "B", "Fb": "E", "E#": "F", "B#": "C"}.get(name, name)


def _templates() -> tuple[list[tuple[int, str]], np.ndarray, np.ndarray]:
    labels, T, cost = [], [], []
    for q, (iv, c) in QUALITIES.items():
        for r in range(12):
            t = np.zeros(12)
            for k, i in enumerate(iv):
                t[(r + i) % 12] = 1.0 if k < 3 else 0.8
            labels.append((r, q))
            T.append(t / np.linalg.norm(t))
            cost.append(c)
    return labels, np.array(T), np.array(cost)


def _diatonic_bonus(labels: list[tuple[int, str]], tonic: int, minor: bool) -> np.ndarray:
    """Chords that belong to the key (incl. common borrowed ones in worship/pop) get a small prior."""
    major_tonic = (tonic + 3) % 12 if minor else tonic
    dia = {0: ("maj", "maj7"), 2: ("min", "m7", "sus4", "7"), 4: ("min", "m7", "7"), 5: ("maj", "maj7", "min"),
           7: ("maj", "7", "sus4"), 9: ("min", "m7", "7"), 11: ("dim", "m7b5"), 10: ("maj",), 8: ("maj",)}
    out = np.zeros(len(labels))
    for i, (r, q) in enumerate(labels):
        deg = (r - major_tonic) % 12
        if q in dia.get(deg, ()):
            out[i] = 1.0
    return out


def _chords(pc: PitchContent, beats: np.ndarray, duration: float, key: dict | None,
            subdivide: int | None = None) -> list[dict]:
    """Viterbi over beat (or half-beat) segments. Returns segments with root_pc / quality / bass_pc."""
    if len(beats) < 2:
        beats = np.arange(0.0, duration, 0.5)
    if subdivide is None:
        period = float(np.median(np.diff(beats)))
        subdivide = 2 if period > 0.55 else 1  # slow songs change chords on the "and" too
    grid = [beats[0]] if beats[0] > 0.05 else []
    pts = list(beats)
    if subdivide > 1:
        pts = []
        for a, b in zip(beats[:-1], beats[1:]):
            pts += [a + (b - a) * k / subdivide for k in range(subdivide)]
        pts.append(beats[-1])
    bounds = np.array([0.0] + [t for t in pts if t > 0.05] + ([duration] if duration > pts[-1] + 0.05 else []))
    del grid
    T, B, E = _beat_sync(pc, bounds)
    n = len(T)
    labels, temp, cost = _templates()

    tn = T / (np.linalg.norm(T, axis=1, keepdims=True) + 1e-9)
    bn = B / (B.max(axis=1, keepdims=True) + 1e-9)
    match = tn @ temp.T - cost[None, :]  # (n, K)
    roots = np.array([r for r, _ in labels])
    tones = np.zeros((len(labels), 12))
    for i, (r, q) in enumerate(labels):
        for iv in QUALITIES[q][0]:
            tones[i, (r + iv) % 12] = 1
    # A chord whose tones aren't sounding is unlikely, however well the others fit (F#m7(b5) needs its C).
    need = np.zeros((len(labels), 12))
    for i, (r, q) in enumerate(labels):
        for iv in QUALITIES[q][0]:
            need[i, (r + iv) % 12] = 0.3 if iv == 7 else 1.0  # the plain 5th is often left out
    tmax = T / (T.max(axis=1, keepdims=True) + 1e-9)
    missing = np.clip(0.2 - tmax, 0, None) / 0.2  # 1 = absent, 0 = at least 20% of the strongest note
    match = match - 0.12 * (missing @ need.T)
    # ...and a sus chord with a third sounding is just the triad with a passing 4th (common in vocal lines).
    for i, (r, q) in enumerate(labels):
        if q == "sus4":
            match[:, i] -= 0.15 * np.maximum(tmax[:, (r + 3) % 12], tmax[:, (r + 4) % 12])
    bass_root = bn[:, roots]  # (n, K)
    bass_tone = bn @ tones.T / tones.sum(axis=1)[None, :]
    has_bass = (B.sum(axis=1) > 1e-3)[:, None]
    score = match + np.where(has_bass, 0.22 * bass_root + 0.08 * bass_tone - 0.06 * (1 - (bn @ tones.T > 0.3)), 0)
    if key is not None:
        score = score + 0.06 * _diatonic_bonus(labels, key["tonic_pc"], key["mode"] == "minor")[None, :]

    # "No chord" where there is (almost) no pitched sound.
    loud = np.percentile(E[E > 0], 90) if np.any(E > 0) else 1.0
    quiet = E < 0.06 * loud
    K = len(labels)
    n_score = np.where(quiet, 1.0, 0.25)
    S = np.concatenate([score, n_score[:, None]], axis=1)  # state K = N

    # Viterbi: staying is free, changing costs; scale sets how much evidence a change needs.
    scale = 12.0
    change = 2.2
    logE = scale * S
    dp = logE[0].copy()
    back = np.zeros((n, K + 1), dtype=np.int32)
    for t in range(1, n):
        best_prev = int(np.argmax(dp))
        stay = dp
        move = dp[best_prev] - change
        choose_move = move > stay
        back[t] = np.where(choose_move, best_prev, np.arange(K + 1))
        dp = np.where(choose_move, move, stay) + logE[t]
    path = np.zeros(n, dtype=np.int32)
    path[-1] = int(np.argmax(dp))
    for t in range(n - 1, 0, -1):
        path[t - 1] = back[t, path[t]]

    # Segments + bass of each.
    segs: list[dict] = []
    i = 0
    while i < n:
        j = i
        while j + 1 < n and path[j + 1] == path[i]:
            j += 1
        s = path[i]
        seg = {"start": float(bounds[i]), "end": float(bounds[j + 1])}
        if s == K:
            seg.update(root_pc=-1, quality="N", bass_pc=-1)
        else:
            r, q = labels[s]
            bsum = B[i:j + 1].sum(axis=0)
            bass_pc = -1
            if bsum.sum() > 1e-3:
                top = int(np.argmax(bsum))
                share = bsum[top] / (bsum.sum() + 1e-9)
                chord_tones = {(r + iv) % 12 for iv in QUALITIES[q][0]}
                if top != r and top in chord_tones and share > 0.45 and bsum[top] > 1.6 * bsum[r]:
                    bass_pc = top
            seg.update(root_pc=r, quality=q, bass_pc=bass_pc)
        segs.append(seg)
        i = j + 1

    # Merge very short chords (< 1 beat) into their neighbour with the closer harmony (usually passing notes).
    beat_len = float(np.median(np.diff(beats))) if len(beats) > 1 else 0.5
    out: list[dict] = []
    for seg in segs:
        if out and (seg["end"] - seg["start"] < 0.6 * beat_len or
                    (seg["root_pc"], seg["quality"], seg["bass_pc"]) == (out[-1]["root_pc"], out[-1]["quality"],
                                                                         out[-1]["bass_pc"])):
            out[-1]["end"] = seg["end"]
            continue
        out.append(seg)
    # "D7M . . D": the same chord with and without its 7th (the 7th is a passing melody note) is one chord;
    # keep the spelling that lasted longer.
    merged: list[dict] = []
    for seg in out:
        prev = merged[-1] if merged else None
        if (prev and seg["quality"] != "N" and prev["quality"] != "N" and seg["root_pc"] == prev["root_pc"]
                and SIMPLE[seg["quality"]] == SIMPLE[prev["quality"]] and seg["bass_pc"] == prev["bass_pc"]):
            if seg["end"] - seg["start"] > prev["end"] - prev["start"]:
                prev["quality"] = seg["quality"]
            prev["end"] = seg["end"]
            continue
        merged.append(seg)
    return merged


def _label(seg: dict, key: dict | None, simplify: bool) -> dict:
    if seg["quality"] == "N":
        return {"start": round(seg["start"], 3), "end": round(seg["end"], 3), "label": "N", "root": None,
                "quality": "N", "bass": None}
    tonic = key["tonic_pc"] if key else None
    minor = key["mode"] == "minor" if key else False
    q = SIMPLE[seg["quality"]] if simplify else seg["quality"]
    root = spell(seg["root_pc"], tonic, minor)
    bass = spell(seg["bass_pc"], tonic, minor) if seg["bass_pc"] >= 0 else None
    if simplify and bass is not None and (seg["bass_pc"] - seg["root_pc"]) % 12 in (10, 11):
        bass = None  # "C/Bb" makes no sense once the 7th is dropped
    label = root + SUFFIX[q] + (f"/{bass}" if bass else "")
    return {"start": round(seg["start"], 3), "end": round(seg["end"], 3), "label": label, "root": root,
            "quality": q, "bass": bass}


def analyze_song(mix: np.ndarray, stems: dict[str, np.ndarray] | None = None, simplify: bool = False,
                 report=None, rhythm: dict | None = None) -> dict:
    """Everything at once (shares the expensive parts): rhythm, key and chords."""
    def sub(a, b):
        return (lambda f: report(a + (b - a) * f)) if report else None

    if rhythm is None:
        rhythm = rhythm_of_signal(mix)
    if report:
        report(0.35)
    pc = pitch_content(mix, stems, report=sub(0.35, 0.85))
    beats = np.array(rhythm["beats"])
    duration = len(mix) / SR
    rough = _chords(pc, beats, duration, key=None)
    key = _estimate_key(pc, rough)
    segs = _chords(pc, beats, duration, key=key)
    key2 = _estimate_key(pc, segs)  # the cleaner chords settle major/minor better
    if (key2["tonic_pc"], key2["mode"]) != (key["tonic_pc"], key["mode"]):
        key = key2
        segs = _chords(pc, beats, duration, key=key)
    if report:
        report(1.0)
    chords = [_label(s, key, simplify) for s in segs]
    return {
        "rhythm": rhythm,
        "key": {"key": key["key"], "mode": key["mode"], "confidence": key["confidence"]},
        "chords": chords,
        "duration": round(duration, 3),
    }


def analyze_chords(path, stems: dict[str, str | Path] | None = None, simplify: bool = False) -> dict:
    """Chords of an audio file (optionally helped by its separated stems {label: path})."""
    loaded = {k: _load_mono(v) for k, v in (stems or {}).items() if k != "Drums"}
    return analyze_song(_load_mono(path), loaded, simplify=simplify)


# ================================================================================================================
# outputs
# ================================================================================================================

MODE_NAMES = {"major": "major", "minor": "minor"}  # translated by t() when displayed


def key_text(key: dict) -> str:
    return f"{key['key']}{'m' if key['mode'] == 'minor' else ''} ({key['key']} {t(MODE_NAMES[key['mode']])})"


def _fmt_time(t: float) -> str:
    return f"{int(t // 60)}:{int(t % 60):02d}"


def chord_sheet(title: str, result: dict, bars_per_line: int = 4) -> str:
    """Bar-by-bar chord chart ("| C . G/B . | Am7 . . . |"), one line per `bars_per_line` bars."""
    rhythm, key, chords = result["rhythm"], result["key"], result["chords"]
    ts = rhythm["time_signature"]
    lines = [title, t("Key: {key}  ·  {bpm:g} BPM  ·  {num}/{den}", key=key_text(key), bpm=rhythm["bpm"], num=ts[0],
                      den=ts[1]), ""]
    beats = list(rhythm["beats"])
    downs = list(rhythm["downbeats"])
    if len(downs) < 2 or len(beats) < 2:
        for c in chords:
            if c["label"] != "N":
                lines.append(f"[{_fmt_time(c['start'])}]  {c['label']}")
        return "\n".join(lines) + "\n"

    def chord_at(t: float) -> str:
        for c in chords:
            if c["start"] <= t + 0.05 < c["end"]:
                return c["label"]
        return "N"

    # Bars: from each downbeat to the next (pickup before the first downbeat is its own short bar).
    bar_starts = ([beats[0]] if beats[0] < downs[0] - 0.1 else []) + downs
    bars = []
    for i, a in enumerate(bar_starts):
        b = bar_starts[i + 1] if i + 1 < len(bar_starts) else (beats[-1] + 1e-3)
        bar_beats = [t for t in beats if a - 0.02 <= t < b - 0.02] or [a]
        cells, prev = [], None
        for bt in bar_beats:
            lab = chord_at(bt)
            cells.append(lab if lab != prev else ".")
            prev = lab
        bars.append((a, cells))
    # A chord carried over from the previous bar is written again at the bar start, like in a real chart.
    for k in range(1, len(bars)):
        if bars[k][1] and bars[k][1][0] == ".":
            bars[k][1][0] = chord_at(bars[k][0])
    if bars and bars[0][1] and bars[0][1][0] == ".":
        bars[0][1][0] = chord_at(bars[0][0])

    width = max((len(c) for _, cells in bars for c in cells), default=1)
    for i in range(0, len(bars), bars_per_line):
        row = bars[i:i + bars_per_line]
        body = " | ".join(" ".join(c.replace("N", "-").ljust(width) for c in cells) for _, cells in row)
        lines.append(f"[{_fmt_time(row[0][0])}]  | {body} |")
    return "\n".join(lines) + "\n"


def write_chord_midi(path: Path, result: dict, name: str) -> None:
    """Chord track: block chords (root in octave 3, chord tones above) at the song's tempo, chord names as
    marker/text events so DAWs that show them display the chart."""
    import mido

    bpm = float(result["rhythm"]["bpm"]) or 120.0
    num, den = result["rhythm"]["time_signature"]
    tpb = 960
    mid = mido.MidiFile(ticks_per_beat=tpb)
    track = mido.MidiTrack()
    mid.tracks.append(track)
    track.append(mido.MetaMessage("track_name", name=name, time=0))
    track.append(mido.MetaMessage("set_tempo", tempo=mido.bpm2tempo(bpm), time=0))
    track.append(mido.MetaMessage("time_signature", numerator=num, denominator=den, time=0))
    track.append(mido.Message("program_change", channel=0, program=0, time=0))

    def tick(t: float) -> int:
        return int(round(max(t, 0.0) * bpm / 60.0 * tpb))

    names = {n: i for i, n in enumerate(NOTE_NAMES_SHARP)} | {n: i for i, n in enumerate(NOTE_NAMES_FLAT)}
    events = []
    for c in result["chords"]:
        if c["quality"] == "N" or c["root"] is None:
            continue
        on, off = tick(c["start"]), max(tick(c["end"]), tick(c["start"]) + 1)
        root = names[c["root"]]
        bass = names[c["bass"]] if c["bass"] else root
        pitches = {36 + bass + (12 if bass < 4 else 0)}  # bass note between E2 and D#3
        for iv in QUALITIES[c["quality"]][0]:
            p = 48 + (root + iv) % 12 + (12 if (root + iv) % 12 < 7 else 0)  # voicing G3..F#4
            pitches.add(p)
        ascii_label = c["label"].replace("°", "dim")
        events.append((on, 1, mido.MetaMessage("marker", text=ascii_label)))
        for p in sorted(pitches):
            events.append((on, 2, mido.Message("note_on", channel=0, note=p, velocity=80)))
            events.append((off, 0, mido.Message("note_off", channel=0, note=p, velocity=0)))
    events.sort(key=lambda e: (e[0], e[1]))
    last = 0
    for t, _, msg in events:
        track.append(msg.copy(time=t - last))
        last = t
    track.append(mido.MetaMessage("end_of_track", time=0))
    mid.save(str(path))


# ================================================================================================================
# tasks
# ================================================================================================================

def _prepare(ctx: JobContext) -> tuple[Path, Path, str, dict[str, Path], np.ndarray]:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    from .tasks import output_folder

    out_dir = output_folder(job, src)
    stems = find_stems(src, job.options.get("stems"))
    base, label = stem_label(src)
    ctx.stage(t("Loading audio"), 0.0, 0.08)
    if label is not None and stems:
        # Input is one of our stems: the song is the sum of its stems (drum pieces are already in Drums).
        mix = _mix_of([p for k, p in stems.items() if k != "Instrumental" or "Vocals" not in stems])
    else:
        mix = _load_mono(src)
    return src, out_dir, audio_utils.safe_name(base), stems, mix


def _fetch_beat_model(ctx: JobContext, start: float, end: float) -> None:
    """First analysis on this machine: download the beat model as its own visible step (falls back to librosa
    if it can't)."""
    if beat_this_needs_download():
        ctx.stage(t("Downloading the beat model (~80 MB, first time only)"), start, end)
        if not download_beat_this(ctx.report):
            log.warning("Continuing with the librosa beat detector")


def _write_json(path: Path, data: dict) -> None:
    path.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")


def analyze_task(ctx: JobContext) -> None:
    """Job "analyze": BPM, beat grid, time signature and key -> "<song> - Analise.json"."""
    src, out_dir, base, stems, mix = _prepare(ctx)
    _fetch_beat_model(ctx, 0.08, 0.3)
    ctx.stage(t("Detecting beats and time signature"), 0.3, 0.6)
    rhythm = rhythm_of_signal(mix)
    ctx.stage(t("Detecting the key"), 0.6, 1.0)
    loaded = {k: _load_mono(p) for k, p in stems.items() if k in HARMONIC_STEMS or k == "Bass"}
    pc = pitch_content(mix, loaded, report=ctx.report)
    rough = _chords(pc, np.array(rhythm["beats"]), len(mix) / SR, key=None)
    k = _estimate_key(pc, rough)
    data = {"version": 1, "source": str(src), "duration": round(len(mix) / SR, 3), **rhythm,
            "key": k["key"], "mode": k["mode"], "confidence": k["confidence"]}
    out = audio_utils.unique_path(out_dir / f"{base} - Analise.json")
    _write_json(out, data)
    ts = rhythm["time_signature"]
    summary = f"{rhythm['bpm']:g} BPM · {key_text(k)} · {ts[0]}/{ts[1]}"
    ctx.add_output("analysis", summary, str(out))
    ctx.note = summary


def chords_task(ctx: JobContext) -> None:
    """Job "chords": everything "analyze" does plus the chords -> JSON, chord chart (.txt) and chord MIDI."""
    src, out_dir, base, stems, mix = _prepare(ctx)
    simplify = bool(ctx.job.options.get("simplify", False))
    _fetch_beat_model(ctx, 0.08, 0.25)
    ctx.stage(t("Detecting beats and time signature"), 0.25, 0.4)
    rhythm = rhythm_of_signal(mix)
    ctx.stage(t("Listening to the harmony"), 0.4, 0.95)
    loaded = {k: _load_mono(p) for k, p in stems.items() if k in HARMONIC_STEMS or k == "Bass"}
    result = analyze_song(mix, loaded, simplify=simplify, report=ctx.report, rhythm=rhythm)
    ctx.stage(t("Writing"), 0.95, 1.0)
    k = result["key"]
    ts = rhythm["time_signature"]
    summary = f"{rhythm['bpm']:g} BPM · {k['key']}{'m' if k['mode'] == 'minor' else ''} · {ts[0]}/{ts[1]}"

    analysis = {"version": 1, "source": str(src), "duration": result["duration"], **rhythm, **k}
    a_path = audio_utils.unique_path(out_dir / f"{base} - Analise.json")
    _write_json(a_path, analysis)
    ctx.add_output("analysis", summary, str(a_path))

    c_path = audio_utils.unique_path(out_dir / f"{base} - Acordes.json")
    _write_json(c_path, {"version": 1, "source": str(src), "simplified": simplify, "key": k,
                         "bpm": rhythm["bpm"], "time_signature": ts, "chords": result["chords"]})
    n = sum(1 for c in result["chords"] if c["label"] != "N")
    ctx.add_output("chords", t("Chords ({n})", n=n), str(c_path))

    t_path = audio_utils.unique_path(out_dir / f"{base} - Acordes.txt")
    t_path.write_text(chord_sheet(base, result), encoding="utf-8")
    ctx.add_output("text", t("Chord chart (.txt)"), str(t_path))

    m_path = audio_utils.unique_path(out_dir / f"{base} - Acordes.mid")
    write_chord_midi(m_path, result, f"{base} Chords")
    ctx.add_output("midi", t("Chords"), str(m_path))
    ctx.note = summary
