"""Exportar VS: the song's stems plus click and guide as a ready-to-play multitrack.

Every file starts and ends on the same sample, at one sample rate. The timeline starts on a bar line (the song is
pushed later by whole beats when needed), so the count-in fits and a DAW's bar 1 is the export's first bar.

Targets (option `targets`, any combination):
  folder    "<Song> - Multitrack/01 Click.wav, 02 Guide.wav, 03 Drums.wav..." + tempo map MIDI + markers
            (track and file names follow the language: Portuguese names such as "02 Guia.wav", "03 Bateria.wav",
            "Mapa de tempo e seções.mid", "Seções.csv", "Leia-me.txt" when SONIDUS_LANG is pt-BR)
  lr        "<Song> - VS L-R.wav": click and guide on one side, the band summed to mono on the other
  playback  "<Song> - Playback/": 48 kHz / 24-bit, English track names (Click, Guide, Drums...) as most
            multitrack playback apps expect, tempo map MIDI, markers CSV and a song sheet
  live      a manifest the plugin uses to build the tracks, tempo and locators in Ableton Live (bridge)

Kept for compatibility: the internal track labels "Click" / "Guia" (ids used by the plugin's track options), the
manifest name "_sonidus-live.json" and its keys. Nothing reads the exported folder/file names back.
"""

import json
import logging
from pathlib import Path

import mido
import numpy as np
import soundfile as sf

from . import audio_utils, guides
from .beatgrid import Grid
from .guides import GuideSettings, KIT_PIECES
from .i18n import is_pt, t
from .jobs import JobContext
from .sections import localize_label

log = logging.getLogger("sonidus.vsexport")

# Order and names in the exported folder (Portuguese when the language is pt-BR, else English) and in the
# playback package (always English, as most multitrack playback apps expect).
TRACK_ORDER = ["Click", "Guia", "Drums", "Kick", "Snare", "Toms", "Hi-Hat", "Ride", "Crash", "Bass", "Guitar",
               "Piano", "Other", "Instrumental", "Vocals", "Lead Vocals", "Backing Vocals", "Mix"]
PT_NAMES = {"Click": "Click", "Guia": "Guia", "Drums": "Bateria", "Bass": "Baixo", "Guitar": "Guitarra",
            "Piano": "Teclado", "Other": "Outros", "Instrumental": "Playback", "Vocals": "Voz",
            "Lead Vocals": "Voz principal", "Backing Vocals": "Vozes de apoio", "Kick": "Bumbo", "Snare": "Caixa",
            "Toms": "Tons", "Hi-Hat": "Chimbal", "Ride": "Ride", "Crash": "Prato", "Mix": "Música"}
EN_NAMES = {"Click": "Click", "Guia": "Guide", "Drums": "Drums", "Bass": "Bass", "Guitar": "Electric Guitar",
            "Piano": "Keys", "Other": "Synth & Other", "Instrumental": "Track", "Vocals": "Vocals",
            "Lead Vocals": "Lead Vocal", "Backing Vocals": "BGVs", "Kick": "Kick", "Snare": "Snare", "Toms": "Toms",
            "Hi-Hat": "Hi-Hat", "Ride": "Ride", "Crash": "Crash", "Mix": "Full Mix"}
CUE_TRACKS = ("Click", "Guia")


def _folder_names() -> dict[str, str]:
    return PT_NAMES if is_pt() else EN_NAMES


def _order(label: str) -> int:
    return TRACK_ORDER.index(label) if label in TRACK_ORDER else len(TRACK_ORDER)


def _timeline(grid: Grid, s: GuideSettings) -> tuple[float, list[float]]:
    """Lead-in (seconds added before the song) so the export starts exactly on a bar line, and the beat times
    of the whole timeline (lead-in bars + count-in + song) in song time."""
    ts = grid.time_signature
    ci = guides.count_in_beats(grid, s.count_in)
    anchor = ci[0] if ci else (grid.downbeats[0] if grid.downbeats else 0.0)
    period = grid.beat_period(anchor)
    lead = []
    t = anchor
    # Whole bars back from the first counted bar until the timeline can start at (or before) the first sample.
    while t > 1e-3:
        for _ in range(ts):
            t -= period
            lead.insert(0, t)
    pre = max(0.0, -t)
    # Extrapolated beats give way to real ones (pickup notes the tracker found) when they fall together.
    real = set(round(b, 6) for b in ci + grid.beats)
    beats: list[float] = []
    for b in sorted(real | set(round(x, 6) for x in lead)):
        if beats and b - beats[-1] < 0.5 * period:
            if b in real and beats[-1] not in real:
                beats[-1] = b
            continue
        beats.append(b)
    return pre, beats


