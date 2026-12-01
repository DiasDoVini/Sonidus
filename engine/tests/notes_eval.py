"""Evaluates notes2midi on pitched stems — guitar, other, vocals (and keys / bass as a reference).

There is no ground truth for real songs, so two kinds of checks:

  synth   A synthetic sung melody with known notes (vibrato up to +-1 semitone, legato glides, scoops, fall-offs,
          repeated syllables, detuned recordings). Note-level precision / recall / F1 (onset +-50 ms, exact pitch)
          and frame pitch accuracy, for the vocal melody tracker vs. Basic Pitch reduced to one line.

  stems   Proxy metrics on real separated stems (folders produced by "Separar stems"):
            support   % of note time whose pitch is a spectral peak of the CQT, within 20 dB of the frame's loudest bin
            coverage  % of frames where the stem plays in which some note has the chroma of the loudest CQT bin
            onsetF    F1 between note onsets (chords collapsed) and librosa onsets of the stem, +-50 ms
            rpa/rca   (vocals) % of note frames equal to a harmonic-sum CQT f0 estimate (exact / same chroma).
                      Frame-wise, so it rewards following vibrato into the neighbouring semitone.
            flips/min (vocals) note, neighbour (<=2 st), same note again within 300 ms: vibrato chopped into notes.

    python tests\\notes_eval.py synth
    python tests\\notes_eval.py stems "C:\\Users\\me\\Documents\\Sonidus\\Song A" "...\\Song B"
"""

import sys
from pathlib import Path

import librosa
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from sonidus_engine import audio_utils, notes as N  # noqa: E402

SR = 44100
HOP = 256
CQ_SR = 22050


# -- transcription (same calls as the job) -------------------------------------------------------------------------

def transcribe(inst_id: str, mono: np.ndarray, sens: float = 0.5) -> list:
    inst = N.INSTRUMENTS[inst_id]
    if inst_id == "vocals":
        return N.transcribe_melody(mono, SR, inst, sens)
    notes = N.transcribe_generic(mono, SR, inst, sens)
    if inst_id == "bass":
        notes = N.merge_fragments(N.monophonic(notes, inst.min_note_len), mono, SR, sens)
    return notes


def basic_pitch_one_line(mono: np.ndarray) -> list:
    """The alternative for vocals: Basic Pitch notes reduced to one line like the bass."""
    inst = N.Instrument("vocals", "", "", 0, 65.0, 1100.0, 0.09)
    return N.monophonic(N.transcribe_generic(mono, SR, inst, 0.5), 0.09)


# -- proxy metrics on real stems -----------------------------------------------------------------------------------

def features(mono: np.ndarray) -> dict:
    y = librosa.resample(mono, orig_sr=SR, target_sr=CQ_SR)
    C = np.abs(librosa.cqt(y, sr=CQ_SR, hop_length=HOP, fmin=27.5 * 2 ** (-1 / 36), n_bins=264, bins_per_octave=36))
    S = C.reshape(88, 3, -1).max(axis=1)  # semitones, A0 = row 0
    S_db = librosa.amplitude_to_db(S, ref=np.max)
    rms = librosa.amplitude_to_db(librosa.feature.rms(y=y, hop_length=HOP)[0] + 1e-9)
    n = min(S.shape[1], len(rms))
    loud = rms[:n] >= max(np.percentile(rms[:n], 95) - 30, -60)
    env = librosa.onset.onset_strength(y=y, sr=CQ_SR, hop_length=HOP)
    on = librosa.onset.onset_detect(onset_envelope=env, sr=CQ_SR, hop_length=HOP, units="frames")
    on = on[(on < n) & loud[np.minimum(on, n - 1)]]
    return dict(S=S[:, :n], S_db=S_db[:, :n], rel=(S_db - S_db.max(axis=0, keepdims=True))[:, :n], loud=loud,
                onsets=on * HOP / CQ_SR, n=n)


def harmonic_sum_f0(F: dict, lo_midi: int = 36, hi_midi: int = 84) -> np.ndarray:
    S = F["S"]
    hs = np.zeros_like(S)
    for h, w in ((0, 1.0), (12, 0.8), (19, 0.6), (24, 0.5), (28, 0.4)):
        hs[: 88 - h] += w * S[h:]
    hs[: lo_midi - 21] = 0
    hs[hi_midi - 21 + 1:] = 0
    return hs.argmax(axis=0) + 21


