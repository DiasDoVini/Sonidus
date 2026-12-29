"""Pitched track (keys, bass, guitar, other, vocals) -> MIDI (notes with duration and velocity).

Pipeline: (optional) pull the instrument out of a full mix with the 6-stem BS-Roformer -> transcribe:
  * keys, "piano" model: Transkun 2 (MIT) — piano transcription with velocity and sustain/soft pedal;
  * keys, "generic" model, and bass: Basic Pitch (Apache-2.0, vendored ONNX) — instrument-agnostic, so it also
    copes with organ, synths and electric piano; for bass the notes are reduced to one line afterwards;
  * guitar and "other" (synths, pads, strings): Basic Pitch too, with strums gathered into chords, overtones pruned
    and the number of simultaneous notes capped (see polyphony.py);
  * vocals (lead or backing): a monophonic melody from frame-level pitch tracking (pYIN), see melody.py.
-> one MIDI file at the project tempo, so it lines up with the stems in Live.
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
from .separation import MODEL_6STEM, STEM_LABELS, pool

log = logging.getLogger("sonidus.notes")


@dataclass
class Instrument:
    id: str
    label: str         # used in file names: "<song> - Piano.mid"
    stem: str          # what to take from the 6-stem separation when the input is a full song
    program: int       # General MIDI program written into the file
    min_freq: float    # Basic Pitch search range (Hz)
    max_freq: float
    min_note_len: float  # seconds


INSTRUMENTS = {
    "keys": Instrument("keys", "Piano", "piano", 0, 27.5, 4200.0, 0.06),
    "bass": Instrument("bass", "Bass", "bass", 33, 28.0, 650.0, 0.07),
    # Standard tuning E2 up to the 24th fret of the high E (E6), a little margin for drop tunings.
    "guitar": Instrument("guitar", "Guitar", "guitar", 25, 70.0, 1400.0, 0.05),
    "other": Instrument("other", "Other", "other", 89, 27.5, 4200.0, 0.06),
    # Lead or backing vocals: a melody line. min/max_freq are only informative here (melody.py has its own range).
    "vocals": Instrument("vocals", "Vocals", "vocals", 53, 65.0, 1100.0, 0.09),
}

# Stage text when the instrument has to be isolated from a full song first.
_ISOLATING = {"keys": "the keys", "bass": "the bass", "guitar": "the guitar", "other": "the other instruments",
              "vocals": "the voice"}  # English source texts, translated with t() when shown
# How many notes the instrument can sound at once; extra ones are the weakest (bleed, overtones) and go.
MAX_VOICES = {"guitar": 6, "other": 10}


@dataclass
class Note:
    start: float
    end: float
    pitch: int
    velocity: int
    amplitude: float = 0.0  # model confidence (Basic Pitch), used to pick between conflicting notes


@dataclass
class Control:
    time: float
    number: int  # 64 = sustain, 67 = soft pedal
    value: int


def _lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


# -- Transkun (piano) ---------------------------------------------------------------------------------------------

_transkun = None


def _load_transkun():
    global _transkun
    if _transkun is None:
        import importlib.resources

        import moduleconf
        import torch

        pretrained = importlib.resources.files("transkun") / "pretrained"
        conf_manager = moduleconf.parseFromFile(str(pretrained / "2.0.conf"))
        TransKun = conf_manager["Model"].module.TransKun
        conf = conf_manager["Model"].config
        device = "cuda" if torch.cuda.is_available() else "cpu"
        model = TransKun(conf=conf).to(device)
        checkpoint = torch.load(str(pretrained / "2.0.pt"), map_location=device, weights_only=False)
        state = checkpoint.get("best_state_dict", checkpoint.get("state_dict"))
        model.load_state_dict(state, strict=False)
        model.eval()
        _transkun = (model, device)
    return _transkun


def transcribe_piano(stereo: np.ndarray, sr: int, sensitivity: float, ctx: JobContext | None = None
                     ) -> tuple[list[Note], list[Control]]:
    """`stereo`: (channels, frames). Returns notes and pedal events."""
    import torch

    model, device = _load_transkun()
    if sr != model.fs:
        stereo = audio_utils.resample(stereo, sr, model.fs)
    if stereo.shape[0] == 1:
        stereo = stereo.repeat(2, axis=0)
    x = torch.from_numpy(np.ascontiguousarray(stereo[:2].T)).to(device)
    with torch.no_grad():
        events = model.transcribe(x)

    # Separated stems carry a little of the other instruments; their "notes" come out very soft.
    min_velocity = _lerp(30.0, 6.0, sensitivity)
    notes: list[Note] = []
    controls: list[Control] = []
    for e in events:
        if e.pitch < 0:  # pedals come as negative pitches: -64 sustain, -67 soft
            cc = -int(e.pitch)
            controls.append(Control(float(e.start), cc, 127))
            controls.append(Control(float(e.end), cc, 0))
            continue
        vel = int(round(float(e.velocity)))
        if vel < min_velocity or e.end - e.start < 0.02:
            continue
        notes.append(Note(float(e.start), float(e.end), int(e.pitch), int(np.clip(vel, 1, 127))))
    return notes, controls


# -- Basic Pitch (generic keys, bass, guitar, other) --------------------------------------------------------------

def transcribe_generic(mono: np.ndarray, sr: int, inst: Instrument, sensitivity: float,
                       report=None) -> list[Note]:
    from .vendor import basic_pitch as bp

    y = audio_utils.resample(mono[None, :], sr, bp.SAMPLE_RATE)[0]
    act = bp.run_inference(y, progress=report)
    events = bp.decode_notes(
        act,
        onset_thresh=_lerp(0.65, 0.35, sensitivity),
        frame_thresh=_lerp(0.40, 0.22, sensitivity),
        min_note_len_s=inst.min_note_len,
        min_freq=inst.min_freq,
        max_freq=inst.max_freq,
        melodia_trick=inst.id != "bass",  # on bass it mostly invents notes out of harmonics and bleed
    )
    notes = [Note(e.start, e.end, e.pitch, 0, e.amplitude) for e in events]
    if inst.id in MAX_VOICES:
        from . import polyphony

        n0 = len(notes)
        if inst.id == "guitar":
            notes = polyphony.align_strums(notes)
        notes = polyphony.prune_overtones(notes)
        notes = polyphony.limit_polyphony(notes, MAX_VOICES[inst.id])
        log.info("%s: %d -> %d notes after polyphonic cleanup", inst.label, n0, len(notes))
    notes = _gate_silence(notes, mono, sr, sensitivity)
    if inst.id in MAX_VOICES:
        # A held chord the model split in pieces (same pitch back to back, no new strum): one note per pitch.
        notes = merge_fragments(sorted(notes, key=lambda n: (n.pitch, n.start)), mono, sr, sensitivity)
        notes.sort(key=lambda n: (n.start, n.pitch))
    _velocities_from_audio(notes, mono, sr)
    return notes


def transcribe_melody(mono: np.ndarray, sr: int, inst: Instrument, sensitivity: float, report=None) -> list[Note]:
    """Vocals: one note at a time from pitch tracking (copes with vibrato, scoops and glides). pYIN gives the pitch;
    Basic Pitch's note activations confirm the sung frames pYIN wasn't sure about."""
    from . import melody
    from .vendor import basic_pitch as bp

    def part(lo: float, hi: float):
        return (lambda f: report(lo + (hi - lo) * f)) if report else None

    act = bp.run_inference(audio_utils.resample(mono[None, :], sr, bp.SAMPLE_RATE)[0], progress=part(0.0, 0.3))
    times, pitch, prob = melody.track_f0(mono, sr, report=part(0.3, 1.0))
    min_len = _lerp(inst.min_note_len * 1.4, inst.min_note_len * 0.75, sensitivity)
    spans = melody.pitch_to_notes(times, pitch, prob, mono, sr, sensitivity, min_len,
                                  support=melody.note_support(act.note, pitch))
    notes = [Note(s, e, p, 0, 1.0) for s, e, p in spans]
    _velocities_from_audio(notes, mono, sr)
    return notes


def _gate_silence(notes: list[Note], mono: np.ndarray, sr: int, sensitivity: float) -> list[Note]:
    """Basic Pitch normalizes its input, so it "hears" notes in the near-silence between phrases of a stem
    (separation residue, often -80 dB). Keep only notes where the stem is actually playing."""
    if not notes:
        return notes
    hop = 512
    rms_db = librosa.amplitude_to_db(librosa.feature.rms(y=mono, hop_length=hop)[0], ref=1.0)
    ref = float(np.percentile(rms_db, 95))
    floor = max(ref - _lerp(30.0, 45.0, sensitivity), -60.0)
    kept = []
    for n in notes:
        f0 = int(n.start * sr / hop)
        f1 = max(f0 + 1, int(min(n.end, n.start + 0.2) * sr / hop))
        if float(rms_db[f0:f1].max(initial=-200.0)) >= floor:
            kept.append(n)
    if len(kept) < len(notes):
        log.info("Dropped %d notes in silent passages", len(notes) - len(kept))
    return kept


def _velocities_from_audio(notes: list[Note], mono: np.ndarray, sr: int) -> None:
    """Basic Pitch has no velocity head: take the attack level from the audio, relative to the song's loud notes."""
    if not notes:
        return
    absy = np.abs(mono)
    levels = []
    for n in notes:
        s = int(n.start * sr)
        seg = absy[max(0, s - int(0.01 * sr)): s + int(0.06 * sr)]
        levels.append(20 * np.log10(max(float(seg.max()) if seg.size else 0.0, 1e-9)))
    levels = np.array(levels)
    top = np.sort(levels)[::-1][: max(3, len(levels) // 10)]
    ref = float(np.median(top))
    dyn_range = 30.0
    for n, lv in zip(notes, levels):
        rel = float(np.clip((lv - ref + dyn_range) / (dyn_range + 3.0), 0.0, 1.0))
        n.velocity = int(round(_lerp(20, 127, rel)))


def monophonic(notes: list[Note], min_len: float) -> list[Note]:
    """A bass line plays one note at a time: resolve chords the model hears (mostly harmonics) and overlaps."""
    if not notes:
        return []
    notes = sorted(notes, key=lambda n: (n.start, n.pitch))

    # Notes starting together: the fundamental is the lowest one, the rest are its overtones (octave, 12th...),
    # unless the low one is much weaker than the strongest (then it is bleed or a rumble, not the note).
    groups: list[list[Note]] = []
    for n in notes:
        if groups and n.start - groups[-1][0].start <= 0.05:
            groups[-1].append(n)
        else:
            groups.append([n])
    picked = []
    for g in groups:
        strongest = max(g, key=lambda n: n.amplitude)
        lowest = min(g, key=lambda n: n.pitch)
        best = lowest if lowest.amplitude >= 0.5 * strongest.amplitude else strongest
        best.end = max(n.end for n in g if n.pitch == best.pitch)
        picked.append(best)

    # A note sounding inside a longer, stronger one an octave (or a 12th / two octaves) below is its harmonic.
    kept = []
    for n in picked:
        harmonic = any(
            o is not n and o.start <= n.start + 0.03 and o.end >= n.end - 0.03
            and (n.pitch - o.pitch) in (12, 19, 24) and o.amplitude >= 0.6 * n.amplitude
            for o in picked
        )
        if not harmonic:
            kept.append(n)

    # Each note ends where the next one starts.
    out: list[Note] = []
    for n in kept:
        if out and out[-1].end > n.start:
            out[-1].end = n.start
            if out[-1].end - out[-1].start < min_len:
                out.pop()
        out.append(n)
    return [n for n in out if n.end - n.start >= min_len]


def merge_fragments(notes: list[Note], mono: np.ndarray, sr: int, sensitivity: float) -> list[Note]:
    """Joins a held note the model split in pieces (same pitch, back to back) unless the audio really re-attacks."""
    if len(notes) < 2:
        return notes
    hop = 256
    env = librosa.onset.onset_strength(y=mono, sr=sr, hop_length=hop)
    positive = env[env > 0]
    env = env / (np.percentile(positive, 99) + 1e-9) if positive.size else env
    reattack = _lerp(0.35, 0.15, sensitivity)

    def attack_at(t: float) -> float:
        f = int(t * sr / hop)
        w = max(1, int(0.02 * sr / hop))
        seg = env[max(0, f - w): f + w + 1]
        return float(seg.max()) if seg.size else 0.0

    out = [notes[0]]
    for n in notes[1:]:
        prev = out[-1]
        if n.pitch == prev.pitch and n.start - prev.end <= 0.04 and attack_at(n.start) < reattack:
            prev.end = max(prev.end, n.end)
            prev.amplitude = max(prev.amplitude, n.amplitude)
            continue
        out.append(n)
    return out


def no_same_pitch_overlap(notes: list[Note]) -> list[Note]:
    """Two notes of one pitch can't overlap in MIDI (the first note-off would cut the second)."""
    last: dict[int, Note] = {}
    for n in sorted(notes, key=lambda n: n.start):
        prev = last.get(n.pitch)
        if prev is not None and prev.end > n.start:
            prev.end = n.start
        last[n.pitch] = n
    return [n for n in notes if n.end - n.start > 0.01]


# -- tempo & MIDI -------------------------------------------------------------------------------------------------

def detect_bpm(candidates: list[Path]) -> float:
    """Tempo from the most rhythmic audio available (the song's Drums stem if there is one)."""
    for path in candidates:
        if path is None or not path.exists():
            continue
        try:
            y, sr = librosa.load(str(path), sr=22050, mono=True, duration=150)
            if np.max(np.abs(y)) < 1e-3:
                continue
            tempo, _ = librosa.beat.beat_track(y=y, sr=sr)
            bpm = float(np.atleast_1d(tempo)[0])
            if bpm > 0:
                log.info("BPM %.1f detected in %s", bpm, path.name)
                return bpm
        except Exception:
            log.exception("Failed to detect the BPM in %s", path)
    return 120.0


def write_midi(path: Path, notes: list[Note], controls: list[Control], bpm: float, name: str, program: int) -> None:
    tpb = 960
    mid = mido.MidiFile(ticks_per_beat=tpb)
    track = mido.MidiTrack()
    mid.tracks.append(track)
    track.append(mido.MetaMessage("track_name", name=name, time=0))
    track.append(mido.MetaMessage("set_tempo", tempo=mido.bpm2tempo(bpm), time=0))
    track.append(mido.MetaMessage("time_signature", numerator=4, denominator=4, time=0))
    track.append(mido.Message("program_change", channel=0, program=program, time=0))

    def tick(t: float) -> int:
        return int(round(max(t, 0.0) * bpm / 60.0 * tpb))

    # (tick, order, message): at the same tick, note-offs first, then pedal changes, then note-ons.
    events = []
    for n in notes:
        on, off = tick(n.start), max(tick(n.end), tick(n.start) + 1)
        events.append((on, 2, mido.Message("note_on", channel=0, note=n.pitch, velocity=n.velocity)))
        events.append((off, 0, mido.Message("note_off", channel=0, note=n.pitch, velocity=0)))
    for c in controls:
        events.append((tick(c.time), 1, mido.Message("control_change", channel=0, control=c.number, value=c.value)))
    events.sort(key=lambda e: (e[0], e[1]))

    last = 0
    for t, _, msg in events:
        track.append(msg.copy(time=t - last))
        last = t
    track.append(mido.MetaMessage("end_of_track", time=0))
    mid.save(str(path))


# -- task ---------------------------------------------------------------------------------------------------------

def _split_label(stem: str) -> tuple[str, str | None]:
    """"Song - Piano" -> ("Song", "Piano"): inputs are often our own stems."""
    for label in STEM_LABELS.values():
        suffix = f" - {label}"
        if stem.endswith(suffix):
            return stem[: -len(suffix)], label
    return stem, None


def notes_to_midi(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    opts = job.options
    inst = INSTRUMENTS.get(opts.get("instrument", "keys"))
    if inst is None:
        raise ValueError(t("Unknown instrument: {inst}", inst=opts.get("instrument")))
    model = opts.get("model", "piano") if inst.id == "keys" else "melody" if inst.id == "vocals" else "generic"
    sensitivity = float(np.clip(opts.get("sensitivity", 0.5), 0.0, 1.0))
    is_full_mix = opts.get("source", "stem") == "mix"
    pedal = opts.get("pedal", True)
    bpm = float(opts.get("bpm") or 0)

    from .tasks import output_folder

    out_dir = output_folder(job, src)
    work = WORK_DIR / job.id
    work.mkdir(parents=True, exist_ok=True)
    base, input_label = _split_label(audio_utils.safe_name(src.stem))
    label = inst.label if is_full_mix or input_label is None else input_label
    src_sr, src_frames = audio_utils.info(src)

    try:
        ctx.stage(t("Preparing audio"), 0.0, 0.03)
        data, _ = audio_utils.load(src, sr=MODEL_SAMPLE_RATE)
        if data.shape[0] == 1:
            data = data.repeat(2, axis=0)
        inp = work / "input.wav"
        sf.write(str(inp), data.T, MODEL_SAMPLE_RATE, subtype="FLOAT")

        stem_path = inp
        start = 0.03
        if is_full_mix:
            ctx.stage(t("Isolating {what} from the song", what=t(_ISOLATING[inst.id])), 0.03, 0.55)
            with progress.capture(ctx.report):
                stems = pool.run(MODEL_6STEM, inp, work)
            stem_path = stems[inst.stem]
            start = 0.55
            data, _ = audio_utils.load(stem_path, sr=MODEL_SAMPLE_RATE)

        controls: list[Control] = []
        if model == "piano":
            ctx.stage(t("Transcribing the notes (Transkun)"), start, 0.93)
            notes, controls = transcribe_piano(data, MODEL_SAMPLE_RATE, sensitivity)
            if not pedal:
                controls = []
        elif model == "melody":
            ctx.stage(t("Following the melody (pYIN + Basic Pitch)"), start, 0.93)
            notes = transcribe_melody(data.mean(axis=0), MODEL_SAMPLE_RATE, inst, sensitivity, report=ctx.report)
        else:
            ctx.stage(t("Transcribing the notes (Basic Pitch)"), start, 0.93)
            mono = data.mean(axis=0)
            notes = transcribe_generic(mono, MODEL_SAMPLE_RATE, inst, sensitivity, report=ctx.report)
            if inst.id == "bass":
                notes = monophonic(notes, inst.min_note_len)
                notes = merge_fragments(notes, mono, MODEL_SAMPLE_RATE, sensitivity)
        notes = no_same_pitch_overlap(notes)
        log.info("%s: %d notes, %d pedal events", label, len(notes), len(controls))

        ctx.stage(t("Writing MIDI"), 0.93, 1.0)
        if bpm <= 0:
            drums_sibling = src.with_name(f"{base} - Drums{src.suffix}") if input_label else None
            bpm = detect_bpm([drums_sibling, inp if is_full_mix else None, stem_path])

        midi_path = audio_utils.unique_path(out_dir / f"{base} - {label}.mid")
        write_midi(midi_path, notes, controls, bpm, f"{base} {label}", inst.program)
        ctx.add_output("midi", t("{label} MIDI ({n} notes, {bpm:.1f} BPM)", label=label, n=len(notes), bpm=bpm), str(midi_path))

        if is_full_mix:
            final = audio_utils.unique_path(out_dir / f"{base} - {label}.wav")
            audio_utils.conform(stem_path, src_sr, src_frames, subtype="FLOAT")
            shutil.move(str(stem_path), final)
            ctx.add_output("audio", label, str(final))
    finally:
        shutil.rmtree(work, ignore_errors=True)
