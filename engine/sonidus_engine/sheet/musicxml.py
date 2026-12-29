"""MusicXML 4.0 (partwise) writer for the measures built by notation.py."""

import datetime
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path

from ..i18n import t
from .notation import Seg, Voice
from .pitch import Key, spell

DIVISIONS = 12

# GM drum note -> (display step, display octave, notehead, name, open hi-hat mark)
DRUMS = {
    35: ("F", 4, None, t("Kick")), 36: ("F", 4, None, t("Kick")),
    37: ("C", 5, "x", t("Rim")), 38: ("C", 5, None, t("Snare")), 40: ("C", 5, None, t("Snare")), 39: ("C", 5, "x", t("Claps")),
    41: ("G", 4, None, t("Floor tom")), 43: ("A", 4, None, t("Floor tom")),
    45: ("D", 5, None, t("Tom 2")), 47: ("D", 5, None, t("Tom 2")),
    48: ("E", 5, None, t("Tom 1")), 50: ("E", 5, None, t("Tom 1")),
    42: ("G", 5, "x", t("Hi-hat")), 46: ("G", 5, "x", t("Open hi-hat")), 44: ("D", 4, "x", t("Pedal hi-hat")),
    49: ("A", 5, "x", t("Crash")), 57: ("A", 5, "x", t("Crash")), 52: ("A", 5, "x", t("China")),
    55: ("A", 5, "x", t("Splash")), 51: ("F", 5, "x", t("Ride")), 59: ("F", 5, "x", t("Ride")),
    53: ("F", 5, "diamond", t("Ride bell")), 56: ("E", 5, "triangle", t("Cowbell")), 54: ("F", 5, "triangle", t("Tambourine")),
}
OPEN_HIHAT = 46
DRUM_DEFAULT = ("C", 5, "x", t("Percussion"))

ACCIDENTAL = {-2: "flat-flat", -1: "flat", 0: "natural", 1: "sharp", 2: "double-sharp"}
SHARP_ORDER = "FCGDAEB"


@dataclass
class PartOut:
    id: str
    name: str
    abbrev: str
    kind: str                     # piano | bass | guitar | melody | drums
    program: int                  # GM program (0-based)
    sound: str                    # MusicXML instrument-sound id
    staves: int
    clefs: list[tuple[str, int, int]]  # per staff: (sign, line, clef-octave-change)
    transpose_octave: int         # written an octave above sounding (bass, guitar)
    voices: list[tuple[Voice, list[list[Seg]]]]
    key: Key | None               # None: unpitched
    pedal: list[tuple[int, str]] = field(default_factory=list)  # (global tick, "start"/"stop")
    multirest: bool = False
    drum_ids: list[int] = field(default_factory=list)


@dataclass
class ScoreInfo:
    title: str
    composer: str
    time_signature: tuple[int, int]
    compound: bool
    bpm: float
    swing: bool
    bar_ticks: int
    first_bar_start: int          # > 0 when bar 0 is an anacrusis
    n_bars: int


def _sub(parent, tag, text=None, **attrs):
    el = ET.SubElement(parent, tag, {k.replace("_", "-"): str(v) for k, v in attrs.items()})
    if text is not None:
        el.text = str(text)
    return el


def _key_alter(key: Key, step: str) -> int:
    if key.fifths > 0:
        return 1 if step in SHARP_ORDER[: key.fifths] else 0
    if key.fifths < 0:
        return -1 if step in SHARP_ORDER[::-1][: -key.fifths] else 0
    return 0


def write(path: Path, info: ScoreInfo, parts: list[PartOut]) -> None:
    root = ET.Element("score-partwise", version="4.0")
    work = _sub(root, "work")
    _sub(work, "work-title", info.title)
    _sub(root, "movement-title", info.title)
    ident = _sub(root, "identification")
    if info.composer:
        _sub(ident, "creator", info.composer, type="composer")
    enc = _sub(ident, "encoding")
    _sub(enc, "software", "Sonidus")
    _sub(enc, "encoding-date", datetime.date.today().isoformat())

    plist = _sub(root, "part-list")
    for p in parts:
        sp = _sub(plist, "score-part", id=p.id)
        _sub(sp, "part-name", p.name)
        _sub(sp, "part-abbreviation", p.abbrev)
        if p.kind == "drums":
            for d in p.drum_ids:
                si = _sub(sp, "score-instrument", id=f"{p.id}-I{d + 1}")
                _sub(si, "instrument-name", DRUMS.get(d, DRUM_DEFAULT)[3])
            for d in p.drum_ids:
                mi = _sub(sp, "midi-instrument", id=f"{p.id}-I{d + 1}")
                _sub(mi, "midi-channel", 10)
                _sub(mi, "midi-unpitched", d + 1)
        else:
            si = _sub(sp, "score-instrument", id=f"{p.id}-I1")
            _sub(si, "instrument-name", p.name)
            _sub(si, "instrument-sound", p.sound)
            mi = _sub(sp, "midi-instrument", id=f"{p.id}-I1")
            _sub(mi, "midi-channel", parts.index(p) % 9 + 1)
            _sub(mi, "midi-program", p.program + 1)

    for pi, p in enumerate(parts):
        _write_part(root, info, p, first_part=pi == 0)

    ET.indent(root, space=" ")
    xml = ET.tostring(root, encoding="unicode")
    path.write_text(
        '<?xml version="1.0" encoding="UTF-8" standalone="no"?>\n'
        '<!DOCTYPE score-partwise PUBLIC "-//Recordare//DTD MusicXML 4.0 Partwise//EN" '
        '"http://www.musicxml.org/dtds/partwise.dtd">\n' + xml + "\n",
        encoding="utf-8",
    )


