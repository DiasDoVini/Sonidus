"""Job "transpose": moves a stem, a MIDI file or a whole song to another key.

- Audio: pitch shift without changing the length (Signalsmith Stretch, MIT, via `python-stretch`). The output is
  sample-aligned with the input, so transposed stems stay in sync with each other and with the click.
- MIDI: every note moves by the interval (drum tracks and channel 10 stay put); the key signature follows.
- Song: every pitched stem and MIDI goes to a new folder "<song> (Key D)" ("<song> (Tom D)" in pt-BR), drums /
  click / guide are copied unchanged, and the BPM/key/chords analysis is rewritten in the new key (chords
  respelled: in D the bVI is Bb, not A#), so the new song is complete on its own in the library and the Studio.
  Kept for compatibility: the "Analise" / "Acordes" / "Guias" file names and the "Acordes" prefix read back here.
"""

from __future__ import annotations

import json
import logging
import shutil
from pathlib import Path

import numpy as np
import soundfile as sf

from . import audio_utils
from .config import DEFAULT_OUTPUT_DIR
from .i18n import t
from .jobs import JobContext

log = logging.getLogger(__name__)

DRUM_LABELS = {"Drums", "Kick", "Snare", "Toms", "Hi-Hat", "Ride", "Crash"}
UNPITCHED = {"Click", "Guia"}
# Above this frequency the shifter keeps the spectral envelope instead of moving it: sibilants and breath in a
# voice don't turn "chipmunk" (Signalsmith's tonality limit).
VOICE_TONALITY_HZ = 8000.0

_NOTE_PC = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def pitch_class(name: str) -> int | None:
    """"Bb" -> 10, "F#m7" -> 6 (only the root is read)."""
    if not name or name[0].upper() not in _NOTE_PC:
        return None
    pc = _NOTE_PC[name[0].upper()]
    for ch in name[1:3]:
        if ch == "#":
            pc += 1
        elif ch == "b":
            pc -= 1
        else:
            break
    return pc % 12


def key_name(tonic_pc: int, minor: bool) -> str:
    from .analysis import spell

    return spell(tonic_pc, tonic_pc, minor)


def shifted_key(key: str, mode: str, semitones: int) -> tuple[str, int] | None:
    """("A", "minor", +2) -> ("B", 11): the new key's name and tonic."""
    pc = pitch_class(key)
    if pc is None:
        return None
    tonic = (pc + semitones) % 12
    return key_name(tonic, mode == "minor"), tonic


def key_label(key: str, mode: str) -> str:
    return f"{key}{'m' if mode == 'minor' else ''}"


# -- audio ----------------------------------------------------------------------------------------------------------

def shift_audio(data: np.ndarray, sr: int, semitones: float, voice: bool = False) -> np.ndarray:
    """(channels, frames) float32 -> same shape, `semitones` higher (or lower), same length and timing."""
    import python_stretch as ps

    st = ps.Signalsmith.Stretch()
    st.preset(int(data.shape[0]), float(sr))
    st.setTransposeSemitones(float(semitones), VOICE_TONALITY_HZ / sr if voice else 0.0)
    out = st.process(np.ascontiguousarray(data, dtype=np.float32))
    if out.shape != data.shape:  # the wrapper keeps the length; guard against a future change
        fixed = np.zeros_like(data)
        n = min(out.shape[1], data.shape[1])
        fixed[:, :n] = out[:, :n]
        out = fixed
    return out


def _is_voice(label: str) -> bool:
    return "vocal" in label.lower() or label.lower() in ("voz", "vocals")


def transpose_audio_file(src: Path, dst: Path, semitones: int, label: str) -> None:
    data, sr = audio_utils.load(src)
    out = shift_audio(data, sr, semitones, voice=_is_voice(label))
    try:
        subtype = sf.info(str(src)).subtype
    except Exception:
        subtype = "PCM_24"
    if subtype not in ("PCM_16", "PCM_24", "PCM_32", "FLOAT", "DOUBLE"):
        subtype = "PCM_24"  # mp3/ogg sources become WAV
    peak = float(np.abs(out).max()) if out.size else 0.0
    if peak > 0.999 and subtype.startswith("PCM"):
        subtype = "FLOAT"  # the shift can add a little peak: keep it instead of clipping
    sf.write(str(dst), out.T, sr, subtype=subtype)


