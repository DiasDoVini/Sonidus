"""Click and guides: a click that follows the song's real beat grid and spoken section cues, sample-aligned with
the song's stems.

The job writes "<song> - Click.wav", "<song> - Guia.wav" and "<song> - Guias.json" (beat grid + sections). The
Studio edits the sections in that JSON and asks for a re-render (option `grid_file`), which skips the analysis.
Export VS re-renders from the same JSON, adding the count-in before the song when it doesn't fit.

Kept for compatibility (the plugin and saved libraries read them): the file names "- Click.wav", "- Guia.wav",
"- Guias.json", the output names "Click" / "Guia" and the JSON keys. Their "Guia" is Portuguese on purpose.
"""

import json
import logging
import os
import time
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import soundfile as sf

from . import audio_utils, beatgrid, sections
from .beatgrid import Grid
from .jobs import JobContext
from .separation import STEM_LABELS
from .i18n import t
from .sections import localize_label
from .voice import CueVoice, count_word, normalize_key

log = logging.getLogger("sonidus.guides")

KIT_PIECES = ("Kick", "Snare", "Toms", "Hi-Hat", "Ride", "Crash")
OWN_LABELS = ("Click", "Guia")
GRID_VERSION = 1


# -- the song's files -------------------------------------------------------------------------------------------------

def split_label(stem: str) -> tuple[str, str | None]:
    """"Song - Drums" -> ("Song", "Drums")."""
    for label in list(STEM_LABELS.values()) + list(KIT_PIECES) + list(OWN_LABELS):
        if stem.endswith(f" - {label}"):
            return stem[: -len(label) - 3], label
    return stem, None


def find_stems(src: Path, given: dict | None = None) -> tuple[str, dict[str, Path]]:
    """The song's base name and its stems: given by the plugin (from the library), or the siblings of `src`
    named "<song> - <Stem>.wav". A file that isn't a stem is the song itself."""
    base, label = split_label(src.stem)
    if given:
        stems = {k: Path(v) for k, v in given.items() if Path(v).exists() and k not in OWN_LABELS}
        if stems:
            return base, stems
    if label is None:
        return base, {"Mix": src}
    stems = {}
    for lab in list(STEM_LABELS.values()) + list(KIT_PIECES):
        for ext in (src.suffix, ".wav", ".flac"):
            p = src.with_name(f"{base} - {lab}{ext}")
            if p.exists():
                stems[lab] = p
                break
    return base, stems or {label: src}


def main_stems(stems: dict[str, Path]) -> dict[str, Path]:
    """Stems that make up the song (kit pieces repeat the Drums stem; Instrumental repeats the band)."""
    out = {k: v for k, v in stems.items() if k not in KIT_PIECES and k not in OWN_LABELS}
    if "Instrumental" in out and len(out) > 2:
        out.pop("Instrumental")
    return out


def rhythm_sources(stems: dict[str, Path]) -> tuple[Path, list[Path]]:
    main = main_stems(stems)
    if "Drums" in main:
        extra = [main[k] for k in ("Bass", "Piano", "Guitar", "Other") if k in main]
        return main["Drums"], extra
    if "Mix" in main:
        return main["Mix"], []
    if "Instrumental" in main:
        return main["Instrumental"], []
    first = next(iter(main.values()))
    return first, [p for p in main.values() if p != first]


# -- grid file ------------------------------------------------------------------------------------------------------

@dataclass
class GuideSettings:
    count_in: int = 1          # bars of count before the first section
    accent: bool = True        # downbeat in a higher pitch
    subdivide: bool = False    # quiet eighth notes between the beats
    click_level_db: float = 0.0
    guide_level_db: float = 0.0
    voice: str = "auto"        # "maria"/"daniel" (female/male of the language), "zira", "david", "mark" or "auto"
    recordings: str = ""
    speak_count: bool = True   # "One, Two, Three, Four" in the count-in

    @staticmethod
    def from_options(o: dict, fallback: dict | None = None) -> "GuideSettings":
        f = fallback or {}

        def pick(k, d):
            return o[k] if k in o else f.get(k, d)
        return GuideSettings(int(pick("count_in", 1)), bool(pick("accent", True)), bool(pick("subdivide", False)),
                             float(pick("click_level_db", 0.0)), float(pick("guide_level_db", 0.0)),
                             str(pick("voice", "auto")), str(pick("recordings", "") or ""),
                             bool(pick("speak_count", True)))


def save_grid(path: Path, grid: Grid, secs: list[dict], info: dict) -> None:
    data = {"version": GRID_VERSION, **info, **grid.to_dict(), "sections": secs}
    tmp = path.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")
    os.replace(tmp, path)


def load_grid(path: Path) -> tuple[dict, Grid, list[dict]]:
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    grid = Grid.from_dict(data)
    secs = sorted(({"time": float(s["time"]), "label": str(s["label"]).strip() or t("Section")}
                   for s in data.get("sections", [])), key=lambda s: s["time"])
    return data, grid, secs


# -- rendering --------------------------------------------------------------------------------------------------------