def write_tempo_map(path: Path, beats_rel: list[float], ts: int, markers: list[tuple[float, str]], name: str) -> None:
    """MIDI file whose tempo follows every beat (DAWs and playback apps import it as the song's tempo map),
    with the sections as markers. `beats_rel` are seconds from the start of the export; the first is 0."""
    tpb = 960
    mid = mido.MidiFile(ticks_per_beat=tpb)
    tr = mido.MidiTrack()
    mid.tracks.append(tr)
    tr.append(mido.MetaMessage("track_name", name=name, time=0))
    tr.append(mido.MetaMessage("time_signature", numerator=ts, denominator=4, time=0))
    events = []  # (tick, order, msg)
    dt = 0.5
    for i in range(len(beats_rel)):
        # The last beat keeps the previous tempo, so the map covers the whole song.
        dt = max(beats_rel[i + 1] - beats_rel[i], 0.05) if i + 1 < len(beats_rel) else dt
        events.append((i * tpb, 0, mido.MetaMessage("set_tempo", tempo=int(round(dt * 1e6)))))
    b = np.asarray(beats_rel)
    for t, label in markers:
        # Marker position in beats, interpolated on the tempo map.
        k = int(np.clip(np.searchsorted(b, t) - 1, 0, len(b) - 2))
        frac = (t - b[k]) / max(b[k + 1] - b[k], 1e-6)
        events.append((int(round((k + frac) * tpb)), 1, mido.MetaMessage("marker", text=label)))
    events.sort(key=lambda e: (e[0], e[1]))
    last = 0
    for tick, _, msg in events:
        tr.append(msg.copy(time=tick - last))
        last = tick
    tr.append(mido.MetaMessage("end_of_track", time=tpb))
    mid.save(str(path))


