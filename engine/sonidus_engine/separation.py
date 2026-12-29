"""Stem separation on top of python-audio-separator (Roformer / Demucs / MDX23C models)."""

import logging
import re
import shutil
from dataclasses import dataclass
from pathlib import Path

import soundfile as sf

from . import audio_utils, progress
from .config import MODEL_SAMPLE_RATE, MODELS_DIR, WORK_DIR
from .i18n import t
from .jobs import JobContext

log = logging.getLogger("sonidus.separation")


@dataclass(frozen=True)
class Preset:
    id: str
    label: str
    description: str
    stems: tuple[str, ...]


PRESETS: dict[str, Preset] = {
    p.id: p
    for p in (
        Preset("full6", t("Full (6 stems)"), t("Vocals, drums, bass, guitar, piano and other — BS-Roformer SW"),
               ("vocals", "drums", "bass", "guitar", "piano", "other")),
        Preset("full6_bv", t("Full + backing vocals"), t("6 stems, with the vocals split into lead and backing vocals"),
               ("lead_vocals", "backing_vocals", "drums", "bass", "guitar", "piano", "other")),
        Preset("fast4", t("Fast (4 stems)"), t("Vocals, drums, bass and other — Demucs v4 fine-tuned"),
               ("vocals", "drums", "bass", "other")),
        Preset("vocals2", t("Vocals / Playback"), t("Separates just the vocals from the instrumental — BS-Roformer"),
               ("vocals", "instrumental")),
    )
}

SILENT_PEAK_DB = -40.0

MODEL_6STEM ="BS-Roformer-SW.ckpt"
MODEL_4STEM = "htdemucs_ft.yaml"
MODEL_VOCALS = "model_bs_roformer_ep_317_sdr_12.9755.ckpt"
MODEL_KARAOKE = "mel_band_roformer_karaoke_becruily.ckpt"
MODEL_DRUMSEP = "MDX23C-DrumSep-aufr33-jarredou.ckpt"


class SeparatorPool:
    """Keeps one audio-separator instance alive and only reloads weights when the model changes."""

    def __init__(self):
        self._sep = None
        self._loaded: str | None = None
        self._out_dir: str | None = None

    def run(self, model: str, input_path: Path, out_dir: Path) -> dict[str, Path]:
        """Separates `input_path` with `model`; returns {lowercase stem name: file}."""
        from audio_separator.separator import Separator

        out_dir.mkdir(parents=True, exist_ok=True)
        if self._sep is None:
            self._sep = Separator(
                log_level=logging.WARNING,
                model_file_dir=str(MODELS_DIR),
                output_dir=str(out_dir),
                output_format="WAV",
                sample_rate=MODEL_SAMPLE_RATE,
                use_soundfile=True,
            )
            # Never rescale stems: they have to keep their level relative to the mix. The constructor
            # caps this at 1.0, but we write float WAVs, so peaks above full scale are safe.
            self._sep.normalization_threshold = 1000.0
            self._out_dir = str(out_dir)
        if self._out_dir != str(out_dir):
            self._sep.output_dir = str(out_dir)
            if self._sep.model_instance is not None:
                self._sep.model_instance.output_dir = str(out_dir)
            self._out_dir = str(out_dir)
        if self._loaded != model:
            self._sep.load_model(model_filename=model)
            self._loaded = model

        files = self._sep.separate(str(input_path))
        result: dict[str, Path] = {}
        for f in files:
            p = Path(f)
            if not p.is_absolute():
                p = out_dir / p
            result[_stem_from_filename(p.stem, input_path.stem)] = p
        log.info("Model %s produced: %s", model, {k: v.name for k, v in result.items()})
        return result


def _stem_from_filename(name: str, input_stem: str) -> str:
    """audio-separator names files "<input>_(<Stem>)_<model>" or "<input>_<stem>" depending on the architecture."""
    rest = name[len(input_stem):] if name.startswith(input_stem) else name
    m = re.search(r"\(([^)]+)\)", rest)
    if m:
        return m.group(1).strip().lower()
    return rest.strip("_ ").lower()


