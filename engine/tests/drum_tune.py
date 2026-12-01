"""Fast iteration on the drum heuristics: separates each benchmark kit once (cached), then only
re-runs detection/gating/classification and scores it against the ground truth.

    python tests/drum_tune.py --cache C:/tmp/tune [--debug hh]
"""

import argparse
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from drum_benchmark import GROUP, KITS, SR, evaluate, groove, render  # noqa: E402
from sonidus_engine import audio_utils, drums  # noqa: E402
from sonidus_engine.config import ensure_dirs  # noqa: E402


def stems_for(kit: str, cache: Path, bpm: float, bars: int):
    d = cache / kit
    truth = groove(bars, bpm)
    if not (d / "done").exists():
        from sonidus_engine.separation import MODEL_DRUMSEP, pool

        d.mkdir(parents=True, exist_ok=True)
        audio = render(truth, KITS[kit], bars * 4 * 60 / bpm)
        wav = d / "mix.wav"
        sf.write(str(wav), audio.T, SR, subtype="FLOAT")
        for name, path in pool.run(MODEL_DRUMSEP, wav, d).items():
            path.rename(d / f"{name}.wav")
        (d / "done").write_text("ok")
    audio = {p: audio_utils.load(d / f"{p}.wav", sr=SR, mono=True)[0][0] for p in drums.PIECES}
    return truth, audio


def transcribe(audio, sensitivity):
    hits = {p: drums.detect_hits(audio[p], s, sensitivity) for p, s in drums.PIECES.items()}
    raw = {p: len(h) for p, h in hits.items()}
    hits = drums.gate_hits(hits, audio, sensitivity)
    notes = []
    for p, hs in hits.items():
        if p == "hh":
            drums.classify_hihat(audio[p], hs)
        elif p == "toms":
            drums.classify_toms(audio[p], hs)
        else:
            for h in hs:
                h.note = {"kick": 36, "snare": 38, "ride": 51, "crash": 49}[p]
        notes += [(h.time, h.note, h.velocity) for h in hs]
    return sorted(notes), raw


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", required=True)
    ap.add_argument("--sensitivity", type=float, default=0.5)
    ap.add_argument("--debug", help="piece whose raw detections are printed against the truth")
    args = ap.parse_args()
    ensure_dirs()

    f1s = []
    for kit in KITS:
        truth, audio = stems_for(kit, Path(args.cache), 100, 32)
        pred, raw = transcribe(audio, args.sensitivity)
        stats, (oh, ot, op) = evaluate(truth, pred)
        line = "  ".join(f"{g}:{f:.2f}({nt}/{np_})" for g, (nt, np_, p, r, f, e) in stats.items())
        print(f"{kit:9s} {line}  open {oh}/{ot}/{op}  raw {raw}")
        f1s += [s[4] for s in stats.values()]

        if args.debug:
            g = args.debug
            for p_t, p_n, _ in pred:
                if GROUP.get(p_n) != g:
                    continue
                if not any(abs(p_t - t) <= 0.03 and GROUP.get(n) == g for t, n, _ in truth):
                    near = [(round(t - p_t, 3), GROUP.get(n)) for t, n, _ in truth if abs(t - p_t) <= 0.05]
                    lv = {q: round(drums._level_db(audio[q], p_t), 1) for q in audio}
                    print(f"   FP {g} t={p_t:.3f} near={near} levels={lv}")
    print(f"F1 médio: {np.mean(f1s):.3f}")


if __name__ == "__main__":
    main()
