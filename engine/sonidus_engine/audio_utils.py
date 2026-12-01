from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly


def info(path: str | Path) -> tuple[int, int]:
    """Returns (sample_rate, frames). Falls back to librosa for formats libsndfile can't read (e.g. some mp3/m4a)."""
    try:
        i = sf.info(str(path))
        return i.samplerate, i.frames
    except Exception:
        import librosa

        y, sr = librosa.load(str(path), sr=None, mono=False)
        return sr, y.shape[-1]


def load(path: str | Path, sr: int | None = None, mono: bool = False) -> tuple[np.ndarray, int]:
    """Loads audio as float32 shaped (channels, frames)."""
    try:
        data, file_sr = sf.read(str(path), dtype="float32", always_2d=True)
        data = data.T
    except Exception:
        import librosa

        data, file_sr = librosa.load(str(path), sr=None, mono=False)
        data = np.atleast_2d(data).astype(np.float32)
    if mono and data.shape[0] > 1:
        data = data.mean(axis=0, keepdims=True)
    if sr is not None and sr != file_sr:
        data = resample(data, file_sr, sr)
        file_sr = sr
    return data, file_sr


def resample(data: np.ndarray, sr_in: int, sr_out: int) -> np.ndarray:
    if sr_in == sr_out:
        return data
    g = np.gcd(sr_in, sr_out)
    return resample_poly(data, sr_out // g, sr_in // g, axis=-1).astype(np.float32)


def conform(path: str | Path, target_sr: int, target_frames: int, subtype: str = "PCM_24") -> None:
    """Rewrites a stem in place so it matches the source's sample rate and exact length.

    Live playback rigs depend on every stem starting and ending on the same sample.
    """
    data, sr = load(path)
    data = resample(data, sr, target_sr)
    if data.shape[1] < target_frames:
        data = np.pad(data, ((0, 0), (0, target_frames - data.shape[1])))
    else:
        data = data[:, :target_frames]
    sf.write(str(path), data.T, target_sr, subtype=subtype)


def peak_db(path: str | Path) -> float:
    data, _ = load(path)
    return float(20 * np.log10(max(float(np.abs(data).max()), 1e-9)))


def unique_path(path: Path) -> Path:
    """`path`, or "name (2).ext", "name (3).ext"... if it already exists — results are never overwritten."""
    path = Path(path)
    if not path.exists():
        return path
    n = 2
    while True:
        candidate = path.with_name(f"{path.stem} ({n}){path.suffix}")
        if not candidate.exists():
            return candidate
        n += 1


def safe_name(name: str) -> str:
    keep = "".join(c if c.isalnum() or c in " -_()." else "_" for c in name).strip()
    return keep or "audio"
