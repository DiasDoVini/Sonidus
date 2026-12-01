"""Basic Pitch (Spotify, ICASSP 2022) — polyphonic note transcription, ONNX model only.

Ported from basic-pitch 0.4.0 (https://github.com/spotify/basic-pitch), Copyright 2022 Spotify AB, Apache License 2.0
(see LICENSE and NOTICE next to this file). The upstream package can't be installed here: it pins TensorFlow, which has
no Python 3.12 wheels. This keeps the parts we need — windowed ONNX inference and the onset/frame note decoder —
without TensorFlow, pretty_midi or resampy. The decoder below follows upstream's `output_to_notes_polyphonic`.
"""

from __future__ import annotations

from pathlib import Path
from typing import NamedTuple

import numpy as np
import scipy.signal

MODEL_PATH = Path(__file__).with_name("nmp.onnx")

SAMPLE_RATE = 22050
FFT_HOP = 256
ANNOTATIONS_FPS = SAMPLE_RATE // FFT_HOP  # 86
AUDIO_WINDOW_LENGTH = 2
AUDIO_N_SAMPLES = SAMPLE_RATE * AUDIO_WINDOW_LENGTH - FFT_HOP  # 43844
ANNOT_N_FRAMES = ANNOTATIONS_FPS * AUDIO_WINDOW_LENGTH  # 172
MIDI_OFFSET = 21  # bin 0 = A0
MAX_FREQ_IDX = 87
N_OVERLAPPING_FRAMES = 30


class Activations(NamedTuple):
    note: np.ndarray     # (frames, 88) frame-level "a note of this pitch is sounding"
    onset: np.ndarray    # (frames, 88) "a note of this pitch starts here"
    contour: np.ndarray  # (frames, 264) 1/3-semitone pitch salience


class NoteEvent(NamedTuple):
    start: float      # seconds
    end: float        # seconds
    pitch: int        # MIDI note
    amplitude: float  # mean frame activation, 0..1


_session = None


def _get_session():
    global _session
    if _session is None:
        import onnxruntime as ort

        _session = ort.InferenceSession(str(MODEL_PATH), providers=["CPUExecutionProvider"])
    return _session


