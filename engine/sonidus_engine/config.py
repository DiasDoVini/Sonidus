import os
from pathlib import Path

DEFAULT_PORT = 47821
HOST = "127.0.0.1"

# Models are large (hundreds of MB each); keep them out of the repo in a per-user cache.
DATA_DIR = Path(os.environ.get("SONIDUS_DATA_DIR", Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Sonidus"))
MODELS_DIR = DATA_DIR / "models"
WORK_DIR = DATA_DIR / "work"

# SONIDUS_OUTPUT_DIR / SONIDUS_HISTORY_FILE let a test engine run next to the user's without touching their files.
DEFAULT_OUTPUT_DIR = Path(os.environ.get("SONIDUS_OUTPUT_DIR", Path.home() / "Documents" / "Sonidus"))

# Most separation models are trained at 44.1 kHz; we separate at this rate and
# resample results back to the source rate so stems stay sample-aligned.
MODEL_SAMPLE_RATE = 44100


BIN_DIR = DATA_DIR / "bin"


def ensure_dirs() -> None:
    for d in (MODELS_DIR, WORK_DIR, DEFAULT_OUTPUT_DIR):
        d.mkdir(parents=True, exist_ok=True)
    ensure_ffmpeg()


def ensure_ffmpeg() -> None:
    """audio-separator shells out to `ffmpeg`; provide the imageio-ffmpeg build under that name if none is on PATH."""
    import shutil

    if shutil.which("ffmpeg"):
        return
    import imageio_ffmpeg

    BIN_DIR.mkdir(parents=True, exist_ok=True)
    target = BIN_DIR / ("ffmpeg.exe" if os.name == "nt" else "ffmpeg")
    if not target.exists():
        shutil.copy2(imageio_ffmpeg.get_ffmpeg_exe(), target)
    os.environ["PATH"] = str(BIN_DIR) + os.pathsep + os.environ.get("PATH", "")
