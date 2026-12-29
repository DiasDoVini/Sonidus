"""Song structure: where each section starts (always on a bar line) and a best guess at what it is.

Works per bar of the beat grid. Boundaries come from changes in instrumentation, energy and harmony, segmented
with a preference for 4/8/16-bar phrases. Labels come from simple musical rules: no voice at the start is the
intro, the loudest repeated vocal part (with backing vocals) is the chorus, the part right before it is the
pre-chorus, a vocal part heard once late in the song is the bridge... The user corrects the rest in the Studio.

Labels: the detector works with canonical Portuguese labels (CANONICAL, the names older libraries stored); the
labels written to the grid JSON follow the language (see i18n.py): the English set in "en", the canonical
Portuguese set in "pt-BR". `localize_label` converts any known label (either language) to the current one.
"""

import re

import logging
from dataclasses import dataclass
from pathlib import Path

import librosa
import numpy as np

from . import audio_utils
from .beatgrid import Grid
from .i18n import lang

log = logging.getLogger("sonidus.sections")

SR = 22050
HOP = 512

# Canonical (Portuguese) labels, used internally by the detector and stored as-is in pt-BR.
LABELS = ["Intro", "Verso", "Pré-refrão", "Refrão", "Ponte", "Solo", "Interlúdio", "Final"]
# The same labels as stored/spoken in English.
LABELS_EN = ["Intro", "Verse", "Pre-chorus", "Chorus", "Bridge", "Solo", "Interlude", "Outro"]
_TO_EN = dict(zip(LABELS, LABELS_EN))
_TO_PT = dict(zip(LABELS_EN, LABELS))


def _key(text: str) -> str:
    return text.strip().lower()


_PT_BY_KEY = {_key(k): k for k in LABELS} | {_key(k): v for k, v in _TO_PT.items()} | {"pre-refrão": "Pré-refrão"}
_EN_BY_KEY = {_key(k): v for k, v in _TO_EN.items()} | {_key(k): k for k in LABELS_EN} | {"pre-chorus": "Pre-chorus"}
_SUFFIX = re.compile(r"^(.*?)(\s+\d+)?$")


def localize_label(label: str, to: str | None = None) -> str:
    """A known section label (Portuguese or English, optionally numbered: "Verse 2") in the current language
    (or `to`: "en" / "pt-BR"). Labels the user typed themselves are returned untouched."""
    to = to or lang()
    m = _SUFFIX.match(label.strip())
    base, num = (m.group(1), m.group(2) or "") if m else (label, "")
    table = _EN_BY_KEY if to == "en" else _PT_BY_KEY
    new = table.get(_key(base))
    return label if new is None else new + num


def available_labels(to: str | None = None) -> list[str]:
    """Every label the engine can emit in a language."""
    return list(LABELS_EN if (to or lang()) == "en" else LABELS)


@dataclass
class Section:
    bar: int
    time: float
    label: str


def _group(stems: dict[str, Path]) -> dict[str, list[Path]]:
    g: dict[str, list[Path]] = {"vocals": [], "backing": [], "drums": [], "bass": [], "harmony": [], "all": []}
    for label, path in stems.items():
        l = label.lower()
        if l in ("kick", "snare", "toms", "hi-hat", "ride", "crash", "click", "guia", "instrumental"):
            continue
        g["all"].append(path)
        if "backing" in l:
            g["backing"].append(path)
            g["vocals"].append(path)
        elif "vocal" in l:
            g["vocals"].append(path)
        elif l == "drums":
            g["drums"].append(path)
        elif l == "bass":
            g["bass"].append(path)
        else:
            g["harmony"].append(path)
    return g


def _sum(paths: list[Path], n: int | None = None) -> np.ndarray | None:
    total = None
    for p in paths:
        y, _ = audio_utils.load(p, sr=SR, mono=True)
        y = y[0]
        if total is None:
            total = y.copy()
        else:
            m = min(len(total), len(y))
            total = total[:m] + y[:m]
    if total is not None and n is not None:
        total = np.pad(total, (0, max(0, n - len(total))))[:n]
    return total


def _bar_frames(grid: Grid, n_frames: int) -> np.ndarray:
    """Frame index where each bar starts, plus the end of the last bar."""
    db = np.asarray(grid.downbeats)
    end = db[-1] + grid.bar_period(db[-1])
    edges = librosa.time_to_frames(np.concatenate([db, [end]]), sr=SR, hop_length=HOP)
    return np.clip(edges, 0, n_frames)


def _per_bar(feat: np.ndarray, edges: np.ndarray) -> np.ndarray:
    out = np.zeros((feat.shape[0], len(edges) - 1))
    for i in range(len(edges) - 1):
        a, b = edges[i], max(edges[i + 1], edges[i] + 1)
        out[:, i] = feat[:, a:b].mean(axis=1) if b <= feat.shape[1] else 0.0
    return out


