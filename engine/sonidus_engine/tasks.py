from pathlib import Path

from . import audio_utils
from .config import DEFAULT_OUTPUT_DIR
from .jobs import Job, TaskFn


def output_folder(job: Job, src: Path) -> Path:
    if job.output_dir:
        out = Path(job.output_dir)
    elif DEFAULT_OUTPUT_DIR.resolve() in src.resolve().parents:
        # Input is one of our own results (e.g. a Drums stem): keep everything of a song together.
        out = src.resolve().parent
    else:
        # Separating the same song again (e.g. with another model) gets its own folder instead of
        # overwriting the stems of the previous run, which the library still points to.
        name = audio_utils.safe_name(src.stem)
        out = DEFAULT_OUTPUT_DIR / name
        n = 2
        while out.is_dir() and any(out.iterdir()):
            out = DEFAULT_OUTPUT_DIR / f"{name} ({n})"
            n += 1
    out.mkdir(parents=True, exist_ok=True)
    return out


def registry() -> dict[str, TaskFn]:
    # Imported lazily so the server answers /health before torch finishes loading.
    from .analysis import analyze_task, chords_task
    from .drums import drums_to_midi
    from .guides import click_and_guides
    from .enhance import apply_fx, enhance
    from .notes import notes_to_midi
    from .separation import separate
    from .sheet import midi_to_sheet
    from .transpose import transpose
    from .vsexport import vs_export

    return {"separate": separate, "drums2midi": drums_to_midi, "notes2midi": notes_to_midi,
            "midi2sheet": midi_to_sheet, "analyze": analyze_task, "chords": chords_task,
            "click": click_and_guides, "vsexport": vs_export,
            "enhance": enhance, "fx": apply_fx, "transpose": transpose}