# -- MIDI -----------------------------------------------------------------------------------------------------------

def is_drum_midi(path: Path, label: str = "") -> bool:
    import mido

    if label in DRUM_LABELS:
        return True
    try:
        mid = mido.MidiFile(str(path))
    except Exception:
        return False
    channels = {m.channel for t in mid.tracks for m in t if m.type == "note_on"}
    return bool(channels) and channels <= {9}


def transpose_midi_file(src: Path, dst: Path, semitones: int) -> int:
    """Moves every pitched note; returns how many notes were moved. Notes that would leave 0..127 move an octave."""
    import mido

    mid = mido.MidiFile(str(src))
    moved = 0
    for track in mid.tracks:
        for i, msg in enumerate(track):
            if msg.type in ("note_on", "note_off", "polytouch") and msg.channel != 9:
                n = msg.note + semitones
                while n > 127:
                    n -= 12
                while n < 0:
                    n += 12
                track[i] = msg.copy(note=n)
                moved += msg.type == "note_on"
            elif msg.type == "key_signature":
                minor = msg.key.endswith("m")
                pc = pitch_class(msg.key)
                if pc is not None:
                    track[i] = msg.copy(key=key_label(key_name((pc + semitones) % 12, minor),
                                                      "minor" if minor else "major"))
    mid.save(str(dst))
    return moved


# -- chords / analysis ----------------------------------------------------------------------------------------------

def shift_chord(chord: dict, semitones: int, tonic: int | None, minor: bool) -> dict:
    from .analysis import SUFFIX, spell

    c = dict(chord)
    root = c.get("root")
    if c.get("label") == "N" or not root:
        return c
    root_pc = pitch_class(root)
    if root_pc is None:
        return c
    old_label = c.get("label", root)
    suffix = SUFFIX.get(c.get("quality"), old_label[len(root):].split("/")[0])
    new_root = spell(root_pc + semitones, tonic, minor)
    bass = c.get("bass")
    new_bass = spell(pitch_class(bass) + semitones, tonic, minor) if bass and pitch_class(bass) is not None else None
    c.update(root=new_root, bass=new_bass, label=new_root + suffix + (f"/{new_bass}" if new_bass else ""))
    return c


def _read_json(path: Path) -> dict:
    try:
        return json.loads(Path(path).read_text(encoding="utf-8"))
    except Exception:
        return {}


def _write_json(path: Path, data: dict) -> None:
    path.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")


# -- task -----------------------------------------------------------------------------------------------------------

def transpose(ctx: JobContext) -> None:
    job = ctx.job
    o = job.options
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    semitones = int(round(float(o.get("semitones", 0) or 0)))
    if semitones == 0 or abs(semitones) > 12:
        raise ValueError(t("Choose a transposition between -12 and +12 semitones (not zero)"))
    if o.get("song"):
        _transpose_song(ctx, src, semitones)
    else:
        _transpose_one(ctx, src, semitones)


def _tag(o: dict, semitones: int) -> tuple[str, str]:
    """("Key D", "D") when the original key is known, else ("+2", "")."""
    key, mode = o.get("from_key") or "", o.get("mode") or "major"
    new = shifted_key(key, mode, semitones) if key else None
    if new:
        label = key_label(new[0], mode)
        return t("Key {key}", key=label), label
    return f"{semitones:+d}", ""


