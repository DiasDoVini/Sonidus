"""Drum->MIDI benchmark with ground truth.

Renders a known groove (ghost notes, open hats, tom fills, crashes, a ride section) with acoustic
one-shots from Ableton Live's Core Library, runs the real pipeline on it and reports
precision / recall / F1 and timing error per drum piece.

    python tests/drum_benchmark.py --kit blueroom --out C:/tmp/bench
"""

import argparse
import sys
from collections import defaultdict
from pathlib import Path

import mido
import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from sonidus_engine import audio_utils  # noqa: E402
from sonidus_engine.config import ensure_dirs  # noqa: E402
from sonidus_engine.jobs import Job, JobContext  # noqa: E402

SR = 44100
LIB = Path(r"C:\ProgramData\Ableton\Live 12 Standard\Resources\Core Library\Samples\One Shots\Drums")

KITS = {
    "blueroom": {
        36: "Kick/Kick Blue Room.wav",
        38: "Snare/Snare Blue Room.wav",
        42: "Hihat/Hihat Closed Blue Room 1.wav",
        46: "Hihat/Hihat Open Blue Room.wav",
        48: "Tom/Tom Blue Room 1.wav",
        45: "Tom/Tom Blue Room 2.wav",
        43: "Tom/Tom Blue Room 3.wav",
        49: "Cymbal/Crash Dry Session Hard 1.aif",
        51: "Ride/Ride Acoustic Ocean.aif",
    },
    "funky": {
        36: "Kick/Kick Funky Moon 1.wav",
        38: "Snare/Snare Funky Moon.wav",
        42: "Hihat/Hihat Closed Funky Moon 1.wav",
        46: "Hihat/Hihat Open Funky Moon.wav",
        48: "Tom/Tom Achad High.aif",
        45: "Tom/Tom Achad Mid.aif",
        43: "Tom/Tom Achad Low.aif",
        49: "Cymbal/Crash Heavy Rock.wav",
        51: "Ride/Ride Clean.aif",
    },
}

# Evaluation groups: what a drummer would care about being right.
GROUP = {36: "kick", 38: "snare", 42: "hh", 46: "hh", 48: "toms", 45: "toms", 43: "toms", 41: "toms",
         47: "toms", 50: "toms", 49: "crash", 51: "ride"}


def groove(bars: int, bpm: float, seed: int = 7) -> list[tuple[float, int, int]]:
    """A pop/funk groove: 16th hats with accents, ghost snares, tom fill every 4th bar,
    crash on phrase starts, ride instead of hats in bars 9-16 of every 16."""
    rng = np.random.default_rng(seed)
    beat = 60.0 / bpm
    six = beat / 4
    notes = []
    for bar in range(bars):
        t0 = bar * 4 * beat
        ride_section = 8 <= bar % 16 < 16
        fill = bar % 4 == 3
        for s in range(16):
            t = t0 + s * six + rng.normal(0, 0.003)  # human timing
            if fill and s >= 8:
                tom = [48, 48, 45, 45, 43, 43, 38, 38][s - 8]
                notes.append((t, tom, int(rng.integers(85, 120))))
                continue
            if s % 2 == 0:  # 8ths on hat/ride
                if ride_section:
                    notes.append((t, 51, int(rng.integers(70, 105))))
                elif s == 14 and bar % 2 == 1:
                    notes.append((t, 46, int(rng.integers(80, 105))))
                else:
                    notes.append((t, 42, int(rng.integers(95, 120) if s % 4 == 0 else rng.integers(55, 85))))
            if s in (0, 6, 10) or (s == 3 and bar % 2 == 0):
                notes.append((t, 36, int(rng.integers(95, 125))))
            if s in (4, 12):
                notes.append((t, 38, int(rng.integers(105, 127))))
            elif s in (7, 9, 15) and rng.random() < 0.6:
                notes.append((t, 38, int(rng.integers(25, 45))))  # ghost notes
        if bar % 8 == 0:
            notes.append((t0, 49, int(rng.integers(105, 127))))
    return sorted(notes)


def render(notes, kit: dict[int, str], seconds: float) -> np.ndarray:
    out = np.zeros(int(seconds * SR) + SR * 3, dtype=np.float32)
    cache = {}
    for t, note, vel in notes:
        if note not in cache:
            y, _ = audio_utils.load(LIB / kit[note], sr=SR, mono=True)
            cache[note] = y[0] / (np.abs(y[0]).max() + 1e-9)
        smp = cache[note]
        gain = (vel / 127.0) ** 1.6
        s = int(max(t, 0) * SR)
        out[s: s + len(smp)] += gain * smp[: len(out) - s]
    # A short room tail so it isn't unrealistically dry.
    ir_len = int(0.35 * SR)
    ir = np.random.default_rng(1).normal(0, 1, ir_len) * np.exp(-np.linspace(0, 9, ir_len))
    ir[0] = 25.0
    wet = np.convolve(out, ir)[: len(out)]
    wet /= np.abs(wet).max() / 0.8
    return np.stack([wet, wet])


