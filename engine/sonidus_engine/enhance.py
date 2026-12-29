"""Audio treatment: cleans up a stem or a mix, and registers lane-FX renders made by the plugin.

Denoise on voices uses DeepFilterNet3 (MIT/Apache-2.0, see dfn.py), downloaded on first use; everything else is
plain DSP (numpy/scipy), and so is denoise on instruments or when the model can't be fetched (offline). The UVR /
Roformer restoration models that audio-separator can download were checked and are GPL-3.0 (anvuew de-reverb),
CC-BY-NC (Sucial de-reverb/echo) or published without any license (aufr33 denoise, FoxJoy VR models, Gabox/unwa
bleed), so none of them is used here.

Steps, in order: de-click → denoise → de-reverb/de-echo → bleed reduction → loudness normalization.
"""

import logging
import shutil
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import ndimage, signal

from . import audio_utils
from .i18n import t
from .jobs import JobContext

log = logging.getLogger("sonidus.enhance")

N_FFT = 2048
HOP = 512


# ----------------------------------------------------------------------------- measurements
def _k_weight(x: np.ndarray, sr: int) -> np.ndarray:
    """ITU-R BS.1770 K-weighting for any sample rate (libebur128's design; matches the spec's 48 kHz filters)."""
    # Stage 1: high shelf, +4 dB above ~1.7 kHz (head effect).
    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = np.tan(np.pi * f0 / sr)
    vh = 10 ** (g / 20)
    vb = vh ** 0.4996667741545416
    a0 = 1 + k / q + k * k
    b1 = [(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0]
    a1 = [1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]
    # Stage 2: RLB high-pass at ~38 Hz.
    f0, q = 38.13547087602444, 0.5003270373238773
    k = np.tan(np.pi * f0 / sr)
    a0 = 1 + k / q + k * k
    b2 = [1.0, -2.0, 1.0]
    a2 = [1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]
    return signal.lfilter(b2, a2, signal.lfilter(b1, a1, x, axis=-1), axis=-1)


def integrated_lufs(data: np.ndarray, sr: int) -> float:
    """Integrated loudness (BS.1770-4: 400 ms blocks, 75% overlap, -70 LUFS absolute and -10 LU relative gates)."""
    y = _k_weight(data.astype(np.float64), sr)
    block, step = int(0.4 * sr), int(0.1 * sr)
    if y.shape[-1] < block:
        return -70.0
    n = 1 + (y.shape[-1] - block) // step
    power = np.square(y)
    csum = np.concatenate([np.zeros((y.shape[0], 1)), np.cumsum(power, axis=-1)], axis=-1)
    starts = np.arange(n) * step
    z = (csum[:, starts + block] - csum[:, starts]) / block  # mean square per channel per block
    zsum = z.sum(axis=0)  # L/R weights are 1.0
    lk = -0.691 + 10 * np.log10(np.maximum(zsum, 1e-20))
    gated = zsum[lk > -70]
    if gated.size == 0:
        return -70.0
    rel = -0.691 + 10 * np.log10(gated.mean()) - 10
    gated = zsum[(lk > -70) & (lk > rel)]
    return float(-0.691 + 10 * np.log10(gated.mean())) if gated.size else -70.0


def measure(data: np.ndarray, sr: int) -> dict[str, float]:
    """Peak, RMS, loudness and noise floor (10th percentile of 50 ms frame levels)."""
    mono = data.mean(axis=0)
    frame = max(1, int(0.05 * sr))
    n = mono.size // frame
    frames = mono[: n * frame].reshape(n, frame) if n else mono[None, :]
    # Levels floored at -120 dB rather than dropping silent frames: otherwise making quiet parts quieter would
    # move the percentile onto louder frames and look like a higher floor.
    levels = np.maximum(10 * np.log10(np.maximum(np.mean(frames ** 2, axis=1), 1e-20)), -120.0)
    return {
        "peak_db": float(20 * np.log10(max(float(np.abs(data).max()), 1e-10))),
        "rms_db": float(10 * np.log10(max(float(np.mean(data.astype(np.float64) ** 2)), 1e-20))),
        "lufs": integrated_lufs(data, sr),
        "noise_floor_db": float(np.percentile(levels, 10)) if levels.size else -120.0,
    }


# ----------------------------------------------------------------------------- STFT helpers
def _stft(data: np.ndarray, sr: int):
    _, _, z = signal.stft(data, fs=sr, window="hann", nperseg=N_FFT, noverlap=N_FFT - HOP, boundary="even",
                          padded=True, axis=-1)
    return z.astype(np.complex64)  # (channels, bins, frames)


def _istft(z: np.ndarray, sr: int, length: int) -> np.ndarray:
    _, y = signal.istft(z, fs=sr, window="hann", nperseg=N_FFT, noverlap=N_FFT - HOP, boundary=True, time_axis=-1,
                        freq_axis=-2)
    y = y[..., :length]
    if y.shape[-1] < length:
        y = np.pad(y, ((0, 0), (0, length - y.shape[-1])))
    return y.astype(np.float32)


def _smooth_gain(gain: np.ndarray, sr: int, attack_ms: float, release_ms: float) -> np.ndarray:
    """Per-bin envelope follower over frames: gain opens fast (attack) and closes slowly (release).

    Slow closing is what keeps spectral processing from "chirping" (musical noise) and from chopping note tails.
    """
    frame_s = HOP / sr
    a_up = np.exp(-frame_s / max(attack_ms / 1000, 1e-4))
    a_dn = np.exp(-frame_s / max(release_ms / 1000, 1e-4))
    out = np.empty_like(gain)
    g = gain[:, 0].copy()
    for t in range(gain.shape[1]):
        target = gain[:, t]
        coef = np.where(target > g, a_up, a_dn)
        g = coef * g + (1 - coef) * target
        out[:, t] = g
    # A little smoothing across frequency, too.
    return ndimage.uniform_filter1d(out, size=3, axis=0, mode="nearest")


def _apply_gain(z: np.ndarray, gain: np.ndarray) -> np.ndarray:
    return z * gain[None, :, :].astype(np.float32)


# ----------------------------------------------------------------------------- processors
def _lpc_residual(x: np.ndarray, order: int = 24, block: int = 4096) -> np.ndarray:
    """Prediction error of a short-term linear predictor (refitted every block): music is predictable from its
    recent past, a click is not, so clicks stand out in the residual far more than in the signal itself."""
    from scipy.linalg import solve_toeplitz

    res = np.zeros_like(x, dtype=np.float64)
    xd = x.astype(np.float64)
    for start in range(0, xd.size, block):
        seg = xd[max(0, start - order): start + block]
        w = seg * np.hanning(seg.size)
        r = np.correlate(w, w, "full")[w.size - 1: w.size + order]
        if r[0] <= 1e-12:
            continue
        r[0] *= 1.0001  # a little regularization
        try:
            a = solve_toeplitz(r[:order], r[1: order + 1])
        except np.linalg.LinAlgError:
            continue
        pred = signal.lfilter(np.r_[0.0, a], [1.0], seg)
        e = seg - pred
        off = start - max(0, start - order)
        res[start: start + block] = e[off: off + block]
    return res


def _lsar_fill(x: np.ndarray, a: int, b: int, order: int = 32) -> None:
    """Redraws x[a:b] in place by least-squares AR interpolation (Janssen / Vaseghi): the missing samples are the
    ones that make the surrounding audio most predictable by a linear predictor fitted around the gap."""
    from scipy.linalg import solve_toeplitz

    ctx = 8 * order
    lo, hi = max(0, a - ctx), min(x.size, b + ctx)
    seg = x[lo:hi].astype(np.float64)
    ua, ub = a - lo, b - lo
    # Predictor fitted on each side of the gap (never across it), autocorrelations averaged.
    r = np.zeros(order + 1)
    for side in (seg[:ua], seg[ub:]):
        if side.size > 2 * order:
            w = side * np.hanning(side.size)
            r += np.correlate(w, w, "full")[w.size - 1: w.size + order]
    if r[0] <= 1e-12 or seg.size <= order + (ub - ua):
        x[a:b] = np.linspace(x[a - 1], x[b] if b < x.size else 0.0, b - a, dtype=x.dtype)
        return
    r[0] *= 1.001
    coef = solve_toeplitz(r[:order], r[1: order + 1])
    # Prediction-error matrix: row i computes e[i + order] = x[i + order] - sum_k coef[k] x[i + order - 1 - k].
    n = seg.size
    rows = n - order
    filt = np.r_[-coef[::-1], 1.0]
    E = np.zeros((rows, n))
    for i in range(rows):
        E[i, i: i + order + 1] = filt
    unknown = np.zeros(n, dtype=bool)
    unknown[ua:ub] = True
    sol, *_ = np.linalg.lstsq(E[:, unknown], -E[:, ~unknown] @ seg[~unknown], rcond=None)
    x[a:b] = sol.astype(x.dtype)


def declick(data: np.ndarray, sr: int, strength: float) -> tuple[np.ndarray, int]:
    """Finds clicks (impulses up to ~2.5 ms) and redraws them from the audio around them.

    Detection runs on the linear-prediction residual compared with its local typical level. A drum hit also
    makes the residual jump, but stays noisy for a while afterwards; a click returns to the baseline right
    away, so only short, isolated bursts are treated. Repair is a spline through the samples on both sides.
    """
    out = data.copy()
    k = 25.0 - 10.0 * strength  # detection threshold, in local typical levels: 25 (gentle) … 15 (strong)
    max_len = int(0.0025 * sr)
    pad = max(2, int(0.00025 * sr))
    guard = int(0.004 * sr)
    seg = max(32, int(0.01 * sr))
    total = 0
    for ch in range(out.shape[0]):
        e = np.abs(_lpc_residual(out[ch]))
        n = e.size // seg
        if n < 3:
            continue
        # Typical residual level: median over 10 ms segments, never below -80 dBFS (silence would flag anything).
        med = np.maximum(np.median(e[: n * seg].reshape(n, seg), axis=1), 1e-4)
        scale = np.repeat(med, seg)
        scale = np.pad(scale, (0, e.size - scale.size), mode="edge")
        flag = e > k * scale
        if not flag.any():
            continue
        labels, _ = ndimage.label(ndimage.binary_dilation(flag, iterations=pad))
        for sl in ndimage.find_objects(labels):
            a, b = sl[0].start, sl[0].stop
            if b - a > max_len or a < guard + 16 or b > e.size - guard - 16:
                continue
            # Isolated: the residual just before and after is back at its usual level.
            ref = 4.0 * np.median(scale[a:b])
            if np.mean(e[a - guard:a]) > ref or np.mean(e[b:b + guard]) > ref:
                continue
            # Not an onset: a drum hit or a new note leaves the signal louder afterwards, a click doesn't.
            w = int(0.01 * sr)
            pre = np.sqrt(np.mean(out[ch, max(0, a - w):a] ** 2)) + 1e-6
            post = np.sqrt(np.mean(out[ch, b:b + w] ** 2)) + 1e-6
            if post > 2.0 * pre:
                continue
            _lsar_fill(out[ch], a, b)
            total += 1
    return out, total


def spectral_denoise(z: np.ndarray, sr: int, strength: float) -> np.ndarray:
    """Stationary noise reduction (hiss, hum, air conditioning) with a noise profile learned from the file.

    The profile per frequency is the 10th percentile of the power over time: the level each bin falls to
    when nothing is playing there. A smoothed Wiener-style gain then removes that much from every frame.
    """
    power = np.mean(np.abs(z) ** 2, axis=0)  # mid power, shared gain keeps the stereo image
    noise = np.percentile(power, 10, axis=1, keepdims=True) * (1.5 + 2.5 * strength)
    noise = ndimage.uniform_filter1d(noise, size=5, axis=0, mode="nearest")
    floor = 10 ** ((-8 - 16 * strength) / 20)  # max attenuation: -8 dB (gentle) … -24 dB (strong)
    gain = np.sqrt(np.maximum(1 - noise / np.maximum(power, 1e-20), 0.0))
    gain = np.maximum(gain, floor)
    gain = _smooth_gain(gain, sr, attack_ms=5, release_ms=60 + 60 * strength)
    return _apply_gain(z, gain)


def dereverb(z: np.ndarray, sr: int, strength: float) -> np.ndarray:
    """Late reverberation / echo suppression (statistical model, Lebart et al. / Habets).

    The room's tail at frame t is predicted from the signal Td earlier, decayed by the reverb time:
    P_late(t) = exp(-2·δ·Td) · P(t − Td), δ = 3·ln10 / T60. That prediction is subtracted spectrally.
    """
    t60 = 0.5 + 0.7 * strength  # assumed decay of the room: 0.5 s (gentle) … 1.2 s (strong)
    td = 0.08
    nd = max(1, int(round(td * sr / HOP)))
    delta = 3 * np.log(10) / t60
    power = np.mean(np.abs(z) ** 2, axis=0)
    # Smooth the past power over a few frames, as reverb energy builds over time.
    past = ndimage.uniform_filter1d(power, size=3, axis=1, mode="nearest")
    late = np.zeros_like(power)
    late[:, nd:] = np.exp(-2 * delta * nd * HOP / sr) * past[:, :-nd]
    # Recursive tail: the late energy itself decays across frames.
    decay = np.exp(-2 * delta * HOP / sr)
    for t in range(nd + 1, late.shape[1]):
        late[:, t] = np.maximum(late[:, t], decay * late[:, t - 1])
    beta = 0.5 + 0.7 * strength
    floor = 10 ** ((-6 - 12 * strength) / 20)
    ratio = late / np.maximum(power, 1e-20)
    # Where the predicted tail is a small part of the frame (a sustained note, a new attack) leave it alone:
    # only frames dominated by the tail are reduced. This is what keeps dry material from losing body.
    ratio = np.where(ratio > 0.35, ratio, ratio * (ratio / 0.35) ** 2)
    gain = np.maximum(1 - beta * ratio, 0.0) ** 0.5
    gain = np.maximum(gain, floor)
    gain = _smooth_gain(gain, sr, attack_ms=3, release_ms=40)
    return _apply_gain(z, gain)


def debleed(z: np.ndarray, sr: int, strength: float) -> np.ndarray:
    """Spectral downward expander for stems: what stays far below the instrument's own level is pushed down.

    For every bin, "the instrument playing" is the 95th percentile of its power over the song; content more
    than 30…20 dB below that (separation leftovers, cymbals in the vocal stem, …) is expanded down 2:1…4:1.
    Whole frames far below the stem's active level (gaps between phrases) are gated as well.
    """
    power = np.mean(np.abs(z) ** 2, axis=0)
    ref = np.percentile(power, 95, axis=1, keepdims=True)
    ref = ndimage.uniform_filter1d(ref, size=9, axis=0, mode="nearest")
    thr = ref * 10 ** (-(30 - 10 * strength) / 10)
    ratio = 2 + 2 * strength
    below = np.minimum(power / np.maximum(thr, 1e-20), 1.0)
    gain = below ** ((ratio - 1) / 2)  # power ratio -> amplitude gain of a 1:ratio expander
    # Gaps: frame energy far below the loud parts of this stem.
    frame_e = power.sum(axis=0)
    active = np.percentile(frame_e, 90)
    gap = frame_e < active * 10 ** (-(40 - 10 * strength) / 10)
    gain[:, gap] *= 10 ** ((-6 - 12 * strength) / 20)
    floor = 10 ** ((-12 - 18 * strength) / 20)
    gain = np.maximum(gain, floor)
    gain = _smooth_gain(gain, sr, attack_ms=2, release_ms=120)
    return _apply_gain(z, gain)


def normalize(data: np.ndarray, sr: int, target_lufs: float, ceiling_db: float = -1.0) -> tuple[np.ndarray, float, bool]:
    """Gain to reach target loudness, reduced if it would put a sample peak above the ceiling.

    Returns (audio, gain applied in dB, whether the ceiling limited it). No limiter: the sound isn't changed.
    """
    current = integrated_lufs(data, sr)
    if current <= -69:
        return data, 0.0, False
    gain_db = target_lufs - current
    peak = float(np.abs(data).max())
    max_gain_db = ceiling_db - 20 * np.log10(max(peak, 1e-10))
    limited = gain_db > max_gain_db
    gain_db = min(gain_db, max_gain_db)
    return (data * np.float32(10 ** (gain_db / 20))).astype(np.float32), gain_db, limited


# ----------------------------------------------------------------------------- jobs
def _stem_label(src: Path) -> str:
    stem = src.stem
    return stem.split(" - ")[-1].strip() if " - " in stem else stem


VOICE_WORDS = ("vocal", "voz", "vozes", "voice", "vox", "backing", "coro", "fala", "speech", "narra", "podcast")


def _is_voice(src: Path) -> bool:
    name = src.stem.lower()
    return any(w in name for w in VOICE_WORDS)


def _denoise_engine(o: dict, src: Path) -> str:
    """"ai" (DeepFilterNet, trained on speech: great on voices, it would eat instruments) or "dsp" (spectral, any
    material, stationary noise only). "auto" picks the AI for files named as vocals / speech."""
    choice = str(o.get("denoise_engine", "auto"))
    if choice == "dsp" or (choice == "auto" and not _is_voice(src)):
        return "dsp"
    from . import dfn

    return "ai" if dfn.available() else "dsp"


def enhance(ctx: JobContext) -> None:
    job = ctx.job
    src = Path(job.input)
    if not src.exists():
        raise FileNotFoundError(t("File not found: {src}", src=src))
    o = job.options
    steps = [k for k in ("declick", "denoise", "dereverb", "debleed", "normalize") if o.get(k)]
    if not steps:
        raise ValueError(t("No treatment chosen"))
    strength = float(min(max(o.get("strength", 0.65), 0.0), 1.0))

    from .tasks import output_folder

    out_dir = output_folder(job, src)
    ctx.stage(t("Reading the audio"), 0.0, 0.05)
    data, sr = audio_utils.load(src)
    length = data.shape[1]
    before = measure(data, sr)
    notes = []

    engine = _denoise_engine(o, src) if "denoise" in steps else ""
    spectral = [s for s in ("denoise", "dereverb", "debleed") if s in steps and not (s == "denoise" and engine == "ai")]
    span = 0.85 / max(1, len(steps))
    pos = 0.05

    if "declick" in steps:
        ctx.stage(t("Removing clicks"), pos, pos + span)
        data, n = declick(data, sr, strength)
        notes.append(t("{n} clicks", n=n))
        pos += span

    if engine == "ai":
        from . import dfn

        ctx.stage(t("Removing noise (AI)"), pos, pos + span)
        data = dfn.denoise(data, sr, strength, ctx.report)
        pos += span
    if engine:
        o["denoise_engine_used"] = engine
        notes.append(t("noise: AI (DeepFilterNet)") if engine == "ai" else t("noise: spectral"))

    if spectral:
        ctx.stage(t("Analyzing the spectrum"), pos, pos + 0.02)
        z = _stft(data, sr)
        labels = {"denoise": t("Removing noise"), "dereverb": t("Reducing reverb and echo"), "debleed": t("Reducing bleed")}
        for s in spectral:
            ctx.stage(labels[s], pos, pos + span)
            z = {"denoise": spectral_denoise, "dereverb": dereverb, "debleed": debleed}[s](z, sr, strength)
            pos += span
        data = _istft(z, sr, length)

    if "normalize" in steps:
        ctx.stage(t("Normalizing loudness"), pos, pos + span)
        target = float(o.get("target_lufs", -16.0))
        data, gain_db, limited = normalize(data, sr, target)
        notes.append(f"{gain_db:+.1f} dB" + (t(" (limited by the peak)") if limited else ""))

    # No peak rescaling here: stems are float WAVs whose level relative to the other stems matters more than
    # staying under 0 dBFS (separation keeps it the same way). Only "normalize" changes the level, with a ceiling.

    ctx.stage(t("Writing"), 0.92, 1.0)
    after = measure(data, sr)
    label = f"{_stem_label(src)} tratado"
    final = audio_utils.unique_path(out_dir / f"{audio_utils.safe_name(src.stem)} (tratado).wav")
    sf.write(str(final), data.T, sr, subtype="FLOAT")
    ctx.add_output("audio", label, str(final))
    log.info("Treatment %s: before %s, after %s", steps, before, after)
    notes.append(t("noise floor {before:.0f} → {after:.0f} dB", before=before["noise_floor_db"],
                   after=after["noise_floor_db"]))
    if "normalize" in steps:
        notes.append(f"{before['lufs']:.1f} → {after['lufs']:.1f} LUFS")
    ctx.note = ", ".join(notes)
    job.options["measurements"] = {"before": before, "after": after}


def apply_fx(ctx: JobContext) -> None:
    """Registers a stem the plugin rendered through a lane's FX chain (Studio → FX → Apply).

    The plugin renders with the exact chain the user heard; the engine owns the library, so it moves the file
    next to the song and records it as derived from the original stem.
    """
    job = ctx.job
    src = Path(job.input)
    rendered = Path(job.options.get("rendered", ""))
    if not rendered.is_file():
        raise FileNotFoundError(t("Render not found: {path}", path=rendered))
    from .tasks import output_folder

    ctx.stage(t("Writing the new track"), 0.0, 1.0)
    out_dir = output_folder(job, src)
    name = str(job.options.get("name") or f"{_stem_label(src)} FX")
    base = audio_utils.safe_name(src.stem.rsplit(" - ", 1)[0] if " - " in src.stem else src.stem)
    final = audio_utils.unique_path(out_dir / f"{base} - {audio_utils.safe_name(name)}.wav")
    shutil.move(str(rendered), final)
    if src.exists():
        # Same rate and length as the original, so it lines up with the other stems sample for sample.
        sr, frames = audio_utils.info(src)
        info = sf.info(str(final))
        if info.samplerate != sr or info.frames != frames:
            audio_utils.conform(final, sr, frames, subtype="FLOAT")
    data, sr = audio_utils.load(final)
    m = measure(data, sr)
    job.options.pop("rendered", None)
    job.options["measurements"] = {"after": m}
    ctx.add_output("audio", name, str(final))
    ctx.note = t("peak {peak:.1f} dBFS, {lufs:.1f} LUFS", peak=m["peak_db"], lufs=m["lufs"])