def _transpose_one(ctx: JobContext, src: Path, semitones: int) -> None:
    """A lane: the new file sits next to the original and shows up in the Studio as a derived lane."""
    from .analysis import stem_label
    from .tasks import output_folder

    o = ctx.job.options
    out_dir = output_folder(ctx.job, src)
    tag, _ = _tag(o, semitones)
    label = (o.get("label") or stem_label(src)[1] or src.stem).strip()
    suffix = f" ({semitones:+d})"
    if src.suffix.lower() in (".mid", ".midi"):
        if is_drum_midi(src, label):
            raise ValueError(t("Drums have no pitch: choose a track with notes"))
        ctx.stage(t("Transposing the notes"), 0.1, 0.9)
        dst = audio_utils.unique_path(out_dir / f"{src.stem}{suffix}.mid")
        moved = transpose_midi_file(src, dst, semitones)
        ctx.add_output("midi", f"{label} MIDI [{tag}]", str(dst))
        ctx.note = t("{n} notes, {st:+d} semitones", n=moved, st=semitones)
        return
    ctx.stage(t("Changing the pitch of the audio"), 0.05, 0.95)
    dst = audio_utils.unique_path(out_dir / f"{audio_utils.safe_name(src.stem)}{suffix}.wav")
    transpose_audio_file(src, dst, semitones, label)
    ctx.add_output("audio", f"{label} [{tag}]", str(dst))
    ctx.note = (t("{tag} ({st:+d} semitones)", tag=tag, st=semitones) if _tag(o, semitones)[1]
                else t("{st:+d} semitones", st=semitones))


def _song_folder(job, name: str) -> Path:
    root = Path(job.output_dir) if job.output_dir else DEFAULT_OUTPUT_DIR
    out = root / audio_utils.safe_name(name)
    n = 2
    while out.is_dir() and any(out.iterdir()):
        out = root / f"{audio_utils.safe_name(name)} ({n})"
        n += 1
    out.mkdir(parents=True, exist_ok=True)
    return out


