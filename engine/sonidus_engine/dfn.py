"""DeepFilterNet3 noise suppression (Schröter et al.), run from its ONNX export with onnxruntime.

Weights: github.com/Rikorose/DeepFilterNet, MIT or Apache-2.0 (dual-licensed, code and models). The 8 MB archive
is downloaded into the models folder on first use. The model is trained on speech at 48 kHz; the pre/post-processing
of libDF (Vorbis-window STFT, ERB features with running mean norm, unit-norm complex features, ERB gains + deep
filtering of the lowest 96 bins) is reimplemented here in numpy, since the official Python package doesn't install
on Python 3.12.
"""

import logging
import shutil
import tarfile
import tempfile
import threading
import urllib.request
from pathlib import Path
from typing import Callable

import numpy as np
from scipy import signal

from . import audio_utils
from .config import MODELS_DIR

log = logging.getLogger("sonidus.dfn")

URL = "https://github.com/Rikorose/DeepFilterNet/raw/main/models/DeepFilterNet3_onnx.tar.gz"
SHA256 = "c94d91f70911001c946e0fabb4aa9adc37045f45a03b56008cb0c8244cb63616"
MODEL_DIR = MODELS_DIR / "DeepFilterNet3"
FILES = ("enc.onnx", "erb_dec.onnx", "df_dec.onnx", "config.ini")

SR, N_FFT, HOP = 48000, 960, 480
NB_ERB, NB_DF, DF_ORDER, DF_LOOKAHEAD, CONV_LOOKAHEAD = 32, 96, 5, 2, 2
ALPHA = 0.99  # libDF's calc_norm_alpha(48000, 480, tau=1), rounded as it does
CHUNK_FRAMES = 6000  # 60 s per model call keeps memory flat on long songs

_lock = threading.Lock()
_sessions = None


# ----------------------------------------------------------------------------- model files
def _have_files() -> bool:
    return all((MODEL_DIR / f).is_file() for f in FILES)


def ensure_model() -> bool:
    """Downloads and unpacks the model once. Returns False (and logs) if that isn't possible, e.g. offline."""
    if _have_files():
        return True
    import hashlib

    MODEL_DIR.mkdir(parents=True, exist_ok=True)
    tmp = Path(tempfile.mkdtemp(prefix="dfn3-", dir=MODELS_DIR))
    try:
        archive = tmp / "DeepFilterNet3_onnx.tar.gz"
        log.info("Downloading DeepFilterNet3 (8 MB) from %s", URL)
        with urllib.request.urlopen(URL, timeout=60) as r, open(archive, "wb") as f:
            shutil.copyfileobj(r, f)
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        if digest != SHA256:
            log.error("DeepFilterNet3: unexpected checksum (%s)", digest)
            return False
        with tarfile.open(archive, "r:gz") as tar:
            for member in tar.getmembers():
                name = Path(member.name).name
                if member.isfile() and name in FILES:
                    src = tar.extractfile(member)
                    if src is not None:
                        (MODEL_DIR / name).write_bytes(src.read())
        return _have_files()
    except Exception:
        log.exception("Could not download DeepFilterNet3; denoise falls back to the DSP method")
        return False
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def available() -> bool:
    return ensure_model()


def _load():
    global _sessions
    with _lock:
        if _sessions is None:
            import onnxruntime as ort

            opts = ort.SessionOptions()
            opts.log_severity_level = 3
            _sessions = tuple(ort.InferenceSession(str(MODEL_DIR / f), opts, providers=["CPUExecutionProvider"])
                              for f in ("enc.onnx", "erb_dec.onnx", "df_dec.onnx"))
        return _sessions


# ----------------------------------------------------------------------------- libDF port
def _vorbis_window() -> np.ndarray:
    n = np.arange(N_FFT)
    return np.sin(0.5 * np.pi * np.sin(np.pi * (n + 0.5) / N_FFT) ** 2).astype(np.float32)


