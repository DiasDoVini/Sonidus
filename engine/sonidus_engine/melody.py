"""Monophonic melody (lead / backing vocals) -> notes.

A voice glides, scoops into notes and sings with vibrato, so a note transcriber that looks for piano-like attacks
either misses it or chops it into a staircase. Here the pitch is tracked frame by frame instead:

  1. f0 with pYIN (librosa, ISC license — nothing to download). A frame counts as sung where pYIN is confident or
     where Basic Pitch (already used for the other instruments) hears a note at that pitch — pYIN alone drops
     breathy or harmonised singing and the fast part of glides — and only where the stem actually has sound
     (separation leaves faint residue between phrases);
  2. the song's tuning offset is estimated and removed, so a record that sits 30 cents flat still rounds right;
  3. each phrase is smoothed over about one vibrato cycle and cut into notes with hysteresis: the note only
     changes when the smoothed pitch settles more than ~0.6 semitone away from it, so vibrato stays one note;
     a repeated syllable on the same pitch is cut at its attack (an onset or a dip in level);
  4. pieces that aren't notes — shorter than the minimum, or a short slide that never settles — go to the note they
     lead to (a scoop, a glide between two notes), or to the previous one at the end of a phrase (a fall-off);
     every note takes the median pitch of its middle frames, rounded to the semitone.
Timing is not snapped to a grid: the notes keep the singer's phrasing, at the project tempo like the other tools.
"""

from __future__ import annotations

import logging

import librosa
import numpy as np
import scipy.signal
from scipy.ndimage import median_filter, uniform_filter1d

log = logging.getLogger("sonidus.melody")

SR = 22050
HOP = 256                 # ~11.6 ms, the same frame rate as Basic Pitch
FMIN = 65.4               # C2: low male voice
FMAX = 1046.5             # C6: high soprano
VIBRATO_WINDOW = 0.17     # s, about one cycle of a 5-7 Hz vibrato: averaging over it leaves the note's centre
CHANGE_THRESHOLD = 0.6    # semitones the smoothed pitch has to move before it's another note
SETTLE_TIME = 0.04        # s it has to stay there
VOICED_PROB = (0.45, 0.15)  # pYIN voiced probability needed, from conservative to sensitive
LOUD_RANGE = (28.0, 42.0)   # dB below the stem's loud parts that still counts as singing
SUPPORT = (0.65, 0.35)      # Basic Pitch note activation that confirms a frame pYIN wasn't sure about
REATTACK_DB = (6.0, 3.0)    # level jump that makes an onset a new syllable
DIP_DB = (9.0, 5.0)         # a dip this deep inside a phrase is a new syllable even without a sharp onset
# A piece that never settles on a pitch and is shorter than this is a glide, not a note. Longer than ~150 ms it is
# often a real passing note or ornament the singer bends (on real stems 250 ms swallowed too many of them).
MAX_GLIDE = 0.15
GLIDE_TO_NEXT = True        # a glide between two notes starts the next one (False: split between them)