def _level_db(y: np.ndarray | None, edges: np.ndarray, n_frames: int) -> np.ndarray:
    if y is None:
        return np.full(len(edges) - 1, -80.0)
    rms = librosa.feature.rms(y=y, hop_length=HOP)[0]
    rms = np.pad(rms, (0, max(0, n_frames - len(rms))))[:n_frames]
    per = _per_bar(rms[None, :], edges)[0]
    ref = max(np.percentile(per, 95), 1e-6)
    return 20 * np.log10(np.maximum(per, 1e-6) / ref)


def detect(grid: Grid, stems: dict[str, Path]) -> list[Section]:
    if len(grid.downbeats) < 8:
        return [Section(0, grid.downbeats[0] if grid.downbeats else 0.0, localize_label("Intro"))]
    groups = _group(stems)
    mix = _sum(groups["all"] or list(stems.values()))
    n_frames = 1 + len(mix) // HOP
    edges = _bar_frames(grid, n_frames)
    n_bars = len(edges) - 1

    vocals = _level_db(_sum(groups["vocals"], len(mix)) if groups["vocals"] else None, edges, n_frames)
    backing = _level_db(_sum(groups["backing"], len(mix)) if groups["backing"] else None, edges, n_frames)
    drums = _level_db(_sum(groups["drums"], len(mix)) if groups["drums"] else None, edges, n_frames)
    harm_y = _sum(groups["harmony"] + groups["bass"], len(mix)) if groups["harmony"] or groups["bass"] else mix
    energy = _level_db(mix, edges, n_frames)

    chroma = librosa.feature.chroma_cqt(y=harm_y, sr=SR, hop_length=HOP)
    chroma = _per_bar(chroma[:, :n_frames], edges)
    chroma /= np.linalg.norm(chroma, axis=0, keepdims=True) + 1e-9
    mfcc = librosa.feature.mfcc(y=mix, sr=SR, hop_length=HOP, n_mfcc=13)
    mfcc = _per_bar(mfcc[:, :n_frames], edges)
    mfcc = (mfcc - mfcc.mean(axis=1, keepdims=True)) / (mfcc.std(axis=1, keepdims=True) + 1e-9)

    has_voice = vocals > -18
    levels = np.vstack([np.clip(x, -40, 0) / 10.0 for x in (vocals, backing, drums, energy)])
    feats = np.vstack([mfcc[1:8] * 0.6, levels * 1.5, chroma * 2.0])

    novelty = _novelty(feats, 4) + 0.5 * _novelty(feats, 2)
    novelty += 1.0 * np.abs(np.diff(has_voice.astype(float), prepend=has_voice[0]))  # the voice comes in / drops out
    bounds = _segment(novelty, n_bars)
    log.info("Boundaries (bars): %s", bounds)

    segs = list(zip(bounds[:-1], bounds[1:]))
    labels = _label(segs, has_voice, backing, energy, chroma, mfcc)
    out: list[Section] = []
    prev = ""  # canonical label of the last kept section
    for (a, b), lab in zip(segs, labels):
        if out and (prev == lab and lab != "Refrão" or b - a < 2 and lab != "Final"):
            continue  # a 16-bar verse found as 8 + 8, or a one-bar blip: not worth a cue
        out.append(Section(int(a), float(grid.downbeats[a]), localize_label(lab)))
        prev = lab
    return out


def _novelty(feats: np.ndarray, w: int) -> np.ndarray:
    n = feats.shape[1]
    nov = np.zeros(n)
    for b in range(1, n):
        lo, hi = max(0, b - w), min(n, b + w)
        if b - lo < 1 or hi - b < 1:
            continue
        before, after = feats[:, lo:b].mean(axis=1), feats[:, b:hi].mean(axis=1)
        nov[b] = np.linalg.norm(after - before)
    nov /= np.percentile(nov, 95) + 1e-9
    return nov


def _segment(novelty: np.ndarray, n_bars: int) -> list[int]:
    """Best boundaries by dynamic programming: strong changes, phrase-length sections (4, 8, 16 bars)."""
    prior = {2: -0.6, 4: 0.3, 6: -0.4, 8: 0.6, 10: -0.5, 12: 0.1, 16: 0.5, 20: -0.3, 24: -0.2, 32: -0.4}
    lam = 1.0
    best = np.full(n_bars + 1, -np.inf)
    back = np.zeros(n_bars + 1, dtype=int)
    best[0] = 0.0
    for b in range(1, n_bars + 1):
        for L, p in prior.items():
            a = b - L
            if a < 0 or best[a] == -np.inf:
                continue
            gain = (novelty[b] if b < n_bars else 1.0) + p - lam
            if best[a] + gain > best[b]:
                best[b], back[b] = best[a] + gain, a
        # Odd leftovers (a pickup bar, a 3-bar tag) are allowed but cost more.
        for L in (1, 3, 5, 7):
            a = b - L
            if a >= 0 and best[a] > -np.inf and best[a] + (novelty[b] if b < n_bars else 1.0) - 1.6 - lam > best[b]:
                best[b], back[b] = best[a] + (novelty[b] if b < n_bars else 1.0) - 1.6 - lam, a
    bounds = [n_bars]
    b = n_bars
    while b > 0:
        b = back[b]
        bounds.append(b)
    return bounds[::-1]