def erb_widths() -> np.ndarray:
    """Bins per ERB band (libDF erb_fb)."""
    def freq2erb(f):
        return 9.265 * np.log1p(f / (24.7 * 9.265))

    def erb2freq(e):
        return 24.7 * 9.265 * (np.exp(e / 9.265) - 1.0)

    width = SR / N_FFT
    lo, hi = freq2erb(0.0), freq2erb(SR // 2)
    step = (hi - lo) / NB_ERB
    out, prev, over = [], 0, 0
    for i in range(1, NB_ERB + 1):
        fb = int(round(erb2freq(lo + i * step) / width))
        n = fb - prev - over
        if n < 2:
            over, n = 2 - n, 2
        else:
            over = 0
        out.append(n)
        prev = fb
    out[-1] += 1
    extra = sum(out) - (N_FFT // 2 + 1)
    if extra > 0:
        out[-1] -= extra
    return np.array(out)


def _analysis(x: np.ndarray) -> np.ndarray:
    """libDF frame analysis for a whole signal: frame t holds samples [t·hop − (N − hop), t·hop + hop)."""
    n_frames = int(np.ceil((x.size + N_FFT - HOP) / HOP))
    xp = np.zeros(n_frames * HOP + N_FFT, dtype=np.float32)
    xp[N_FFT - HOP: N_FFT - HOP + x.size] = x
    idx = np.arange(N_FFT)[None, :] + HOP * np.arange(n_frames)[:, None]
    frames = xp[idx] * _vorbis_window()[None, :]
    return (np.fft.rfft(frames, axis=1) * (2 * HOP / N_FFT ** 2)).astype(np.complex64)  # (T, 481)


def _synthesis(spec: np.ndarray, length: int) -> np.ndarray:
    frames = np.fft.irfft(spec, n=N_FFT, axis=1) * N_FFT * _vorbis_window()[None, :]
    y = np.zeros(spec.shape[0] * HOP + N_FFT, dtype=np.float32)
    for t in range(spec.shape[0]):
        y[t * HOP: t * HOP + N_FFT] += frames[t]
    # Output of frame t is samples [t·hop, t·hop + hop) of a stream delayed by N − hop.
    return y[N_FFT - HOP: N_FFT - HOP + length]


def _features(spec: np.ndarray, widths: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    power = (spec.real ** 2 + spec.imag ** 2)
    bands = np.add.reduceat(power, np.r_[0, np.cumsum(widths)[:-1]], axis=1) / widths[None, :]
    erb_db = 10 * np.log10(bands + 1e-10)
    init = np.linspace(-60.0, -90.0, NB_ERB)
    mean = signal.lfilter([1 - ALPHA], [1, -ALPHA], erb_db, axis=0, zi=(ALPHA * init)[None, :])[0]
    feat_erb = ((erb_db - mean) / 40.0).astype(np.float32)

    low = spec[:, :NB_DF]
    init = np.linspace(0.001, 0.0001, NB_DF)
    norm = signal.lfilter([1 - ALPHA], [1, -ALPHA], np.abs(low), axis=0, zi=(ALPHA * init)[None, :])[0]
    feat_spec = (low / np.sqrt(norm)).astype(np.complex64)
    return feat_erb, feat_spec


def _shift_back(a: np.ndarray, n: int, axis: int) -> np.ndarray:
    """a[t + n] at t, zeros at the end (the network's lookahead)."""
    if n == 0:
        return a
    out = np.zeros_like(a)
    sl_dst = [slice(None)] * a.ndim
    sl_src = [slice(None)] * a.ndim
    sl_dst[axis] = slice(0, a.shape[axis] - n)
    sl_src[axis] = slice(n, None)
    out[tuple(sl_dst)] = a[tuple(sl_src)]
    return out


def _run_model(feat_erb: np.ndarray, feat_spec: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    enc, erb_dec, df_dec = _load()
    fe = _shift_back(feat_erb, CONV_LOOKAHEAD, 0)[None, None]                       # (1, 1, T, 32)
    fs = _shift_back(feat_spec, CONV_LOOKAHEAD, 0)
    fs = np.stack([fs.real, fs.imag])[None].astype(np.float32)                        # (1, 2, T, 96)
    e0, e1, e2, e3, emb, c0, _lsnr = enc.run(None, {"feat_erb": fe, "feat_spec": fs})
    (m,) = erb_dec.run(None, {"emb": emb, "e3": e3, "e2": e2, "e1": e1, "e0": e0})
    coefs, _ = df_dec.run(None, {"emb": emb, "c0": c0})
    mask = m[0, 0]                                                                   # (T, 32)
    coefs = coefs[0].reshape(coefs.shape[1], NB_DF, DF_ORDER, 2)
    return mask, (coefs[..., 0] + 1j * coefs[..., 1]).astype(np.complex64)           # (T, 96, 5)


def _enhance_spec(spec: np.ndarray, widths: np.ndarray) -> np.ndarray:
    feat_erb, feat_spec = _features(spec, widths)
    T = spec.shape[0]
    mask = np.empty((T, NB_ERB), np.float32)
    coefs = np.empty((T, NB_DF, DF_ORDER), np.complex64)
    # The recurrent net runs over chunks with a little overlap, so state warms up before the part that is kept.
    warm = 200
    for start in range(0, T, CHUNK_FRAMES):
        a = max(0, start - warm)
        b = min(T, start + CHUNK_FRAMES + CONV_LOOKAHEAD + DF_LOOKAHEAD)
        m, c = _run_model(feat_erb[a:b], feat_spec[a:b])
        keep = slice(start - a, start - a + min(CHUNK_FRAMES, T - start))
        mask[start: start + CHUNK_FRAMES] = m[keep]
        coefs[start: start + CHUNK_FRAMES] = c[keep]

    gains = np.repeat(mask, widths, axis=1)                                          # (T, 481)
    out = spec * gains
    # Deep filter on the lowest bins: frames t−2 … t+2 of the noisy spectrum, one complex tap each.
    pad = np.pad(spec[:, :NB_DF], ((DF_ORDER - 1 - DF_LOOKAHEAD, DF_LOOKAHEAD), (0, 0)))
    df = np.zeros((T, NB_DF), np.complex64)
    for k in range(DF_ORDER):
        df += pad[k: k + T] * coefs[:, :, k]
    out[:, :NB_DF] = df
    return out


def denoise(data: np.ndarray, sr: int, strength: float,
            report: Callable[[float], None] | None = None) -> np.ndarray:
    """Denoises (channels, frames) audio at any rate; returns the same shape and rate.

    `strength` sets the attenuation limit (how far noise may be pushed down): 12 dB (gentle) … 40 dB (strong).
    """
    x = audio_utils.resample(data, sr, SR) if sr != SR else data
    widths = erb_widths()
    lim = 10 ** (-(12 + 28 * strength) / 20)
    out = np.empty_like(x)
    for ch in range(x.shape[0]):
        spec = _analysis(x[ch])
        enhanced = _enhance_spec(spec, widths)
        mixed = enhanced * (1 - lim) + spec * lim
        out[ch] = _synthesis(mixed, x.shape[1])
        if report:
            report((ch + 1) / x.shape[0])
    if sr != SR:
        out = audio_utils.resample(out, SR, sr)
        out = out[:, : data.shape[1]] if out.shape[1] >= data.shape[1] else np.pad(out, ((0, 0), (0, data.shape[1] - out.shape[1])))
    return out.astype(np.float32)