def _transpose_song(ctx: JobContext, src: Path, semitones: int) -> None:
    """Every file of a song (the plugin lists them: stems, MIDI, click/guide, analysis) in a new song folder."""
    from .analysis import chord_sheet, key_text, stem_label, write_chord_midi

    job = ctx.job
    o = job.options
    files = [f for f in o.get("files", []) if f.get("path") and Path(f["path"]).exists()]
    if not files:
        raise ValueError(t("No song files to transpose"))
    include_drums = bool(o.get("include_drums", False))
    base = (o.get("base") or stem_label(src)[0] or src.stem).strip()

    # The song's key: the plugin sends it, else the analysis among the files.
    analysis_file = next((Path(f["path"]) for f in files if f.get("kind") == "analysis"), None)
    chords_file = next((Path(f["path"]) for f in files if f.get("kind") == "chords"), None)
    analysis = _read_json(analysis_file) if analysis_file else {}
    chords_data = _read_json(chords_file) if chords_file else {}
    if not o.get("from_key"):
        o["from_key"] = analysis.get("key") or (chords_data.get("key") or {}).get("key") or ""
        o["mode"] = analysis.get("mode") or (chords_data.get("key") or {}).get("mode") or "major"
    tag, new_key = _tag(o, semitones)
    new_base = f"{base} ({tag})"
    out_dir = _song_folder(job, new_base)
    # The library shows the result as a song of its own (not a lane of the original).
    o["as_song"] = True
    o["title"] = new_base

    def target(label: str, ext: str) -> Path:
        return audio_utils.unique_path(out_dir / f"{audio_utils.safe_name(new_base)} - {audio_utils.safe_name(label)}{ext}")

    audio = [f for f in files if f.get("kind") == "audio"]
    shifted_audio = [f for f in audio if f["name"] not in UNPITCHED and (include_drums or f["name"] not in DRUM_LABELS)]
    total = max(1, len(shifted_audio))
    done = 0
    renamed: dict[str, str] = {}  # old path -> new path (for the grid file)
    copied = 0

    for f in audio:
        label, path = f["name"], Path(f["path"])
        dst = target(label, ".wav" if f in shifted_audio else path.suffix)
        if f in shifted_audio:
            start = 0.05 + 0.85 * done / total
            ctx.stage(t("Changing the pitch: {label}", label=label), start, start + 0.85 / total)
            transpose_audio_file(path, dst, semitones, label)
            done += 1
        else:
            shutil.copy2(path, dst)
            copied += 1
        renamed[str(path)] = str(dst)
        ctx.add_output("audio", label, str(dst))

    ctx.stage(t("Transposing MIDI and chords"), 0.9, 1.0)
    has_chords = bool(chords_data.get("chords"))
    for f in files:
        if f.get("kind") != "midi":
            continue
        name, path = f["name"], Path(f["path"])
        if name.startswith("Acordes") and has_chords:
            continue  # rewritten below from the transposed chords
        label = name.split(" MIDI")[0].strip() or path.stem
        dst = target(label, ".mid")
        if is_drum_midi(path, label):
            shutil.copy2(path, dst)
        else:
            transpose_midi_file(path, dst, semitones)
        ctx.add_output("midi", name, str(dst))

    # Analysis in the new key.
    new_tonic = None
    minor = (o.get("mode") or "major") == "minor"
    if new_key:
        new_tonic = pitch_class(new_key)
    key = {"key": new_key.rstrip("m") if minor else new_key, "mode": "minor" if minor else "major",
           "confidence": analysis.get("confidence", (chords_data.get("key") or {}).get("confidence", 0)),
           "tonic_pc": new_tonic}
    if analysis:
        data = dict(analysis)
        if new_key:
            data.update(key=key["key"], mode=key["mode"], tonic_pc=new_tonic)
        data.update(transposed=semitones, original_key=o.get("from_key", ""), source=str(src))
        a_path = target("Analise", ".json")
        _write_json(a_path, data)
        ts = data.get("time_signature") or [4, 4]
        summary = f"{data.get('bpm', 0):g} BPM · {key_text(key) if new_key else tag} · {ts[0]}/{ts[1]}"
        ctx.add_output("analysis", summary, str(a_path))
    if has_chords:
        chords = [shift_chord(c, semitones, new_tonic, minor) for c in chords_data["chords"]]
        cdata = dict(chords_data, chords=chords, key=key if new_key else chords_data.get("key"),
                     transposed=semitones)
        c_path = target("Acordes", ".json")
        _write_json(c_path, cdata)
        n = sum(1 for c in chords if c.get("label") != "N")
        ctx.add_output("chords", t("Chords ({n})", n=n), str(c_path))
        rhythm = {k: analysis.get(k, cdata.get(k)) for k in ("bpm", "beats", "downbeats", "time_signature")}
        if rhythm.get("bpm") and rhythm.get("beats") is not None:
            rhythm["time_signature"] = rhythm.get("time_signature") or [4, 4]
            rhythm["downbeats"] = rhythm.get("downbeats") or []
            result = {"rhythm": rhythm, "key": cdata["key"], "chords": chords}
            t_path = target("Acordes", ".txt")
            t_path.write_text(chord_sheet(new_base, result), encoding="utf-8")
            ctx.add_output("text", "Cifra (.txt)", str(t_path))
            m_path = target("Acordes", ".mid")
            write_chord_midi(m_path, result, f"{new_base} Chords")
            ctx.add_output("midi", t("Chords"), str(m_path))

    # Click e guias grid: same beats and sections, pointing at the new files.
    for f in files:
        if f.get("kind") != "grid":
            continue
        grid = _read_json(Path(f["path"]))
        if not grid:
            continue
        grid["song"] = new_base
        grid["stems"] = {k: renamed.get(v, v) for k, v in (grid.get("stems") or {}).items()}
        for k in ("click", "guide", "input"):
            if grid.get(k):
                grid[k] = renamed.get(grid[k], grid[k])
        if grid.get("input") and grid["input"] not in renamed.values():
            grid["input"] = next(iter(renamed.values()), grid["input"])
        g_path = target("Guias", ".json")
        _write_json(g_path, grid)
        ctx.add_output("grid", f["name"], str(g_path))
        break

    what = t("{done} stems transposed", done=done) + (t(", {copied} copied unchanged (drums, click, guide)", copied=copied)
                                                      if copied else "")
    origin = key_label(o["from_key"], o.get("mode", "major")) if o.get("from_key") else ""
    ctx.note = (f"{origin} → {new_key} " if origin and new_key else "") + t("({st:+d} semitones) · {what}", st=semitones, what=what)
