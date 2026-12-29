"""Drum track -> MIDI.

Pipeline: (optional) pull the drums out of a full mix -> split the kit into pieces with the
MDX23C DrumSep model -> onset detection + velocity per piece -> one General MIDI drum file.
Splitting first means each detector only has to find hits of one instrument, which is far more
reliable than classifying hits in the full kit.
"""

import logging
import shutil
from dataclasses import dataclass
from pathlib import Path

import librosa
import mido
import numpy as np
import soundfile as sf

from . import audio_utils, progress
from .config import MODEL_SAMPLE_RATE, WORK_DIR
from .i18n import t
from .jobs import JobContext
from .separation import MODEL_4STEM, MODEL_DRUMSEP, pool

log = logging.getLogger("sonidus.drums")

SR = MODEL_SAMPLE_RATE
HOP = 128  # ~2.9 ms analysis resolution

# General MIDI drum map (channel 10) — also what Ableton's Drum Racks expect.
NOTE_KICK, NOTE_SNARE = 36, 38
NOTE_HH_CLOSED, NOTE_HH_OPEN = 42, 46
NOTE_RIDE, NOTE_CRASH = 51, 49
TOM_NOTES = {1: [48], 2: [48, 43], 3: [48, 45, 43]}  # high -> floor


@dataclass
class PieceSettings:
    min_gap: float  # seconds between two hits of the same piece
    label: str


PIECES: dict[str, PieceSettings] = {
    "kick": PieceSettings(0.07, "Kick"),
    "snare": PieceSettings(0.05, "Snare"),
    "toms": PieceSettings(0.06, "Toms"),
    "hh": PieceSettings(0.035, "Hi-Hat"),
    "ride": PieceSettings(0.06, "Ride"),
    "crash": PieceSettings(0.10, "Crash"),
}


@dataclass
class Hit:
    time: float
    peak: float  # linear peak amplitude right after the onset
    note: int = 0
    velocity: int = 0


def _lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def _db(x: float | np.ndarray) -> float | np.ndarray:
    return 20.0 * np.log10(np.maximum(x, 1e-9))


def detect_hits(y: np.ndarray, settings: PieceSettings, sensitivity: float) -> list[Hit]:
    """Finds hit onsets in an isolated drum piece. `sensitivity` 0..1 trades missed hits for false ones."""
    if np.max(np.abs(y)) < 10 ** (-60 / 20):
        return []

    env = librosa.onset.onset_strength(y=y, sr=SR, hop_length=HOP, lag=1, max_size=3)
    positive = env[env > 0]
    if positive.size == 0:
        return []
    env = env / (np.percentile(positive, 99.5) + 1e-9)

    frames = librosa.util.peak_pick(
        env,
        pre_max=3, post_max=3,
        pre_avg=int(0.1 * SR / HOP), post_avg=int(0.02 * SR / HOP),
        delta=_lerp(0.30, 0.05, sensitivity),
        wait=max(1, int(settings.min_gap * SR / HOP)),
    )

    # A 1 ms running max of |y| gives a tight amplitude envelope for refining onset times.
    absy = np.abs(y)
    k = max(1, int(0.001 * SR))
    pad = np.pad(absy, (0, (-len(absy)) % k))
    coarse = pad.reshape(-1, k).max(axis=1)

    # A real attack rises clearly above what was already sounding; flux peaks inside a ringing
    # cymbal or a tom's decay don't.
    min_rise = 10 ** (_lerp(4.0, 1.5, sensitivity) / 20)

    hits: list[Hit] = []
    for f in frames:
        center = f * HOP
        lo = max(0, center - int(0.02 * SR))
        hi = min(len(y), center + int(0.04 * SR))
        if hi <= lo:
            continue
        peak = float(absy[lo:hi].max())
        # Level just before the attack window (fast 16th-note fills on one drum are ~75 ms apart).
        before = absy[max(0, lo - int(0.03 * SR)): max(0, lo - int(0.005 * SR))]
        if before.size and peak < min_rise * float(np.percentile(before, 90)):
            continue
        # Onset = first moment the envelope reaches 25% of the hit's peak (attack start, not flux peak).
        c_lo, c_hi = lo // k, max(lo // k + 1, hi // k)
        seg = coarse[c_lo:c_hi]
        idx = np.nonzero(seg >= 0.25 * peak)[0]
        onset_sample = (c_lo + (idx[0] if idx.size else 0)) * k
        hits.append(Hit(time=onset_sample / SR, peak=peak))
    return hits