def proxy_metrics(notes: list, F: dict, vocal: bool) -> dict:
    dt = HOP / CQ_SR
    n = F["n"]
    sup = tot = 0.0
    sounding = [[] for _ in range(n)]
    for x in notes:
        f0, f1 = int(x.start / dt), min(n, int(x.end / dt))
        if f1 - f0 < 1 or not 21 <= x.pitch <= 108:
            continue
        b = x.pitch - 21
        for f in range(f0, f1):
            sounding[f].append(x.pitch)
        a, z = (f0 + 1, f1) if f1 - f0 > 3 else (f0, f1)
        here = np.median(F["S_db"][b, a:z])
        neighbours = [np.median(F["S_db"][k, a:z]) for k in (b - 1, b + 1) if 0 <= k < 88]
        tot += x.end - x.start
        if np.median(F["rel"][b, a:z]) > -20 and all(here >= v for v in neighbours):
            sup += x.end - x.start
    active = np.where(F["loud"])[0]
    strongest = F["S"].argmax(axis=0) + 21
    coverage = np.mean([any((p - strongest[f]) % 12 == 0 for p in sounding[f]) for f in active]) if len(active) else 0

    onsets = []
    for t in sorted(x.start for x in notes):
        if not onsets or t - onsets[-1] > 0.03:
            onsets.append(t)
    ref, used, hits = list(F["onsets"]), set(), 0
    for t in onsets:
        best = min((i for i, r in enumerate(ref) if i not in used and abs(r - t) <= 0.05),
                   key=lambda i: abs(ref[i] - t), default=None)
        if best is not None:
            used.add(best)
            hits += 1
    P, R = hits / max(1, len(onsets)), hits / max(1, len(ref))
    out = dict(notes=len(notes), support=100 * sup / max(tot, 1e-9), coverage=100 * coverage,
               onsetF=100 * 2 * P * R / max(P + R, 1e-9))
    if vocal:
        f0 = harmonic_sum_f0(F)
        frames = [f for f in range(n) if sounding[f] and F["loud"][f]]
        out["rpa"] = 100 * np.mean([sounding[f][0] == f0[f] for f in frames]) if frames else 0
        out["rca"] = 100 * np.mean([(sounding[f][0] - f0[f]) % 12 == 0 for f in frames]) if frames else 0
        seq = sorted(notes, key=lambda x: x.start)
        flips = sum(1 for a, b, c in zip(seq, seq[1:], seq[2:])
                    if b.start - a.end < 0.03 and c.start - b.end < 0.03 and abs(b.pitch - a.pitch) <= 2
                    and c.pitch == a.pitch and b.end - b.start < 0.3)
        out["flips/min"] = flips / max((seq[-1].end - seq[0].start) / 60, 1e-9) if seq else 0
    return out


STEMS = {"Guitar": "guitar", "Other": "other", "Lead Vocals": "vocals", "Backing Vocals": "vocals",
         "Vocals": "vocals", "Piano": "keys", "Bass": "bass"}


def run_stems(folders: list[str]) -> None:
    for folder in map(Path, folders):
        for label, inst in STEMS.items():
            files = list(folder.glob(f"* - {label}.wav"))
            if not files:
                continue
            data, _ = audio_utils.load(files[0], sr=SR)
            mono = data.mean(axis=0)
            F = features(mono)
            variants = {"sonidus": transcribe(inst, mono)}
            if inst == "vocals":
                variants["basic pitch, 1 line"] = basic_pitch_one_line(mono)
            for name, notes in variants.items():
                r = proxy_metrics(notes, F, inst == "vocals")
                print(f"{folder.name[:28]:28s} {label:15s} {name:20s} "
                      + " ".join(f"{k}={v:.1f}" if isinstance(v, float) else f"{k}={v}" for k, v in r.items()),
                      flush=True)


# -- synthetic melody with ground truth ----------------------------------------------------------------------------