def _empty_bars(p: PartOut, n_bars: int) -> list[bool]:
    out = []
    for b in range(n_bars):
        empty = True
        for _voice, bars in p.voices:
            if any(s.pitches for s in bars[b]):
                empty = False
                break
        out.append(empty)
    return out


def _write_part(root, info: ScoreInfo, p: PartOut, first_part: bool) -> None:
    part = _sub(root, "part", id=p.id)
    pickup = info.first_bar_start > 0
    empty = _empty_bars(p, info.n_bars)

    # Multi-bar rests (only in single-part scores: in a full score every part must show its bars).
    rest_runs: dict[int, int] = {}
    if p.multirest:
        b = 1 if pickup else 0
        while b < info.n_bars:
            if empty[b]:
                e = b
                while e + 1 < info.n_bars and empty[e + 1]:
                    e += 1
                if e > b:
                    rest_runs[b] = e - b + 1
                b = e + 1
            else:
                b += 1

    pedal_by_bar: dict[int, list[tuple[int, str]]] = {}
    for tick, kind in p.pedal:
        pedal_by_bar.setdefault(tick // info.bar_ticks, []).append((tick % info.bar_ticks, kind))

    for b in range(info.n_bars):
        number = b if pickup else b + 1
        m = _sub(part, "measure", number=number)
        if pickup and b == 0:
            m.set("implicit", "yes")
        mstart = info.first_bar_start if b == 0 else 0
        mlen = info.bar_ticks - mstart

        if b == 0 or b in rest_runs:
            attrs = _sub(m, "attributes")
            if b == 0:
                _sub(attrs, "divisions", DIVISIONS)
                k = _sub(attrs, "key")
                if p.key is None:
                    k.set("print-object", "no")
                _sub(k, "fifths", p.key.fifths if p.key else 0)
                if p.key:
                    _sub(k, "mode", "minor" if p.key.minor else "major")
                t = _sub(attrs, "time")
                _sub(t, "beats", info.time_signature[0])
                _sub(t, "beat-type", info.time_signature[1])
                if p.staves > 1:
                    _sub(attrs, "staves", p.staves)
                for si, (sign, line, octave) in enumerate(p.clefs):
                    c = _sub(attrs, "clef", **({"number": si + 1} if p.staves > 1 else {}))
                    _sub(c, "sign", sign)
                    if sign != "percussion":
                        _sub(c, "line", line)
                    if octave:
                        _sub(c, "clef-octave-change", octave)
                if p.transpose_octave:
                    tr = _sub(attrs, "transpose")
                    _sub(tr, "diatonic", 0)
                    _sub(tr, "chromatic", 0)
                    _sub(tr, "octave-change", p.transpose_octave)
            if b in rest_runs:
                ms = _sub(attrs, "measure-style")
                _sub(ms, "multiple-rest", rest_runs[b])

        if first_part and b == 0:
            _tempo(m, info)

        written = 0
        for voice, bars in p.voices:
            segs = bars[b]
            if not segs:
                continue
            if written:
                bk = _sub(m, "backup")
                _sub(bk, "duration", mlen)
            _write_segs(m, p, voice, segs, mstart, pedal_by_bar.get(b, []) if voice.staff == p.staves else [])
            written += 1


def _tempo(m, info: ScoreInfo) -> None:
    d = _sub(m, "direction", placement="above")
    dt = _sub(d, "direction-type")
    met = _sub(dt, "metronome", parentheses="no")
    _sub(met, "beat-unit", "quarter")
    if info.compound:
        _sub(met, "beat-unit-dot")
    _sub(met, "per-minute", int(round(info.bpm)))
    _sub(d, "sound", tempo=round(info.bpm * (1.5 if info.compound else 1.0), 2))
    if info.swing:
        d2 = _sub(m, "direction", placement="above")
        dt2 = _sub(d2, "direction-type")
        _sub(dt2, "words", "Swing")
        snd = _sub(d2, "sound")
        sw = _sub(snd, "swing")
        _sub(sw, "first", 2)
        _sub(sw, "second", 1)
        _sub(sw, "swing-type", "eighth")


def _write_segs(m, p: PartOut, voice: Voice, segs: list[Seg], mstart: int, pedals: list[tuple[int, str]]) -> None:
    state: dict[tuple[str, int], int] = {}
    pedals = sorted(pedals)
    pi = 0
    for seg in segs:
        # Pedal marks that fall inside this note go right before it, shifted by an offset.
        while pi < len(pedals) and pedals[pi][0] < seg.start + seg.dur:
            tick, kind = pedals[pi]
            d = _sub(m, "direction", placement="below")
            dt = _sub(d, "direction-type")
            _sub(dt, "pedal", type=kind, line="no", sign="yes")
            if tick > seg.start:
                _sub(d, "offset", tick - seg.start)
            if p.staves > 1:
                _sub(d, "staff", voice.staff)
            pi += 1

        if not seg.pitches:
            _note(m, p, voice, seg, None, False, state)
            continue
        pitches = seg.pitches
        if p.kind == "drums":
            seen = set()
            uniq = []
            for d in pitches:
                pos = DRUMS.get(d, DRUM_DEFAULT)[:2]
                if pos not in seen:
                    seen.add(pos)
                    uniq.append(d)
            pitches = uniq
        for i, pitch in enumerate(sorted(pitches)):
            _note(m, p, voice, seg, pitch, i > 0, state)


def _note(m, p: PartOut, voice: Voice, seg: Seg, pitch: int | None, chord: bool, state) -> None:
    n = _sub(m, "note")
    if pitch is not None:
        n.set("dynamics", f"{seg.velocity / 0.9:.0f}")
    if chord:
        _sub(n, "chord")
    accidental = None
    if pitch is None:
        r = _sub(n, "rest")
        if seg.measure_rest:
            r.set("measure", "yes")
    elif p.kind == "drums":
        step, octave, _head, _name = DRUMS.get(pitch, DRUM_DEFAULT)
        u = _sub(n, "unpitched")
        _sub(u, "display-step", step)
        _sub(u, "display-octave", octave)
    else:
        written = pitch - 12 * p.transpose_octave
        step, alter, octave = spell(written, p.key)
        pe = _sub(n, "pitch")
        _sub(pe, "step", step)
        if alter:
            _sub(pe, "alter", alter)
        _sub(pe, "octave", octave)
        if not seg.tie_stop:
            cur = state.get((step, octave), _key_alter(p.key, step))
            if cur != alter:
                accidental = ACCIDENTAL[alter]
            state[(step, octave)] = alter
    _sub(n, "duration", seg.dur)
    if pitch is not None:
        if seg.tie_stop:
            _sub(n, "tie", type="stop")
        if seg.tie_start:
            _sub(n, "tie", type="start")
    if pitch is not None and p.kind == "drums":
        _sub(n, "instrument", id=f"{p.id}-I{pitch + 1}")
    _sub(n, "voice", voice.number)
    if not seg.measure_rest:
        _sub(n, "type", seg.type)
        for _ in range(seg.dots):
            _sub(n, "dot")
    if accidental:
        _sub(n, "accidental", accidental)
    if seg.tuplet:
        tm = _sub(n, "time-modification")
        _sub(tm, "actual-notes", seg.tuplet[0])
        _sub(tm, "normal-notes", seg.tuplet[1])
        if seg.tuplet[0] == 6:
            _sub(tm, "normal-type", "16th")
    if pitch is not None and voice.stem:
        _sub(n, "stem", voice.stem)
    if pitch is not None and p.kind == "drums":
        head = DRUMS.get(pitch, DRUM_DEFAULT)[2]
        if head:
            _sub(n, "notehead", head)
    if p.staves > 1:
        _sub(n, "staff", voice.staff)
    if not chord:
        for lvl in sorted(seg.beams):
            _sub(n, "beam", seg.beams[lvl], number=lvl)

    notations = []
    if pitch is not None and seg.tie_stop:
        notations.append(("tied", {"type": "stop"}))
    if pitch is not None and seg.tie_start:
        notations.append(("tied", {"type": "start"}))
    if not chord:
        for mark in seg.tuplet_mark:
            notations.append(("tuplet", {"type": mark, "bracket": "yes" if mark == "start" else None}))
    if pitch == OPEN_HIHAT and p.kind == "drums":
        notations.append(("open", {}))
    if notations:
        nt = _sub(n, "notations")
        tech = None
        for tag, attrs in notations:
            attrs = {k: v for k, v in attrs.items() if v is not None}
            if tag == "open":
                if tech is None:
                    tech = _sub(nt, "technical")
                _sub(tech, "open")
            else:
                _sub(nt, tag, **attrs)