pool = SeparatorPool()


def _prepare_input(src: Path, work: Path) -> Path:
    """Decodes any input into a 44.1 kHz float WAV so every model sees the same thing and outputs float."""
    data, _ = audio_utils.load(src, sr=MODEL_SAMPLE_RATE)
    if data.shape[0] == 1:
        data = data.repeat(2, axis=0)
    out = work / "input.wav"
    sf.write(str(out), data.T, MODEL_SAMPLE_RATE, subtype="FLOAT")
    return out


def _run_model(ctx: JobContext, model: str, inp: Path, work: Path, label: str,
               start: float, end: float) -> dict[str, Path]:
    ctx.stage(label, start, end)
    with progress.capture(ctx.report):
        return pool.run(model, inp, work)


def separate(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    preset = PRESETS.get(job.options.get("preset", "full6"))
    if preset is None:
        raise ValueError(t("Unknown preset: {preset}", preset=job.options.get("preset")))

    from .tasks import output_folder

    out_dir = output_folder(job, src)
    work = WORK_DIR / job.id
    work.mkdir(parents=True, exist_ok=True)
    src_sr, src_frames = audio_utils.info(src)

    try:
        ctx.stage(t("Preparing audio"), 0.0, 0.03)
        inp = _prepare_input(src, work)

        produced: dict[str, Path] = {}
        if preset.id in ("full6", "full6_bv"):
            span_end = 0.75 if preset.id == "full6_bv" else 0.95
            produced = _run_model(ctx, MODEL_6STEM, inp, work, t("Separating 6 stems (BS-Roformer)"), 0.03, span_end)
            if preset.id == "full6_bv":
                vocals = produced.pop("vocals")
                kar = _run_model(ctx, MODEL_KARAOKE, vocals, work,
                                 t("Separating lead and backing vocals"), 0.75, 0.95)
                # Karaoke models call the lead "vocals" and everything else (the backing vocals) "instrumental".
                lead = kar.pop("vocals", None)
                produced["lead_vocals"] = lead
                produced["backing_vocals"] = next(iter(kar.values()), None)
        elif preset.id == "fast4":
            produced = _run_model(ctx, MODEL_4STEM, inp, work, t("Separating 4 stems (Demucs)"), 0.03, 0.95)
        elif preset.id == "vocals2":
            produced = _run_model(ctx, MODEL_VOCALS, inp, work, t("Separating the vocals (BS-Roformer)"), 0.03, 0.95)

        ctx.stage(t("Writing stems"), 0.95, 1.0)
        base = audio_utils.safe_name(src.stem)
        keep_silent = bool(job.options.get("keep_silent", False))
        skipped = []
        for i, stem in enumerate(preset.stems):
            tmp = produced.get(stem)
            if tmp is None or not tmp.exists():
                log.warning("Stem %s was not produced by the model", stem)
                continue
            label = STEM_LABELS.get(stem, stem)
            # Instruments the song doesn't have come out as near-silence; an empty track only clutters the VS.
            if not keep_silent and audio_utils.peak_db(tmp) < SILENT_PEAK_DB:
                skipped.append(label)
                continue
            final = audio_utils.unique_path(out_dir / f"{base} - {label}.wav")
            # Stems go back to the source rate and length so they line up sample-for-sample in the DAW.
            audio_utils.conform(tmp, src_sr, src_frames, subtype="FLOAT")
            shutil.move(str(tmp), final)
            ctx.add_output("audio", label, str(final))
            ctx.report((i + 1) / len(preset.stems))
        if skipped:
            log.info("Empty stems dropped: %s", skipped)
            ctx.note = t("empty: {stems}", stems=", ".join(skipped))
    finally:
        shutil.rmtree(work, ignore_errors=True)


STEM_LABELS = {
    "vocals": "Vocals",
    "lead_vocals": "Lead Vocals",
    "backing_vocals": "Backing Vocals",
    "drums": "Drums",
    "bass": "Bass",
    "guitar": "Guitar",
    "piano": "Piano",
    "other": "Other",
    "instrumental": "Instrumental",
}