def _lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def track_f0(mono: np.ndarray, sr: int, report=None) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Returns (times, pitch in MIDI semitones, voiced probability) at HOP / SR. Unvoiced frames keep pYIN's best
    guess of the pitch (a low probability says they're unvoiced), so another model can still confirm them."""
    y = librosa.resample(mono.astype(np.float32), orig_sr=sr, target_sr=SR) if sr != SR else mono.astype(np.float32)
    # pYIN in one go needs a lot of memory on a whole song; blocks of ~30 s (with overlap) keep it flat.
    block = SR * 30 // HOP * HOP
    pad = 64 * HOP
    f0_parts, prob_parts = [], []
    n_frames = 1 + len(y) // HOP
    starts = list(range(0, len(y), block))
    for i, s in enumerate(starts):
        a = max(0, s - pad)
        seg = y[a: s + block + pad]
        f0, _, prob = librosa.pyin(seg, fmin=FMIN, fmax=FMAX, sr=SR, frame_length=2048, hop_length=HOP,
                                   center=True, switch_prob=0.02, no_trough_prob=0.01, fill_na=None)
        first = (s - a) // HOP
        count = min(block // HOP, n_frames - s // HOP)
        f0_parts.append(f0[first: first + count])
        prob_parts.append(prob[first: first + count])
        if report:
            report((i + 1) / len(starts))
    f0 = np.concatenate(f0_parts)[:n_frames]
    prob = np.concatenate(prob_parts)[:n_frames]
    with np.errstate(invalid="ignore", divide="ignore"):
        pitch = librosa.hz_to_midi(f0)
    times = np.arange(len(pitch)) * HOP / SR
    return times, pitch, np.nan_to_num(prob)


def tuning_offset(pitch: np.ndarray) -> float:
    """Where the song's notes sit relative to A440, in semitones (-0.5..0.5): circular mean of the deviations."""
    p = pitch[np.isfinite(pitch)]
    if p.size < 50:
        return 0.0
    angle = 2 * np.pi * (p - np.round(p))
    return float(np.angle(np.mean(np.exp(1j * angle))) / (2 * np.pi))


def note_support(note_activation: np.ndarray, pitch: np.ndarray) -> np.ndarray:
    """Per frame: how strongly Basic Pitch hears a note at the tracked pitch (+-1 semitone). Its frame rate is the
    same as ours. pYIN's voicing gives up on breathy, harmonised or bleed-covered singing that Basic Pitch still
    hears; Basic Pitch alone, though, chops vibrato into neighbouring notes. Together: pYIN's pitch, voiced where
    either one is sure."""
    n = min(len(pitch), note_activation.shape[0])
    out = np.zeros(len(pitch))
    b = np.clip(np.round(np.nan_to_num(pitch[:n], nan=0.0)).astype(int) - 21, 1, note_activation.shape[1] - 2)
    idx = np.arange(n)
    out[:n] = np.max([note_activation[idx, b - 1], note_activation[idx, b], note_activation[idx, b + 1]], axis=0)
    return out


def _segments(mask: np.ndarray) -> list[tuple[int, int]]:
    """[start, end) runs of True."""
    d = np.diff(np.concatenate([[0], mask.astype(np.int8), [0]]))
    return list(zip(np.where(d == 1)[0], np.where(d == -1)[0]))


def _reattacks(y: np.ndarray, rms_db: np.ndarray, sensitivity: float) -> set[int]:
    """Frames where the voice starts a new syllable (a repeated note is two notes, not one long one): an onset with
    a jump in level, or a dip in level between two louder stretches (a consonant, a breath)."""
    env = librosa.onset.onset_strength(y=y, sr=SR, hop_length=HOP)
    onsets = librosa.onset.onset_detect(onset_envelope=env, sr=SR, hop_length=HOP, units="frames",
                                        delta=_lerp(0.12, 0.05, sensitivity))
    w = max(1, int(0.06 * SR / HOP))
    keep = set()
    for f in onsets:
        before = rms_db[max(0, f - w): f + 1]
        after = rms_db[f: f + w + 1]
        if before.size and after.size and after.max() - before.min() >= _lerp(*REATTACK_DB, sensitivity):
            keep.add(int(f))

    smooth = uniform_filter1d(rms_db, size=3, mode="nearest")
    w_before, w_after = int(0.15 * SR / HOP), int(0.1 * SR / HOP)
    depth = _lerp(*DIP_DB, sensitivity)
    for m in scipy.signal.argrelmin(smooth, order=2)[0]:
        left = smooth[max(0, m - w_before): m]
        right = smooth[m + 1: m + 1 + w_after]
        if left.size and right.size and min(left.max(), right.max()) - smooth[m] >= depth:
            keep.add(int(m))
    return keep


def pitch_to_notes(times: np.ndarray, pitch: np.ndarray, prob: np.ndarray, mono: np.ndarray, sr: int,
                   sensitivity: float, min_note_len: float, support: np.ndarray | None = None
                   ) -> list[tuple[float, float, int]]:
    """Frame-level pitch -> (start, end, midi) notes. See the module docstring for the steps."""
    dt = HOP / SR
    n = len(pitch)

    # Where the stem is really playing (relative to its loud parts): kills notes "sung" by separation residue.
    y = librosa.resample(mono.astype(np.float32), orig_sr=sr, target_sr=SR) if sr != SR else mono
    # A short window (23 ms): the dip of a consonant between two syllables must show.
    rms_db = librosa.amplitude_to_db(librosa.feature.rms(y=y, frame_length=2 * HOP, hop_length=HOP)[0] + 1e-9)
    rms_db = np.pad(rms_db, (0, max(0, n - len(rms_db))), constant_values=-200.0)[:n]
    loud = rms_db >= max(float(np.percentile(rms_db, 95)) - _lerp(*LOUD_RANGE, sensitivity), -60.0)

    voiced = prob >= _lerp(*VOICED_PROB, sensitivity)
    if support is not None:
        voiced |= support[:n] >= _lerp(*SUPPORT, sensitivity)
    voiced &= np.isfinite(pitch) & loud

    # Close tiny unvoiced holes inside a phrase (a frame or two of lost tracking), interpolating the pitch.
    # (Bridging longer holes where the level holds up, to keep fast legato glides in one phrase, cost pitch accuracy
    # on real stems: those holes are mostly sibilants and breaths, not glides.)
    p = pitch.copy()
    gap = int(round(0.035 / dt))
    for a, b in _segments(~voiced):
        if 0 < a and b < n and b - a <= gap:
            voiced[a:b] = True
            p[a:b] = np.linspace(p[a - 1], p[b], b - a + 2)[1:-1]

    offset = tuning_offset(p[voiced])
    if abs(offset) > 0.05:
        log.info("Afinação da gravação: %+.0f cents", offset * 100)
    p = p - offset

    attacks = _reattacks(y, rms_db, sensitivity)
    min_frames = max(2, int(round(min_note_len / dt)))
    settle = max(1, int(round(SETTLE_TIME / dt)))
    vib = max(3, int(round(VIBRATO_WINDOW / dt)) | 1)

    notes: list[tuple[float, float, int]] = []
    for a, b in _segments(voiced):
        if b - a < min_frames:
            continue
        seg = p[a:b].copy()
        # Octave slips of the tracker last a few frames: a short median removes them before anything else.
        seg = median_filter(seg, size=min(7, (b - a) | 1), mode="nearest")
        centre = uniform_filter1d(seg, size=min(vib, b - a), mode="nearest")

        # Hysteresis: cut where the smoothed pitch leaves the current note for good.
        cuts = [0]
        cur = round(float(np.median(centre[: min(len(centre), settle * 2)])))
        run = 0
        for i in range(len(centre)):
            if abs(centre[i] - cur) > CHANGE_THRESHOLD:
                run += 1
                if run >= settle:
                    j = i - run + 1
                    cuts.append(j)
                    cur = round(float(np.median(centre[j: i + 1])))
                    run = 0
            else:
                run = 0
            if a + i in attacks and i - cuts[-1] >= min_frames and len(centre) - i >= min_frames:
                cuts.append(i)
        cuts = sorted(set(cuts + [len(centre)]))

        def settles(s: int, e: int) -> bool:
            """Does the voice stay on one pitch for most of the piece, rather than sliding through it? (Or wobble
            around one: the smoothed pitch holds still.)"""
            raw, c = seg[s:e], centre[s:e]
            if np.ptp(c) < 0.5:
                return True
            # The straight line through the piece moves 0.7 semitone or more: it's sliding.
            drift = abs(np.polyfit(np.arange(e - s), raw, 1)[0]) * (e - s) if e - s >= 3 else 0.0
            return bool(drift < 0.7 and np.mean(np.abs(raw - np.median(raw)) < 0.4) >= 0.5)

        pieces = [[s, e] for s, e in zip(cuts[:-1], cuts[1:]) if e > s]

        # Pieces that aren't notes — too short, or a slide that never settles: a glide belongs to the note it leads
        # to (a scoop at the start of a phrase, a slide between two notes: the note starts when the voice leaves
        # the previous one), except at the end of a phrase, where it's the last note falling off.
        while len(pieces) > 1:
            weak = [k for k, (s, e) in enumerate(pieces)
                    if e - s < min_frames or ((e - s) * dt < MAX_GLIDE and not settles(s, e))]
            if not weak:
                break
            k = min(weak, key=lambda k: pieces[k][1] - pieces[k][0])
            s, e = pieces.pop(k)
            if k == len(pieces):
                pieces[-1][1] = e
            elif k == 0 or GLIDE_TO_NEXT:
                pieces[k][0] = s
            else:
                pieces[k - 1][1] = pieces[k][0] = (s + e) // 2

        prev_pitch = None
        for s, e in pieces:
            if e - s < min_frames:
                continue
            body = seg[s + (e - s) // 5: e - (e - s) // 5] if e - s >= 10 else seg[s:e]
            midi = int(round(float(np.median(body))))
            start, end = float(times[a + s]), float(times[min(a + e, n - 1)])
            # Same pitch twice in a row without a new attack: one held note the hysteresis split on a wobble.
            if notes and prev_pitch == midi and notes[-1][1] >= start - 1e-6 and (a + s) not in attacks:
                notes[-1] = (notes[-1][0], end, midi)
                continue
            notes.append((start, end, midi))
            prev_pitch = midi
    return notes