def _click_sample(sr: int, freq: float, length: float = 0.035) -> np.ndarray:
    n = int(sr * length)
    t = np.arange(n) / sr
    env = np.exp(-t / 0.007) * np.minimum(1.0, t / 0.0005)
    y = np.sin(2 * np.pi * freq * t) + 0.35 * np.sin(2 * np.pi * freq * 2.01 * t)
    return (y * env / np.abs(y * env).max()).astype(np.float32)


def count_in_beats(grid: Grid, bars: int) -> list[float]:
    """Beat times of the count-in: the `bars` bars before the first downbeat. Pickup beats already in the
    grid are used as they are; the rest is extrapolated at the opening tempo (may be negative)."""
    if bars <= 0 or not grid.downbeats:
        return []
    d0 = grid.downbeats[0]
    n = bars * grid.time_signature
    before = [b for b in grid.beats if b < d0 - 1e-3][-n:]
    period = grid.beat_period(d0)
    first = before[0] if before else d0
    extra = [first - period * k for k in range(n - len(before), 0, -1)]
    return extra + before


def song_start(grid: Grid, s: GuideSettings) -> float:
    """Earliest moment anything is rendered (negative = before the song's first sample)."""
    ci = count_in_beats(grid, s.count_in)
    return min(ci[0] if ci else 0.0, 0.0)


def _place(out: np.ndarray, sample: np.ndarray, at: float, sr: int, gain: float) -> None:
    i = int(round(at * sr))
    if i >= len(out) or i + len(sample) <= 0:
        return
    a, b = max(0, i), min(len(out), i + len(sample))
    out[a:b] += sample[a - i:b - i] * gain


def render_click(grid: Grid, s: GuideSettings, sr: int, frames: int, offset: float = 0.0) -> np.ndarray:
    """Mono click, `offset` seconds of extra lead-in before the song (for an export with a full count-in)."""
    out = np.zeros(frames, np.float32)
    hi, lo = _click_sample(sr, 1760.0), _click_sample(sr, 1180.0)
    level = 10 ** (s.click_level_db / 20)
    for t, pos in zip(grid.beats, grid.beat_in_bar):
        if s.accent and pos == 1:
            _place(out, hi, t + offset, sr, 0.8 * level)
        else:
            _place(out, lo, t + offset, sr, (0.5 if s.accent else 0.65) * level)
    ci = count_in_beats(grid, s.count_in)
    pickup = {round(b, 4) for b in grid.beats}
    for k, t in enumerate(ci):
        if round(t, 4) in pickup:
            continue  # a pickup beat already clicks
        first = k % grid.time_signature == 0
        _place(out, hi if s.accent and first else lo, t + offset, sr,
               (0.8 if s.accent and first else 0.5 if s.accent else 0.65) * level)
    if s.subdivide:
        sub = _click_sample(sr, 1180.0, 0.02)
        b = np.asarray(sorted(set(ci) | set(grid.beats)))
        for t in (b[:-1] + b[1:]) / 2:
            _place(out, sub, t + offset, sr, 0.2 * level)
    return out


def guide_events(grid: Grid, secs: list[dict], s: GuideSettings) -> list[tuple[float, str, str]]:
    """(time, text, recording key) of every spoken cue: each section one bar before it starts, plus the count."""
    events = []
    db = np.asarray(grid.downbeats)
    ci = count_in_beats(grid, s.count_in)
    ts = grid.time_signature
    for sec in secs:
        start = sec["time"]
        i = int(np.argmin(np.abs(db - start))) if len(db) else 0
        if len(db) and abs(db[i] - start) < 0.25 and i >= 1:
            at = float(db[i - 1])
        else:
            at = start - grid.bar_period(start)
        if at < (ci[0] if ci else 0.0) - 1e-3 or (ci and abs(start - grid.downbeats[0]) < 0.25):
            # The first section: the count-in announces it (below) instead of overlapping the numbers.
            continue
        events.append((at, localize_label(sec["label"]), normalize_key(sec["label"])))
    if ci and s.speak_count:
        bars = [ci[k:k + ts] for k in range(0, len(ci), ts)]
        if len(bars) >= 2 and secs:
            events.append((bars[0][0], localize_label(secs[0]["label"]), normalize_key(secs[0]["label"])))
        for k, t in enumerate(bars[-1]):
            events.append((t, count_word(k + 1), str(k + 1)))
    return sorted(events)


def render_guide(grid: Grid, secs: list[dict], s: GuideSettings, sr: int, frames: int, offset: float = 0.0,
                 voice: CueVoice | None = None) -> tuple[np.ndarray, CueVoice]:
    events = guide_events(grid, secs, s)
    voice = voice or CueVoice(s.voice, sr, s.recordings or None)
    # Count numbers are spoken faster so "Three" ends before "Four" even at a quick tempo.
    counter = CueVoice(s.voice, sr, s.recordings or None, rate=4)
    words = [e for e in events if not e[2].isdigit()]
    counts = [e for e in events if e[2].isdigit()]
    voice.prepare([t for _, t, k in words if k not in voice.recordings])
    counter.prepare([t for _, t, k in counts if k not in counter.recordings and normalize_key(t) not in counter.recordings])
    out = np.zeros(frames, np.float32)
    level = 10 ** (s.guide_level_db / 20)
    for at, text, key in events:
        if key.isdigit():
            # Recordings named "1.wav", "One.wav" or "Um.wav" all work for the count.
            y = counter.get(key) if key in counter.recordings else counter.get(text)
        else:
            y = voice.get(text)
        _place(out, y, at + offset, sr, level)
    voice.used_recordings |= counter.used_recordings
    voice.voice_name = voice.voice_name or counter.voice_name
    return out, voice


