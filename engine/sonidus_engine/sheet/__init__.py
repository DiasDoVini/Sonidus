"""MIDI -> Partitura: readable sheet music (MusicXML) from the MIDI files Sonidus makes, or any .mid.

    python -m sonidus_engine.cli midi2sheet "Song - Piano.mid"
    python -m sonidus_engine.cli midi2sheet "Song - Drums.mid" --opt "parts=Song - Bass.mid;Song - Piano.mid"

Options: title, instrument (auto | piano | bass | guitar | drums | vocals), quantize (auto | 16 | 8),
parts (more .mid files: one score with every part), bpm, time_signature (auto | 4/4 | 3/4 | 6/8 | 12/8),
key (auto | e.g. "F#m"), pedal (piano sustain marks).
"""

import logging
import math
from dataclasses import dataclass
from pathlib import Path

from .. import audio_utils
from ..i18n import t
from ..jobs import JobContext
from . import grid as gridmod
from . import midi_in, musicxml, notation, pitch, quantize

log = logging.getLogger("sonidus.sheet")


@dataclass
class Instrument:
    kind: str
    name: str      # part name on the score
    abbrev: str
    program: int
    sound: str


INSTRUMENTS = {
    "piano": Instrument("piano", t("Piano"), t("Pno."), 0, "keyboard.piano"),
    "keys": Instrument("piano", t("Keys"), t("Kbd."), 4, "keyboard.piano.electric"),
    "bass": Instrument("bass", t("Bass"), t("Bs."), 33, "pluck.bass.electric"),
    "guitar": Instrument("guitar", t("Electric guitar"), t("Gtr."), 27, "pluck.guitar.electric"),
    "acoustic": Instrument("guitar", t("Acoustic guitar"), t("Ac. Gtr."), 25, "pluck.guitar.acoustic"),
    "vocals": Instrument("melody", t("Vocals"), t("Vox"), 53, "voice.vocals"),
    "melody": Instrument("melody", t("Melody"), t("Mel."), 73, "wind.flutes.flute"),
    "drums": Instrument("drums", t("Drums"), t("Dr."), 0, "drum.group.set"),
}
ORDER = {"melody": 0, "guitar": 1, "piano": 2, "bass": 3, "drums": 4}

_NAME_HINTS = [
    ("drums", ("drum", "bateria", "kit")),
    ("bass", ("bass", "baixo", "contrabaixo")),
    ("acoustic", ("acoustic", "violão", "violao", "nylon")),
    ("guitar", ("guitar", "guitarra", "gtr")),
    ("vocals", ("vocal", "voz", "voice", "vox", "lead", "melod", "sing")),
    ("piano", ("piano", "pno")),
    ("keys", ("keys", "teclado", "synth", "organ", "órgão", "orgao", "rhodes", "pad", "other")),
]


def _label(path: Path) -> str:
    """"Song - Piano.mid" -> "Piano"."""
    stem = path.stem
    return stem.rsplit(" - ", 1)[1] if " - " in stem else stem


def _base(path: Path) -> str:
    stem = path.stem
    return stem.rsplit(" - ", 1)[0] if " - " in stem else stem