def _fmt(t: float) -> str:
    m = int(t // 60)
    return f"{m}:{t - m * 60:06.3f}"


def vs_export(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    o = job.options
    targets = [t for t in (o.get("targets") or ["folder"]) if t in ("folder", "lr", "playback", "live")]
    if not targets:
        raise ValueError(t("Choose at least one export format"))

    ctx.stage(t("Reading the song"), 0.0, 0.05)
    base, stems = guides.find_stems(src, o.get("stems"))
    title = audio_utils.safe_name(o.get("title") or base)
    grid_file = Path(o["grid_file"]) if o.get("grid_file") else None
    if grid_file is None or not grid_file.exists():
        guess = (next(iter(stems.values())).parent if stems else src.parent) / f"{base} - Guias.json"
        grid_file = guess if guess.exists() else None

    tracks_opt = {t["label"]: t for t in o.get("tracks", []) if "label" in t}

    def mode(label: str) -> str:
        default = "off" if label in KIT_PIECES or label == "Instrumental" and len(stems) > 2 else "on"
        return tracks_opt.get(label, {}).get("mode", default)

    def gain(label: str) -> float:
        return 10 ** (float(tracks_opt.get(label, {}).get("gain_db", 0.0)) / 20)

    want_cues = any(mode(c) != "off" for c in CUE_TRACKS)
    if grid_file is not None:
        data, grid, secs = guides.load_grid(grid_file)
        settings = GuideSettings.from_options(o, data.get("settings"))
    else:
        # No click and guides yet for this song: analyze it now (same as that tool, with its defaults).
        settings = GuideSettings.from_options(o)
        grid, secs = guides.analyze_song(stems, ctx, float(o.get("tempo_scale", 1.0) or 1.0))
    ctx.stage(t("Preparing the tracks"), 0.3, 0.35)

    src_sr, src_frames = audio_utils.info(next(iter(guides.main_stems(stems).values())))
    sr = int(o.get("sample_rate") or 0) or src_sr
    pre, beats = _timeline(grid, settings)
    pre_n = int(round(pre * sr))
    song_n = int(round(src_frames * sr / src_sr))
    total = pre_n + song_n

    labels = sorted([l for l in stems if mode(l) != "off"], key=_order)
    cue_labels = [c for c in CUE_TRACKS if mode(c) != "off"]
    if not labels and not cue_labels:
        raise ValueError(t("All tracks are excluded from the export"))

    def load(label: str) -> np.ndarray:
        """(2, total) float32 at the export rate, lead-in included, gain applied."""
        if label == "Click":
            y = guides.render_click(grid, settings, sr, total, offset=pre)[None, :]
        elif label == "Guia":
            y = guides.render_guide(grid, secs, settings, sr, total, offset=pre, voice=voice)[0][None, :]
        else:
            y, _ = audio_utils.load(stems[label], sr=sr)
            y = np.pad(y, ((0, 0), (pre_n, 0)))
        if y.shape[1] < total:
            y = np.pad(y, ((0, 0), (0, total - y.shape[1])))
        y = y[:, :total] * gain(label)
        return np.repeat(y, 2, axis=0) if y.shape[0] == 1 else y[:2]

    from .voice import CueVoice
    voice = CueVoice(settings.voice, sr, settings.recordings or None)

    # Pass 1: peaks, so one common trim keeps every track below clipping without changing the balance.
    all_labels = cue_labels + labels
    peaks = {}
    for i, label in enumerate(all_labels):
        ctx.check_cancel()
        peaks[label] = float(np.abs(load(label)).max())
        ctx.report((i + 1) / len(all_labels))
    band_peak = max([peaks[l] for l in labels] or [0.0])
    trim = min(1.0, 0.989 / band_peak) if band_peak > 0.989 else 1.0

    out_root = Path(o["out_dir"]) if o.get("out_dir") else (src.parent / f"VS - {title}")
    out_root.mkdir(parents=True, exist_ok=True)
    folder_dir = audio_utils.unique_path(out_root / f"{title} - Multitrack") if "folder" in targets or "live" in targets else None
    pb_dir = audio_utils.unique_path(out_root / f"{title} - Playback") if "playback" in targets else None
    pb_sr = 48000
    for d in (folder_dir, pb_dir):
        if d:
            d.mkdir(parents=True)

    lr_band = np.zeros(total, np.float32) if "lr" in targets else None
    lr_cue = np.zeros(total, np.float32) if "lr" in targets else None
    written: list[dict] = []
    ctx.stage(t("Writing the tracks"), 0.35, 0.9)
    for i, label in enumerate(all_labels):
        ctx.check_cancel()
        y = load(label)
        if label not in CUE_TRACKS:
            y = y * trim
        muted = mode(label) == "mute"
        n = i + 1
        if folder_dir:
            p = folder_dir / f"{n:02d} {_folder_names().get(label, label)}.wav"
            sf.write(str(p), y.T, sr, subtype="PCM_24")
            written.append({"label": label, "name": _folder_names().get(label, label), "path": str(p), "mute": muted})
        if pb_dir:
            yp = audio_utils.resample(y, sr, pb_sr) if sr != pb_sr else y
            want = int(round(total * pb_sr / sr))
            yp = np.pad(yp, ((0, 0), (0, max(0, want - yp.shape[1]))))[:, :want]
            sf.write(str(pb_dir / f"{n:02d} {EN_NAMES.get(label, label)}.wav"), yp.T, pb_sr, subtype="PCM_24")
        if lr_band is not None and not muted:
            if label in CUE_TRACKS:
                lr_cue += y.mean(axis=0)
            else:
                lr_band += y.mean(axis=0)
        ctx.report((i + 1) / len(all_labels))

    ctx.stage(t("Tempo map and markers"), 0.9, 1.0)
    rel_beats = [b + pre for b in beats]
    markers = [(s["time"] + pre, localize_label(s["label"])) for s in secs]
    if rel_beats and rel_beats[0] > 1e-3:
        rel_beats.insert(0, 0.0)
    rel_beats = [b for b in rel_beats if b >= -1e-6]
    if rel_beats:
        rel_beats[0] = 0.0
    lead_bars = int(round(sum(1 for b in rel_beats if b < pre + (grid.downbeats[0] if grid.downbeats else 0) - 1e-3)
                          / grid.time_signature))

    def sheet() -> str:
        lines = [f"{title}", t("Average tempo: {bpm:.1f} BPM  ·  time signature {ts}/4  ·  {sr} Hz",
                                bpm=grid.bpm, ts=grid.time_signature, sr=sr),
                 t("The song starts on bar {bar} ({time}) — {n} bar(s) of count-in before it", bar=lead_bars + 1,
                   time=_fmt(pre + (grid.downbeats[0] if grid.downbeats else 0)), n=settings.count_in),
                 "", t("Sections:")]
        lines += [f"  {_fmt(t)}  {lab}" for t, lab in markers]
        return "\n".join(lines) + "\n"

    def markers_csv(path: Path) -> None:
        rows = ["Name,Start (s),Start,Bar"]
        b = np.asarray(rel_beats)
        for t, lab in markers:
            bar = int(np.searchsorted(b, t - 1e-3) // grid.time_signature) + 1
            rows.append(f"\"{lab}\",{t:.3f},{_fmt(t)},{bar}")
        path.write_text("\n".join(rows) + "\n", encoding="utf-8-sig")

    if folder_dir:
        mid_name, csv_name, txt_name = (("Mapa de tempo e seções.mid", "Seções.csv", "Leia-me.txt") if is_pt()
                                        else ("Tempo Map.mid", "Sections.csv", "Read Me.txt"))
        write_tempo_map(folder_dir / mid_name, rel_beats, grid.time_signature, markers, title)
        markers_csv(folder_dir / csv_name)
        (folder_dir / txt_name).write_text(sheet(), encoding="utf-8-sig")
        ctx.add_output("folder", t("Multitrack ({n} tracks)", n=len(written)), str(folder_dir))
    if pb_dir:
        write_tempo_map(pb_dir / "Tempo Map.mid", rel_beats, grid.time_signature, markers, title)
        markers_csv(pb_dir / "Markers.csv")
        (pb_dir / "Song Info.txt").write_text(sheet(), encoding="utf-8-sig")
        ctx.add_output("folder", t("Playback-app package (48 kHz)"), str(pb_dir))
    if lr_band is not None:
        side = o.get("lr_side", "left")
        for arr in (lr_band, lr_cue):
            pk = float(np.abs(arr).max())
            if pk > 0.989:
                arr *= 0.989 / pk
        stereo = np.vstack([lr_cue, lr_band] if side == "left" else [lr_band, lr_cue])
        lr_path = audio_utils.unique_path(out_root / f"{title} - VS L-R.wav")
        sf.write(str(lr_path), stereo.T, sr, subtype="PCM_24")
        ctx.add_output("audio", t("VS L/R (click on the left)") if side == "left" else t("VS L/R (click on the right)"),
                       str(lr_path))
    if "live" in targets and folder_dir:
        manifest = {"title": title, "tempo": round(grid.bpm, 3), "signature": grid.time_signature,
                    "tracks": [{"name": w["name"], "path": w["path"], "mute": w["mute"]} for w in written],
                    "locators": [{"beat": round(t * grid.bpm / 60.0, 4), "name": lab} for t, lab in markers]}
        mpath = folder_dir / "_sonidus-live.json"
        mpath.write_text(json.dumps(manifest, ensure_ascii=False, indent=1), encoding="utf-8")
        ctx.add_output("live", t("Live session"), str(mpath))

    notes = [t("{n} tracks", n=len(all_labels)), f"{sr // 1000 if sr % 1000 == 0 else sr / 1000} kHz"]
    if pre > 0:
        notes.append(t("{sec:.1f}s before the song for the count-in", sec=pre))
    if trim < 1.0:
        notes.append(t("stems {db:.1f} dB so they don't clip", db=20 * np.log10(trim)))
    ctx.note = " · ".join(notes)