def run_inference(audio: np.ndarray, batch_size: int = 32, progress=None) -> Activations:
    """`audio`: mono float32 at 22050 Hz. Returns the model's activations for the whole signal."""
    session = _get_session()
    overlap_len = N_OVERLAPPING_FRAMES * FFT_HOP
    hop_size = AUDIO_N_SAMPLES - overlap_len
    original_length = audio.shape[0]
    padded = np.concatenate([np.zeros(overlap_len // 2, dtype=np.float32), audio.astype(np.float32)])

    starts = list(range(0, padded.shape[0], hop_size))
    outputs = {"note": [], "onset": [], "contour": []}
    for b in range(0, len(starts), batch_size):
        batch = np.zeros((len(starts[b:b + batch_size]), AUDIO_N_SAMPLES, 1), dtype=np.float32)
        for j, s in enumerate(starts[b:b + batch_size]):
            window = padded[s:s + AUDIO_N_SAMPLES]
            batch[j, :window.shape[0], 0] = window
        contour, onset, note = session.run(
            ["StatefulPartitionedCall:0", "StatefulPartitionedCall:2", "StatefulPartitionedCall:1"],
            {"serving_default_input_2:0": batch},
        )
        outputs["note"].append(note)
        outputs["onset"].append(onset)
        outputs["contour"].append(contour)
        if progress:
            progress(min(1.0, (b + batch_size) / len(starts)))

    def unwrap(chunks: list[np.ndarray]) -> np.ndarray:
        out = np.concatenate(chunks)
        n_olap = N_OVERLAPPING_FRAMES // 2
        out = out[:, n_olap:-n_olap, :]
        n_frames = int(np.floor(original_length * (ANNOTATIONS_FPS / SAMPLE_RATE)))
        return out.reshape(-1, out.shape[2])[:n_frames]

    return Activations(unwrap(outputs["note"]), unwrap(outputs["onset"]), unwrap(outputs["contour"]))


def frames_to_time(n_frames: int) -> np.ndarray:
    """Frame index -> seconds, including upstream's per-window alignment correction."""
    original = np.arange(n_frames) * FFT_HOP / SAMPLE_RATE
    window_numbers = np.floor(np.arange(n_frames) / ANNOT_N_FRAMES)
    window_offset = (FFT_HOP / SAMPLE_RATE) * (ANNOT_N_FRAMES - (AUDIO_N_SAMPLES / FFT_HOP)) + 0.0018
    return original - window_offset * window_numbers


def _hz_to_bin(hz: float) -> int:
    return int(np.round(12 * np.log2(hz / 440.0) + 69 - MIDI_OFFSET))


def _inferred_onsets(onsets: np.ndarray, frames: np.ndarray, n_diff: int = 2) -> np.ndarray:
    """Adds onsets where a pitch's frame activation jumps (re-struck notes the onset head missed)."""
    diffs = []
    for n in range(1, n_diff + 1):
        appended = np.concatenate([np.zeros((n, frames.shape[1])), frames])
        diffs.append(appended[n:, :] - appended[:-n, :])
    frame_diff = np.min(diffs, axis=0)
    frame_diff[frame_diff < 0] = 0
    frame_diff[:n_diff, :] = 0
    peak = np.max(frame_diff)
    if peak > 0:
        frame_diff = np.max(onsets) * frame_diff / peak
    return np.max([onsets, frame_diff], axis=0)


def decode_notes(
    act: Activations,
    onset_thresh: float = 0.5,
    frame_thresh: float = 0.3,
    min_note_len_s: float = 0.1277,
    min_freq: float | None = None,
    max_freq: float | None = None,
    melodia_trick: bool = True,
    energy_tol: int = 11,
) -> list[NoteEvent]:
    frames = act.note.copy()
    onsets = act.onset.copy()
    n_frames = frames.shape[0]
    min_note_len = int(np.round(min_note_len_s * SAMPLE_RATE / FFT_HOP))

    if max_freq is not None:
        idx = _hz_to_bin(max_freq)
        onsets[:, idx:] = 0
        frames[:, idx:] = 0
    if min_freq is not None:
        idx = max(0, _hz_to_bin(min_freq))
        onsets[:, :idx] = 0
        frames[:, :idx] = 0

    onsets = _inferred_onsets(onsets, frames)

    peak_mat = np.zeros(onsets.shape)
    peaks = scipy.signal.argrelmax(onsets, axis=0)
    peak_mat[peaks] = onsets[peaks]

    onset_idx = np.where(peak_mat >= onset_thresh)
    onset_time_idx = onset_idx[0][::-1]  # backwards in time
    onset_freq_idx = onset_idx[1][::-1]

    remaining = frames.copy()
    events: list[tuple[int, int, int, float]] = []

    def clear(t0: int, t1: int, f: int) -> None:
        remaining[t0:t1, f] = 0
        if f < MAX_FREQ_IDX:
            remaining[t0:t1, f + 1] = 0
        if f > 0:
            remaining[t0:t1, f - 1] = 0

    for start, f in zip(onset_time_idx, onset_freq_idx):
        if start >= n_frames - 1:
            continue
        i, k = start + 1, 0
        while i < n_frames - 1 and k < energy_tol:
            k = k + 1 if remaining[i, f] < frame_thresh else 0
            i += 1
        i -= k
        if i - start <= min_note_len:
            continue
        clear(start, i, f)
        events.append((start, i, f + MIDI_OFFSET, float(np.mean(frames[start:i, f]))))

    if melodia_trick:
        # Sustained energy without a detected onset (soft attacks, legato): follow it both ways from its peak.
        while np.max(remaining) > frame_thresh:
            i_mid, f = np.unravel_index(np.argmax(remaining), remaining.shape)
            remaining[i_mid, f] = 0

            i, k = i_mid + 1, 0
            while i < n_frames - 1 and k < energy_tol:
                k = k + 1 if remaining[i, f] < frame_thresh else 0
                clear(i, i + 1, f)
                i += 1
            i_end = i - 1 - k

            i, k = i_mid - 1, 0
            while i > 0 and k < energy_tol:
                k = k + 1 if remaining[i, f] < frame_thresh else 0
                clear(i, i + 1, f)
                i -= 1
            i_start = i + 1 + k

            if i_end - i_start <= min_note_len:
                continue
            events.append((i_start, i_end, f + MIDI_OFFSET, float(np.mean(frames[i_start:i_end, f]))))

    times = frames_to_time(n_frames + 1)
    return sorted(
        (NoteEvent(float(times[s]), float(times[e]), int(p), a) for s, e, p, a in events),
        key=lambda n: (n.start, n.pitch),
    )