def synth_melody(seed: int, detune: float, vib_depth: float) -> tuple[np.ndarray, list]:
    rng = np.random.default_rng(seed)
    total = 40.0
    n = int(total * SR)
    f0, amp, truth = np.zeros(n), np.zeros(n), []
    scale = [0, 2, 4, 5, 7, 9, 11, 12]
    base = rng.choice([55, 57, 60, 62])
    t = 0.5
    while t < total - 4:
        k = rng.integers(3, 8)
        pitches = [base + scale[rng.integers(0, 8)] for _ in range(k)]
        durs = rng.choice([0.25, 0.375, 0.5, 0.75, 1.0, 1.5], size=k)
        prev = None
        for i, (p, d) in enumerate(zip(pitches, durs)):
            s0, s1 = int(t * SR), int((t + d) * SR)
            cur = np.full(s1 - s0, float(p))
            tt = np.arange(s1 - s0) / SR
            if d >= 0.5:  # vibrato from 0.2 s on
                cur += np.clip((tt - 0.2) / 0.2, 0, 1) * vib_depth * np.sin(2 * np.pi * rng.uniform(5, 6.5) * tt)
            if prev is not None and prev != p:  # legato glide
                g = int(0.12 * SR)
                cur[:g] = prev + (p - prev) * (0.5 - 0.5 * np.cos(np.pi * np.arange(g) / g))
            elif i == 0 or rng.random() < 0.3:  # scoop from below
                g = int(0.08 * SR)
                cur[:g] = p - 1.5 + 1.5 * np.sin(0.5 * np.pi * np.arange(g) / g)
            f0[s0:s1] = cur
            env = np.ones(s1 - s0)
            a = int(0.03 * SR)
            env[:a] = np.linspace(0.2 if (prev is not None and prev != p) else 0, 1, a)
            if prev == p:  # repeated syllable: a dip in level
                env[: int(0.05 * SR)] = np.linspace(0.05, 1, int(0.05 * SR))
            amp[s0:s1] = env * rng.uniform(0.6, 1.0)
            truth.append((t, t + d, int(p)))
            prev = p
            t += d
        e, fo = int(t * SR), int(0.15 * SR)  # fall-off at the end of the phrase
        f0[e - fo:e] -= np.linspace(0, 2, fo)
        amp[e - int(0.08 * SR):e] *= np.linspace(1, 0, int(0.08 * SR))
        t += rng.uniform(0.4, 1.2)
    phase = 2 * np.pi * np.cumsum(440 * 2 ** ((f0 + detune - 69) / 12)) / SR
    y = sum((0.8 ** h) * (1 + 0.5 * (h in (2, 3))) * np.sin(h * phase) for h in range(1, 12)) * amp
    y += 0.003 * rng.standard_normal(n)
    return (0.2 * y / np.abs(y).max()).astype(np.float32), truth


def note_scores(est: list, truth: list) -> dict:
    used, hits = set(), 0
    for s, e, p in truth:
        for i, x in enumerate(est):
            if i not in used and x.pitch == p and abs(x.start - s) <= 0.05:
                used.add(i)
                hits += 1
                break
    good = tot = 0
    for s, e, p in truth:
        for t in np.arange(s + 0.13, e, 0.01):  # after the glide / scoop
            tot += 1
            good += any(x.start <= t < x.end and x.pitch == p for x in est)
    P, R = hits / max(1, len(est)), hits / max(1, len(truth))
    return dict(P=100 * P, R=100 * R, F1=100 * 2 * P * R / max(P + R, 1e-9), frame_acc=100 * good / max(1, tot))


def run_synth() -> None:
    results: dict[str, list] = {}
    for seed, detune, vib in ((0, 0.0, 0.6), (1, 0.3, 0.8), (2, -0.25, 0.5), (3, 0.0, 1.0)):
        y, truth = synth_melody(seed, detune, vib)
        for name, est in (("sonidus vocals", transcribe("vocals", y)), ("basic pitch, 1 line", basic_pitch_one_line(y))):
            r = note_scores(est, truth)
            results.setdefault(name, []).append(r)
            print(f"seed={seed} detune={detune:+.2f} vibrato=+-{vib} {name:20s} "
                  + " ".join(f"{k}={v:.1f}" for k, v in r.items()), flush=True)
    for name, rs in results.items():
        print(f"MEAN {name:20s} " + " ".join(f"{k}={np.mean([r[k] for r in rs]):.1f}" for k in rs[0]))


if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1] not in ("synth", "stems"):
        sys.exit(__doc__)
    run_synth() if sys.argv[1] == "synth" else run_stems(sys.argv[2:])
