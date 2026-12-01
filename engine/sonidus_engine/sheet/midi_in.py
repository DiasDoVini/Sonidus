"""Reads a MIDI file into plain note lists (seconds and ticks), plus what it says about itself."""

from dataclasses import dataclass, field
from pathlib import Path

import mido


@dataclass
class MNote:
    start: float      # seconds
    end: float
    pitch: int
    velocity: int
    channel: int
    start_q: float    # position in quarter notes (from the file's ticks)
    end_q: float


@dataclass
class MidiData:
    path: Path
    notes: list[MNote]
    pedal: list[tuple[float, float, bool]]  # (seconds, quarters, down) sustain changes
    bpm: float                               # first tempo in the file
    tempo_changes: int
    time_signature: tuple[int, int] | None   # first one, if any
    name: str                                # first track name
    program: int | None
    is_drums: bool
    length: float = 0.0
    names: list[str] = field(default_factory=list)


def read(path: Path) -> MidiData:
    mid = mido.MidiFile(str(path))
    tpb = mid.ticks_per_beat

    # Merge all tracks into one timeline: tempo changes in track 0 apply to all of them (type 1 files).
    events = []
    for ti, track in enumerate(mid.tracks):
        tick = 0
        for msg in track:
            tick += msg.time
            events.append((tick, ti, msg))
    events.sort(key=lambda e: e[0])

    tempo = 500000
    first_bpm = None
    tempo_changes = 0
    ts = None
    names: list[str] = []
    program = None
    sec = 0.0
    last_tick = 0
    open_notes: dict[tuple[int, int], list[tuple[float, float, int]]] = {}
    notes: list[MNote] = []
    pedal: list[tuple[float, float, bool]] = []
    pedal_down: dict[int, bool] = {}

    for tick, _ti, msg in events:
        sec += mido.tick2second(tick - last_tick, tpb, tempo)
        last_tick = tick
        q = tick / tpb
        if msg.type == "set_tempo":
            if first_bpm is None:
                first_bpm = mido.tempo2bpm(msg.tempo)
            elif msg.tempo != tempo:
                tempo_changes += 1
            tempo = msg.tempo
        elif msg.type == "time_signature" and ts is None:
            ts = (msg.numerator, msg.denominator)
        elif msg.type == "track_name" and msg.name.strip():
            names.append(msg.name.strip())
        elif msg.type == "program_change" and program is None and msg.channel != 9:
            program = msg.program
        elif msg.type == "note_on" and msg.velocity > 0:
            open_notes.setdefault((msg.channel, msg.note), []).append((sec, q, msg.velocity))
        elif msg.type in ("note_off", "note_on"):
            stack = open_notes.get((msg.channel, msg.note))
            if stack:
                s, sq, v = stack.pop(0)
                notes.append(MNote(s, max(sec, s), msg.note, v, msg.channel, sq, max(q, sq)))
        elif msg.type == "control_change" and msg.control == 64:
            down = msg.value >= 64
            if pedal_down.get(msg.channel) != down:
                pedal_down[msg.channel] = down
                pedal.append((sec, q, down))

    for (ch, pitch), stack in open_notes.items():  # never released: end at the end of the file
        for s, sq, v in stack:
            notes.append(MNote(s, max(sec, s + 0.1), pitch, v, ch, sq, max(q, sq + 0.25)))
    notes.sort(key=lambda n: (n.start, n.pitch))

    drum_notes = sum(1 for n in notes if n.channel == 9)
    return MidiData(
        path=path,
        notes=notes,
        pedal=pedal,
        bpm=first_bpm or 120.0,
        tempo_changes=tempo_changes,
        time_signature=ts,
        name=names[0] if names else path.stem,
        program=program,
        is_drums=bool(notes) and drum_notes > 0.5 * len(notes),
        length=sec,
        names=names,
    )


def is_quantized(data: MidiData) -> bool:
    """True for files written on a grid (a DAW export, a score): their ticks already are the rhythm.
    Our own transcriptions place notes at the real (unquantized) times, so they fail this test."""
    if len(data.notes) < 8:
        return True
    on_grid = 0
    for n in data.notes:
        q = n.start_q
        if min(abs(q * 4 - round(q * 4)), abs(q * 3 - round(q * 3))) < 0.04:
            on_grid += 1
    return on_grid / len(data.notes) > 0.9