def detect_instrument(data: midi_in.MidiData, requested: str | None = None) -> str:
    if requested and requested != "auto":
        return {"keys": "keys", "voice": "vocals", "guitarra": "guitar"}.get(requested, requested)
    if data.is_drums:
        return "drums"
    text = " ".join([_label(data.path)] + data.names).lower()
    for inst, words in _NAME_HINTS:
        if any(w in text for w in words):
            return inst
    if data.program is not None:
        if 32 <= data.program <= 39:
            return "bass"
        if 24 <= data.program <= 31:
            return "guitar"
        if 52 <= data.program <= 54:
            return "vocals"
    notes = data.notes
    pitches = sorted(n.pitch for n in notes)
    median = pitches[len(pitches) // 2] if pitches else 60
    overlap = sum(1 for a, b in zip(notes, notes[1:]) if b.start < a.end - 0.05) / max(1, len(notes) - 1)
    if median < 50 and overlap < 0.2:
        return "bass"
    if overlap < 0.15:
        return "melody"
    return "piano"


def _song_siblings(paths: list[Path]) -> list[tuple[midi_in.MidiData, str]]:
    """The other transcriptions of the same song ("Song - Drums.mid" next to "Song - Piano.mid"): the beat grid,
    the meter and bar 1 come from all of them, so every part of a song gets the same bar numbers."""
    first = paths[0]
    if " - " not in first.stem:
        return []
    base = _base(first)
    seen = {p.resolve() for p in paths}
    out = []
    for sib in sorted(first.parent.glob("*.mid")):
        if sib.resolve() in seen or _base(sib) != base:
            continue
        try:
            d = midi_in.read(sib)
        except Exception:
            log.warning("Could not read %s", sib.name)
            continue
        if d.notes and not midi_in.is_quantized(d):
            out.append((d, INSTRUMENTS[detect_instrument(d)].kind))
    return out


def _title(path: Path, opts: dict) -> tuple[str, str]:
    """(title, composer). Our files are named "Title - Artist - Instrument"."""
    if opts.get("title"):
        return str(opts["title"]).strip(), str(opts.get("composer") or "").strip()
    base = _base(path) if " - " in path.stem else path.stem
    if " - " in base:
        title, artist = base.split(" - ", 1)
        return title.strip(), artist.strip()
    return base.strip(), ""


def _pedal_marks(data: midi_in.MidiData, g: gridmod.Grid, bar_end: int) -> list[tuple[int, str]]:
    """Sustain pedal on a half-beat grid; presses shorter than a beat are dropped (they only clutter the page)."""
    half = g.pulse_ticks // 2
    spans = []
    down_at = None
    for sec, q, down in data.pedal:
        t = int(round((g.pos(sec, q) - g.bar0) * 2)) * half
        if down and down_at is None:
            down_at = t
        elif not down and down_at is not None:
            if t - down_at >= g.pulse_ticks:
                spans.append((max(down_at, 0), min(t, bar_end)))
            down_at = None
    marks = []
    for s, e in spans:
        if marks and marks[-1][0] == s and marks[-1][1] == "stop":
            pass
        marks.append((s, "start"))
        marks.append((e, "stop"))
    return marks


def build_score(paths: list[Path], opts: dict, ctx: JobContext | None = None):
    """Reads the MIDI files and lays out the score. Returns (ScoreInfo, [PartOut], summary dict)."""
    def stage(msg, a, b):
        if ctx:
            ctx.stage(msg, a, b)

    stage(t("Reading the MIDI"), 0.0, 0.1)
    datas = [midi_in.read(p) for p in paths]
    datas = [d for d in datas if d.notes]
    if not datas:
        raise ValueError(t("The MIDI has no notes"))
    insts = [detect_instrument(d, opts.get("instrument") if i == 0 else None) for i, d in enumerate(datas)]
    kinds = [INSTRUMENTS[i].kind for i in insts]

    stage(t("Finding the tempo, time signature and downbeat"), 0.1, 0.4)
    context = list(zip(datas, kinds))
    if opts.get("song_context", True) and not midi_in.is_quantized(datas[0]):
        context += _song_siblings(paths)
    grid_src = next(((d, k) for d, k in context if k == "drums"), None)
    if grid_src:
        log.info("Grid taken from the drums: %s", grid_src[0].path.name)
    bpm = float(opts.get("bpm") or 0) or None
    g = gridmod.estimate(context, grid_src, bpm, opts.get("time_signature"))

    stage(t("Quantizing"), 0.4, 0.6)
    quant = str(opts.get("quantize", "auto"))
    qparts = []
    division: dict[int, int] = {}
    for d, k in zip(datas, kinds):
        q = quantize.dedupe(quantize.quantize(d.notes, g, quant))
        q = [n for n in q if n.end > 0]
        for n in q:
            n.start = max(n.start, 0)
        qparts.append(q)

    # One subdivision per beat for the whole score (all parts read the same rhythm grid).
    def beat_division(qnotes_all):
        div: dict[int, int] = {}
        pt = g.pulse_ticks
        for qn in qnotes_all:
            for t in (qn.start, qn.end):
                k, off = divmod(t, pt)
                if off == 0:
                    continue
                trip = (off % 3 != 0) if not g.compound else False
                cur = div.get(k, 1)
                if trip:
                    div[k] = 6 if off % 4 != 0 else max(cur if cur in (3, 6) else 3, 3)
                elif cur not in (3, 6):
                    div[k] = max(cur, 4 if off % 6 else 2)
        return div

    pitched = [n for q, k in zip(qparts, kinds) if k != "drums" for n in q]

    key = None
    if opts.get("key") and opts["key"] != "auto":
        key = pitch.parse_key(opts["key"])
    if key is None and pitched:
        key = pitch.key_from_song(paths[0])
    if key is None and pitched:
        # From every pitched part of the song (not only this file), so all its scores share one key signature.
        key = pitch.estimate_key([n for d, k in context if k != "drums" for n in d.notes] or pitched)

    stage(t("Writing the score"), 0.6, 0.9)
    last_tick = max(n.end for q in qparts for n in q)
    bar = g.bar_ticks
    n_bars = max(1, math.ceil(last_tick / bar))
    first_bar_start = (g.pulses_per_bar - g.pickup) * g.pulse_ticks if g.pickup else 0
    pt = g.pulse_ticks

    parts_out = []
    order = sorted(range(len(datas)), key=lambda i: (ORDER[kinds[i]], i))
    for idx, i in enumerate(order):
        d, inst_id, kind, q = datas[i], insts[i], kinds[i], qparts[i]
        inst = INSTRUMENTS[inst_id]
        meter = notation.Meter(pt, g.pulses_per_bar, g.compound, beat_division(q))
        pid = f"P{idx + 1}"
        if kind == "piano":
            rh, lh = notation.split_hands(q)
            v1, v2 = notation.Voice(1, 1), notation.Voice(2, 5)
            fill = pt  # pedal / legato playing: don't fill the page with tiny rests
            voices = [(v, notation.write_voice(meter, notation.chords(hand, fill_gap=fill, round_end=pt), n_bars,
                                               first_bar_start, v)) for hand, v in ((rh, v1), (lh, v2))]
            clefs = [("G", 2, 0), ("F", 4, 0)]
            p = musicxml.PartOut(pid, inst.name, inst.abbrev, kind, d.program if d.program is not None else inst.program,
                                 inst.sound, 2, clefs, 0, voices, key)
            if opts.get("pedal", True) and d.pedal:
                p.pedal = _pedal_marks(d, g, n_bars * bar)
        elif kind == "drums":
            hands = [n for n in q if n.pitch not in (35, 36, 44)]
            feet = [n for n in q if n.pitch in (35, 36, 44)]
            cap = notation.drum_cap(pt)
            # Hands stems up, feet stems down; a part with only one of them is written as a single voice.
            groups = [(hands, notation.Voice(1, 1, "up")), (feet, notation.Voice(1, 2, "down", secondary=True))]
            groups = [(ns, v) for ns, v in groups if ns]
            if len(groups) == 1:
                groups[0][1].number, groups[0][1].secondary = 1, False
            voices = [(v, notation.write_voice(meter, notation.chords(ns, fill_gap=0, cap=cap), n_bars,
                                               first_bar_start, v, drums=True)) for ns, v in groups]
            p = musicxml.PartOut(pid, inst.name, inst.abbrev, kind, 0, inst.sound, 1, [("percussion", 2, 0)], 0,
                                 voices, None, drum_ids=sorted({n.pitch for n in q}))
        else:
            v = notation.Voice(1, 1)
            if kind == "bass":
                ev = notation.chords(q, fill_gap=pt // 4, lowest_only=True)
                clefs, transpose = [("F", 4, 0)], -1
            elif kind == "guitar":
                ev = notation.chords(q, fill_gap=pt // 2, round_end=pt)
                clefs, transpose = [("G", 2, -1)], -1
            else:
                ev = notation.chords(q, fill_gap=pt // 4, highest_only=True)
                pitches_sorted = sorted(n.pitch for n in q)
                low_voice = pitches_sorted[len(pitches_sorted) // 2] < 57 if pitches_sorted else False
                clefs, transpose = ([("G", 2, -1)], -1) if low_voice else ([("G", 2, 0)], 0)
            voices = [(v, notation.write_voice(meter, ev, n_bars, first_bar_start, v))]
            p = musicxml.PartOut(pid, inst.name, inst.abbrev, kind, d.program if d.program is not None else inst.program,
                                 inst.sound, 1, clefs, transpose, voices, key)
        parts_out.append(p)

    if len(parts_out) == 1:
        parts_out[0].multirest = True

    title, composer = _title(paths[0], opts)
    info = musicxml.ScoreInfo(title, composer, g.time_signature, g.compound, g.bpm, g.swing, bar,
                              first_bar_start, n_bars)
    summary = {
        "bars": n_bars,
        "time_signature": f"{g.time_signature[0]}/{g.time_signature[1]}",
        "bpm": round(float(g.bpm), 1),
        "key": key.label() if key else None,
        "key_pt": key.label_loc() if key else None,  # key name in the current language (JSON key kept)
        "pickup": int(g.pickup),
        "swing": bool(g.swing),
        "steady": bool(g.steady),
        "parts": [p.name for p in parts_out],
    }
    return info, parts_out, summary


def midi_to_sheet(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    if src.suffix.lower() not in (".mid", ".midi"):
        raise ValueError(t("Choose a .mid file"))
    opts = job.options
    parts = opts.get("parts") or []
    if isinstance(parts, str):  # CLI: --opt "parts=Song - Drums.mid;Song - Bass.mid"
        parts = [p.strip() for p in parts.split(";")]
    extra = [Path(p) if Path(p).is_absolute() or Path(p).exists() else src.parent / p for p in parts if p]
    extra = [p for p in extra if p != src]
    missing = [p for p in extra if not p.exists()]
    if missing:
        raise FileNotFoundError(t("File not found: {src}", src=missing[0]))
    paths = [src] + extra

    info, parts, summary = build_score(paths, opts, ctx)

    if job.output_dir:
        out_dir = Path(job.output_dir)
        out_dir.mkdir(parents=True, exist_ok=True)
    else:
        out_dir = src.parent
    name = f"{_base(src)} - Partitura" if extra else src.stem
    out = out_dir / f"{audio_utils.safe_name(name)}.musicxml"
    musicxml.write(out, info, parts)  # same name every time: converting again replaces the previous score

    label = t("Score") if extra else t("Score {part}", part=parts[0].name)
    ctx.add_output("score", t("{label} ({bars} bars, {ts}{key})", label=label, bars=summary["bars"],
                              ts=summary["time_signature"], key=", " + summary["key"] if summary["key"] else ""),
                   str(out))
    ctx.note = (f"{summary['time_signature']}, {summary['bpm']:.0f} BPM"
                + (f", {summary['key_pt']}" if summary["key_pt"] else ""))
    job.options = {**opts, "summary": summary}