def read_midi(path: Path) -> list[tuple[float, int, int]]:
    mid = mido.MidiFile(str(path))
    notes, t = [], 0.0
    for msg in mid:  # iterating a MidiFile yields delta times in seconds
        t += msg.time
        if msg.type == "note_on" and msg.velocity > 0:
            notes.append((t, msg.note, msg.velocity))
    return notes


def evaluate(truth, pred, tol=0.03):
    stats = {}
    for g in sorted(set(GROUP.values())):
        T = sorted(t for t, n, _ in truth if GROUP.get(n) == g)
        P = sorted(t for t, n, _ in pred if GROUP.get(n) == g)
        used = set()
        tp, errs = 0, []
        for t in T:
            best, bi = None, None
            for i, p in enumerate(P):
                if i in used:
                    continue
                d = abs(p - t)
                if d <= tol and (best is None or d < best):
                    best, bi = d, i
            if bi is not None:
                used.add(bi)
                tp += 1
                errs.append(best)
        prec = tp / len(P) if P else 0.0
        rec = tp / len(T) if T else 0.0
        f1 = 2 * prec * rec / (prec + rec) if prec + rec else 0.0
        stats[g] = (len(T), len(P), prec, rec, f1, np.mean(errs) * 1000 if errs else float("nan"))

    # Open vs closed hi-hat accuracy on matched hits.
    open_t = [t for t, n, _ in truth if n == 46]
    open_p = [t for t, n, _ in pred if n == 46]
    hits = sum(any(abs(p - t) <= tol for p in open_p) for t in open_t)
    return stats, (hits, len(open_t), len(open_p))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kit", default="blueroom", choices=KITS)
    ap.add_argument("--bpm", type=float, default=100)
    ap.add_argument("--bars", type=int, default=32)
    ap.add_argument("--sensitivity", type=float, default=0.5)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    ensure_dirs()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    truth = groove(args.bars, args.bpm)
    audio = render(truth, KITS[args.kit], args.bars * 4 * 60 / args.bpm)
    wav = out / f"bench_{args.kit}.wav"
    sf.write(str(wav), audio.T, SR, subtype="FLOAT")

    from sonidus_engine.drums import drums_to_midi

    job = Job(type="drums2midi", input=str(wav), output_dir=str(out / "result"),
              options={"sensitivity": args.sensitivity, "bpm": args.bpm, "export_pieces": False})
    drums_to_midi(JobContext(job))
    midi = next(Path(o["path"]) for o in job.outputs if o["kind"] == "midi")
    pred = read_midi(midi)

    stats, (oh, ot, op) = evaluate(truth, pred)
    print(f"\nKit {args.kit}, {args.bars} compassos a {args.bpm} BPM, sensibilidade {args.sensitivity}")
    print(f"{'piece':8s} {'real':>5s} {'det':>5s} {'prec':>6s} {'recall':>6s} {'F1':>6s} {'err ms':>8s}")
    for g, (nt, np_, p, r, f, e) in stats.items():
        print(f"{g:8s} {nt:5d} {np_:5d} {p:6.2f} {r:6.2f} {f:6.2f} {e:8.1f}")
    print(f"chimbal aberto: {oh}/{ot} acertados, {op} previstos como abertos")

    # What is actually playing around each false positive / missed hit.
    fp, fn = defaultdict(lambda: defaultdict(int)), defaultdict(lambda: defaultdict(int))
    for t, n, _ in pred:
        g = GROUP.get(n)
        if not any(abs(t - tt) <= 0.03 and GROUP.get(nn) == g for tt, nn, _ in truth):
            near = sorted({GROUP.get(nn) for tt, nn, _ in truth if abs(t - tt) <= 0.03}) or ["nada"]
            fp[g]["+".join(near)] += 1
    for t, n, _ in truth:
        g = GROUP.get(n)
        if not any(abs(t - pt) <= 0.03 and GROUP.get(pn) == g for pt, pn, _ in pred):
            near = sorted({GROUP.get(pn) for pt, pn, _ in pred if abs(t - pt) <= 0.03}) or ["nada"]
            fn[g]["+".join(near)] += 1
    print("false positives (predicted piece <- what was playing):", {k: dict(v) for k, v in fp.items()})
    print("missed (actual piece -> what was predicted there):", {k: dict(v) for k, v in fn.items()})


if __name__ == "__main__":
    main()