def write_mono(path: Path, y: np.ndarray, sr: int, subtype: str = "PCM_24") -> None:
    """Writes next to the target and swaps it in, so a re-render replaces the old file in one step."""
    tmp = path.with_name(path.stem + ".tmp.wav")
    peak = float(np.abs(y).max()) if y.size else 0.0
    if peak > 0.99:
        y = y * (0.99 / peak)
    sf.write(str(tmp), y, sr, subtype=subtype)
    for attempt in range(20):
        try:
            os.replace(tmp, path)
            return
        except PermissionError:  # still open in the Studio / Live: give it a moment
            time.sleep(0.25)
    tmp.unlink(missing_ok=True)
    raise PermissionError(t("The file is in use (close it in Live or in the Studio): {name}", name=path.name))


# -- task --------------------------------------------------------------------------------------------------------------

def analyze_song(stems: dict[str, Path], ctx: JobContext | None = None, tempo_scale: float = 1.0) -> tuple[Grid, list[dict]]:
    if ctx:
        ctx.stage(t("Finding the tempo and time signature"), 0.05, 0.55)
    src, extra = rhythm_sources(stems)
    grid = beatgrid.analyze(src, extra)
    if tempo_scale != 1.0:
        grid.rescale(tempo_scale)
    if len(grid.beats) < 8:
        raise RuntimeError(t("Couldn't find a steady pulse in this song"))
    if ctx:
        ctx.stage(t("Detecting the song's sections"), 0.55, 0.85)
    secs = sections.detect(grid, main_stems(stems))
    return grid, [{"time": round(s.time, 4), "label": s.label} for s in secs]


def click_and_guides(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    opts = job.options
    from .tasks import output_folder

    out_dir = output_folder(job, src)
    grid_file = Path(opts["grid_file"]) if opts.get("grid_file") else None

    if grid_file is not None and grid_file.exists():
        ctx.stage(t("Reading the edited sections"), 0.0, 0.1)
        data, grid, secs = load_grid(grid_file)
        base = data.get("song") or split_label(src.stem)[0]
        stems = {k: Path(v) for k, v in data.get("stems", {}).items()}
        settings = GuideSettings.from_options(opts, data.get("settings"))
        sr, frames = int(data["sr"]), int(data["frames"])
        out_dir = grid_file.parent
    else:
        ctx.stage(t("Reading the song"), 0.0, 0.05)
        base, stems = find_stems(src, opts.get("stems"))
        settings = GuideSettings.from_options(opts)
        ref = next(iter(main_stems(stems).values()))
        sr, frames = audio_utils.info(ref)
        grid, secs = analyze_song(stems, ctx, float(opts.get("tempo_scale", 1.0) or 1.0))
        grid_file = out_dir / f"{base} - Guias.json"
        data = {}

    ctx.stage(t("Rendering the click and guide voice"), 0.85, 1.0)
    click = render_click(grid, settings, sr, frames)
    guide, voice = render_guide(grid, secs, settings, sr, frames)
    click_path = out_dir / f"{base} - Click.wav"
    guide_path = out_dir / f"{base} - Guia.wav"
    write_mono(click_path, click, sr)
    ctx.report(0.4)
    write_mono(guide_path, guide, sr)
    info = {"song": base, "input": str(src), "sr": sr, "frames": frames,
            "stems": {k: str(v) for k, v in stems.items()},
            "settings": settings.__dict__, "voice_name": voice.voice_name or data.get("voice_name", ""),
            "click": str(click_path), "guide": str(guide_path)}
    save_grid(grid_file, grid, secs, info)

    bpm = grid.bpm
    ctx.add_output("audio", "Click", str(click_path))
    ctx.add_output("audio", "Guia", str(guide_path))
    ctx.add_output("grid", t("Sections ({n}, {bpm:.0f} BPM)", n=len(secs), bpm=bpm), str(grid_file))
    notes = [f"{bpm:.0f} BPM", t("{n} sections", n=len(secs))]
    if settings.count_in and song_start(grid, settings) < -1e-3:
        notes.append(t("the count-in doesn't fit before the song (Export VS adds the room)"))
    if voice.used_recordings:
        notes.append(t("{n} own recordings", n=len(voice.used_recordings)))
    ctx.note = " · ".join(notes)

    replaces = opts.get("replaces")
    if replaces:
        # A re-render after editing in the Studio: the new entry takes the old one's place in the library.
        from . import history

        try:
            history.delete(str(replaces), delete_files=False)
        except Exception:
            log.exception("Could not replace library item %s", replaces)