def _level_db(y: np.ndarray, t: float) -> float:
    """Peak level of a stem in the attack window of a hit at time t."""
    s = int(t * SR)
    seg = y[max(0, s - int(0.005 * SR)): s + int(0.035 * SR)]
    return float(_db(np.abs(seg).max())) if seg.size else -180.0


def _robust_ref(levels: np.ndarray) -> float:
    """Typical level of a confident hit: median of the loudest 10% (at least 3) — not fooled by a few outliers."""
    top = np.sort(levels)[::-1][: max(3, len(levels) // 10)]
    return float(np.median(top))


def gate_hits(piece_hits: dict[str, list[Hit]], audio: dict[str, np.ndarray], sensitivity: float) -> dict[str, list[Hit]]:
    """Removes bleed and model confusions, then assigns velocities.

    DrumSep leaves some of every piece in the other stems — usually 30-45 dB down, but cymbals can
    leak into each other at only a few dB and the amount depends on the kit. So the leakage is
    learned per song: for every pair (A -> B) we measure how loud B's stem is at A's confident hits.
    A hit of B that coincides with a hit of A is only kept if B is clearly above that learned leakage.
    Then two floors remove whatever is far below the kit's and the piece's own confident hits.
    """
    margin = _lerp(9.0, 3.0, sensitivity)
    kit_floor = _lerp(36.0, 54.0, sensitivity)
    own_floor = _lerp(22.0, 40.0, sensitivity)
    coincide = 0.02
    pieces = [p for p in piece_hits if piece_hits[p]]

    # levels[p][q][i]: level of stem q at the i-th hit of piece p.
    levels = {p: {q: np.array([_level_db(audio[q], h.time) for h in piece_hits[p]]) for q in audio} for p in pieces}
    times = {p: np.array([h.time for h in piece_hits[p]]) for p in pieces}

    # Learned leakage A -> B (dB of B relative to A when only A plays). A low percentile, because B
    # sometimes genuinely plays together with A (hats on the kick), which only raises the difference.
    leak: dict[tuple[str, str], float] = {}
    for a in pieces:
        own = levels[a][a]
        confident = own >= _robust_ref(own) - 12.0
        for b in audio:
            if b == a:
                continue
            diffs = (levels[a][b] - own)[confident]
            leak[(a, b)] = float(np.percentile(diffs, 15)) if diffs.size >= 8 else -30.0

    keep_mask = {}
    for b in pieces:
        keep = np.ones(len(piece_hits[b]), dtype=bool)
        own_b = levels[b][b]
        for a in pieces:
            if a == b:
                continue
            for i, t in enumerate(times[b]):
                j = np.searchsorted(times[a], t)
                near = [k for k in (j - 1, j) if 0 <= k < len(times[a]) and abs(times[a][k] - t) <= coincide]
                if not near:
                    continue
                level_a = _level_db(audio[a], t)
                if own_b[i] - level_a < leak[(a, b)] + margin:
                    keep[i] = False
        keep_mask[b] = keep

    kept_levels = {p: levels[p][p][keep_mask[p]] for p in pieces}
    all_levels = np.concatenate([lv for lv in kept_levels.values() if lv.size]) if any(lv.size for lv in kept_levels.values()) else np.array([])
    result: dict[str, list[Hit]] = {p: [] for p in piece_hits}
    if all_levels.size == 0:
        return result
    kit_ref = float(np.percentile(all_levels, 95))

    dyn_range = 30.0
    for p in pieces:
        hits = [h for h, k in zip(piece_hits[p], keep_mask[p]) if k]
        lv = kept_levels[p]
        sel = lv >= kit_ref - kit_floor
        hits, lv = [h for h, k in zip(hits, sel) if k], lv[sel]
        if not hits:
            continue
        ref = _robust_ref(lv)
        sel = lv >= ref - own_floor
        hits, lv = [h for h, k in zip(hits, sel) if k], lv[sel]
        for h, l in zip(hits, lv):
            rel = float(np.clip((l - ref + dyn_range) / (dyn_range + 3.0), 0.0, 1.0))
            h.velocity = int(round(_lerp(12, 127, rel)))
        result[p] = hits
    return result


def classify_hihat(y: np.ndarray, hits: list[Hit], open_threshold_db: float = -14.0) -> None:
    """Open hats ring on; closed hats die within a few tens of ms."""
    for i, h in enumerate(hits):
        nxt = hits[i + 1].time if i + 1 < len(hits) else h.time + 10
        h.note = NOTE_HH_CLOSED
        if nxt - h.time < 0.15:
            continue
        s = int(h.time * SR)
        attack = y[s: s + int(0.03 * SR)]
        tail = y[s + int(0.08 * SR): s + int(0.14 * SR)]
        if attack.size == 0 or tail.size == 0:
            continue
        ratio = _db(np.sqrt(np.mean(tail ** 2))) - _db(np.sqrt(np.mean(attack ** 2)))
        if ratio > open_threshold_db:
            h.note = NOTE_HH_OPEN


def classify_toms(y: np.ndarray, hits: list[Hit]) -> None:
    """Groups tom hits by pitch (up to 3 drums) and maps them high -> floor."""
    if not hits:
        return
    pitches = []
    n_fft = 8192
    freqs = np.fft.rfftfreq(n_fft, 1 / SR)
    band = (freqs >= 50) & (freqs <= 500)
    for h in hits:
        s = int((h.time + 0.01) * SR)
        seg = y[s: s + int(0.12 * SR)]
        if seg.size < 256:
            pitches.append(np.nan)
            continue
        spec = np.abs(np.fft.rfft(seg * np.hanning(seg.size), n=n_fft))
        pitches.append(np.log2(freqs[band][np.argmax(spec[band])]))
    p = np.array(pitches)
    valid = ~np.isnan(p)
    if not valid.any():
        for h in hits:
            h.note = TOM_NOTES[1][0]
        return
    p[~valid] = np.median(p[valid])

    # 1-D k-means, then merge clusters closer than ~2 semitones.
    k = int(min(3, len(np.unique(np.round(p, 2)))))
    centers = np.quantile(p, np.linspace(0.1, 0.9, k)) if k > 1 else np.array([np.median(p)])
    for _ in range(20):
        labels = np.argmin(np.abs(p[:, None] - centers[None, :]), axis=1)
        centers = np.array([p[labels == c].mean() if np.any(labels == c) else centers[c] for c in range(len(centers))])
    centers = np.sort(centers)[::-1]
    merged = [centers[0]]
    for c in centers[1:]:
        if merged[-1] - c > 2 / 12:
            merged.append(c)
    centers = np.array(merged)
    notes = TOM_NOTES[len(centers)]
    labels = np.argmin(np.abs(p[:, None] - centers[None, :]), axis=1)
    for h, lab in zip(hits, labels):
        h.note = notes[lab]


def write_midi(path: Path, notes: list[tuple[float, int, int]], bpm: float, name: str) -> None:
    tpb = 960
    mid = mido.MidiFile(ticks_per_beat=tpb)
    track = mido.MidiTrack()
    mid.tracks.append(track)
    track.append(mido.MetaMessage("track_name", name=name, time=0))
    track.append(mido.MetaMessage("set_tempo", tempo=mido.bpm2tempo(bpm), time=0))
    track.append(mido.MetaMessage("time_signature", numerator=4, denominator=4, time=0))

    note_len = tpb // 8  # 1/32 note: drum samples ignore note length anyway
    events = []
    for t, note, vel in notes:
        on = int(round(t * bpm / 60.0 * tpb))
        events.append((on, 1, note, vel))
        events.append((on + note_len, 0, note, 0))
    events.sort(key=lambda e: (e[0], e[1]))  # note-offs before note-ons on the same tick

    last = 0
    for tick, is_on, note, vel in events:
        msg = "note_on" if is_on else "note_off"
        track.append(mido.Message(msg, channel=9, note=note, velocity=vel, time=tick - last))
        last = tick
    track.append(mido.MetaMessage("end_of_track", time=0))
    mid.save(str(path))


def drums_to_midi(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    opts = job.options
    # The UI's 0..1 maps onto the useful part of the internal range: on the ground-truth benchmark
    # (tests/drum_tune.py) F1 peaks around 0.0-0.3 internally and degrades above that.
    sensitivity = 0.4 * float(np.clip(opts.get("sensitivity", 0.5), 0.0, 1.0))
    is_full_mix = opts.get("source", "drums") == "mix"
    export_pieces = bool(opts.get("export_pieces", True))
    bpm = float(opts.get("bpm") or 0)

    from .tasks import output_folder

    out_dir = output_folder(job, src)
    work = WORK_DIR / job.id
    work.mkdir(parents=True, exist_ok=True)
    base = audio_utils.safe_name(src.stem)
    base = base[: -len(" - Drums")] if base.endswith(" - Drums") else base  # input is often our own drum stem
    src_sr, src_frames = audio_utils.info(src)

    try:
        ctx.stage(t("Preparing audio"), 0.0, 0.03)
        data, _ = audio_utils.load(src, sr=SR)
        if data.shape[0] == 1:
            data = data.repeat(2, axis=0)
        inp = work / "input.wav"
        sf.write(str(inp), data.T, SR, subtype="FLOAT")

        drums_path = inp
        sep_start = 0.03
        if is_full_mix:
            ctx.stage(t("Isolating the drums from the song"), 0.03, 0.35)
            with progress.capture(ctx.report):
                stems = pool.run(MODEL_4STEM, inp, work)
            drums_path = stems["drums"]
            sep_start = 0.35

        ctx.stage(t("Separating the drum pieces (DrumSep)"), sep_start, 0.85)
        with progress.capture(ctx.report):
            pieces = pool.run(MODEL_DRUMSEP, drums_path, work)

        ctx.stage(t("Detecting hits"), 0.85, 0.95)
        piece_audio: dict[str, np.ndarray] = {}
        piece_hits: dict[str, list[Hit]] = {}
        for i, (piece, settings) in enumerate(PIECES.items()):
            path = pieces.get(piece)
            if path is None:
                log.warning("DrumSep did not produce the %s piece", piece)
                continue
            y, _ = audio_utils.load(path, sr=SR, mono=True)
            piece_audio[piece] = y[0]
            piece_hits[piece] = detect_hits(y[0], settings, sensitivity)
            ctx.report((i + 1) / len(PIECES) * 0.5)

        piece_hits = gate_hits(piece_hits, piece_audio, sensitivity)

        notes: list[tuple[float, int, int]] = []
        counts = {}
        for piece, hits in piece_hits.items():
            y = piece_audio[piece]
            if piece == "hh":
                classify_hihat(y, hits)
            elif piece == "toms":
                classify_toms(y, hits)
            else:
                fixed = {"kick": NOTE_KICK, "snare": NOTE_SNARE, "ride": NOTE_RIDE, "crash": NOTE_CRASH}[piece]
                for h in hits:
                    h.note = fixed
            counts[piece] = len(hits)
            notes.extend((h.time, h.note, h.velocity) for h in hits)
        notes.sort()
        log.info("Hits per piece: %s", counts)

        if bpm <= 0:
            drum_mono, _ = audio_utils.load(drums_path, sr=SR, mono=True)
            tempo, _ = librosa.beat.beat_track(y=drum_mono[0], sr=SR)
            bpm = float(np.atleast_1d(tempo)[0]) or 120.0

        ctx.stage(t("Writing MIDI"), 0.95, 1.0)
        midi_path = audio_utils.unique_path(out_dir / f"{base} - Drums.mid")
        write_midi(midi_path, notes, bpm, f"{base} Drums")
        ctx.add_output("midi", t("Drums MIDI ({n} notes, {bpm:.1f} BPM)", n=len(notes), bpm=bpm), str(midi_path))

        if is_full_mix:
            final = audio_utils.unique_path(out_dir / f"{base} - Drums.wav")
            audio_utils.conform(drums_path, src_sr, src_frames, subtype="FLOAT")
            shutil.move(str(drums_path), final)
            ctx.add_output("audio", "Drums", str(final))
        if export_pieces:
            for piece, settings in PIECES.items():
                path = pieces.get(piece)
                if path is None or not path.exists():
                    continue
                final = audio_utils.unique_path(out_dir / f"{base} - {settings.label}.wav")
                audio_utils.conform(path, src_sr, src_frames, subtype="FLOAT")
                shutil.move(str(path), final)
                ctx.add_output("audio", settings.label, str(final))
    finally:
        shutil.rmtree(work, ignore_errors=True)