def _label(segs, has_voice, backing, energy, chroma, mfcc) -> list[str]:
    n = len(segs)
    voiced = np.array([has_voice[a:b].mean() > 0.4 for a, b in segs])
    seg_energy = np.array([energy[a:b].mean() for a, b in segs])
    seg_backing = np.array([backing[a:b].mean() for a, b in segs])
    # Same chords bar by bar = the same part of the song (a repeated verse or chorus).
    def seq_sim(k, m):
        (a, b), (c, d) = segs[k], segs[m]
        L = min(b - a, d - c)
        hs = float(np.mean(np.sum(chroma[:, a:a + L] * chroma[:, c:c + L], axis=0)))
        ts = float(np.mean(np.sum(mfcc_n[:, a:a + L] * mfcc_n[:, c:c + L], axis=0)))
        return 0.7 * hs + 0.3 * ts
    mfcc_n = mfcc[1:8] / (np.linalg.norm(mfcc[1:8], axis=0, keepdims=True) + 1e-9)
    sim = np.array([[seq_sim(k, m) for m in range(n)] for k in range(n)])
    log.debug("Segments: %s", [(a, b, bool(v), round(float(e), 1), round(float(bk), 1))
                                for (a, b), v, e, bk in zip(segs, voiced, seg_energy, seg_backing)])
    log.debug("Similarity:\n%s", np.array2string(sim, precision=2, max_line_width=250))

    labels = [""] * n
    # Instrumental edges.
    i = 0
    while i < n and not voiced[i]:
        labels[i] = "Intro"
        i += 1
    j = n - 1
    while j > i and not voiced[j]:
        labels[j] = "Final"
        j -= 1
    if i >= n:
        return ["Intro"] + ["Verso"] * (n - 1)

    vocal_idx = [k for k in range(i, j + 1) if voiced[k]]
    # Chorus = where the song lifts: louder, and (in worship music almost always) with backing vocals.
    has_bv = seg_backing.max() > -30
    lift = np.array([seg_energy[k] + (np.clip(seg_backing[k], -40, 0) / 4.0 if has_bv else 0.0) for k in range(n)])
    v_lift = lift[vocal_idx]
    lo, hi = float(v_lift.min()), float(v_lift.max())
    chorus_set: set[int] = set()
    if hi - lo > 2.5:
        # Two clusters (1-D k-means): the upper one is the chorus.
        c0, c1 = lo, hi
        for _ in range(20):
            up = v_lift > (c0 + c1) / 2
            c0, c1 = v_lift[~up].mean(), v_lift[up].mean()
        chorus_set = {k for k in vocal_idx if lift[k] > (c0 + c1) / 2}
    if not chorus_set:
        # No clear lift: the most repeated part is the chorus.
        reps = {k: sum(sim[k, m] > 0.8 for m in vocal_idx if m != k) for k in vocal_idx}
        best = max(reps.values())
        if best >= 1:
            chorus_set = {k for k in vocal_idx if reps[k] == best and k != vocal_idx[0]}
    # The chorus also returns where a part sounds just like one already picked.
    for k in vocal_idx:
        if k not in chorus_set and any(sim[k, c] > 0.88 for c in chorus_set) and lift[k] >= lo + 0.5 * (hi - lo):
            chorus_set.add(k)
    # A song is not mostly chorus: when the lift is everywhere (duets, gospel), keep only its peaks.
    vocal_bars = sum(segs[k][1] - segs[k][0] for k in vocal_idx)
    while len(chorus_set) > 1 and sum(segs[k][1] - segs[k][0] for k in chorus_set) > 0.5 * vocal_bars:
        chorus_set.discard(min(chorus_set, key=lambda k: lift[k]))

    first_chorus = min(chorus_set) if chorus_set else n
    second_chorus = sorted(chorus_set)[1] if len(chorus_set) > 1 else n
    verses = [k for k in vocal_idx if k not in chorus_set and k < first_chorus]
    for k in vocal_idx:
        if k in chorus_set:
            labels[k] = "Refrão"
        elif k + 1 in chorus_set and k > vocal_idx[0] and segs[k][1] - segs[k][0] <= 8 and labels[k - 1] != "Pré-refrão":
            labels[k] = "Pré-refrão"
        elif k > second_chorus and verses and max(sim[k, v] for v in verses) < 0.7:
            labels[k] = "Ponte"
        else:
            labels[k] = "Verso"
    # Instrumental parts in the middle: a solo if the band is going strong, an interlude otherwise.
    for k in range(i, j + 1):
        if not labels[k]:
            labels[k] = "Solo" if seg_energy[k] > np.median(seg_energy) - 1.0 else "Interlúdio"
    return labels
