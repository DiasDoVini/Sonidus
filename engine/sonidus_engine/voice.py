"""Spoken guide cues ("Chorus", "One, Two, Three, Four"...).

Text-to-speech uses the voices that ship with Windows, through SAPI in a PowerShell child process: nothing to
download or install, and any text works (sections renamed by the user included). The voice follows the language
(see i18n.py): English (Microsoft Zira / David / Mark) by default, Brazilian Portuguese (Maria / Daniel) when
SONIDUS_LANG says pt-BR.

Voice ids (option `voice`): "maria" and "daniel" are kept for compatibility with the plugin and saved settings;
they mean "the female / male voice of the current language" (Zira / David in English, Maria / Daniel in
Portuguese). "zira", "david" and "mark" pick those English voices; "auto" (or anything unknown) is the female
voice of the current language.

A folder of the user's own recordings, one file per cue, overrides the synthetic voice cue by cue. File names are
matched ignoring case, accents and punctuation, and both languages are accepted: "Chorus.wav" or "Refrão.wav",
"Verse.wav" or "Verso.wav", "One.wav" / "Um.wav" / "1.wav"... (see ALIASES).
"""

import base64
import hashlib
import json
import logging
import os
import subprocess
import unicodedata
from pathlib import Path

import numpy as np
import soundfile as sf

from . import audio_utils
from .config import DATA_DIR
from .i18n import lang, t

log = logging.getLogger("sonidus.voice")

CACHE_DIR = DATA_DIR / "tts"
TTS_SR = 48000
# voice id -> (kind, Windows voice name per language). "female"/"male" slots are what maria/daniel stand for.
VOICES = {
    "maria": ("female", {"pt-BR": "Maria", "en": "Zira"}),
    "daniel": ("male", {"pt-BR": "Daniel", "en": "David"}),
    "zira": ("female", {"pt-BR": "Maria", "en": "Zira"}),
    "david": ("male", {"pt-BR": "Daniel", "en": "David"}),
    "mark": ("male", {"pt-BR": "Daniel", "en": "Mark"}),
}
DEFAULT_VOICE = "auto"
# Windows locale ids (hex) of the voices accepted as a fallback when the wanted one isn't installed.
LANG_LCID = {"pt-BR": "416", "en": "409|809"}
AUDIO_EXT = {".wav", ".flac", ".aif", ".aiff", ".mp3", ".ogg"}

# Numbers spoken in the count-in.
_COUNT_EN = {1: "One", 2: "Two", 3: "Three", 4: "Four", 5: "Five", 6: "Six", 7: "Seven"}


def count_word(n: int) -> str:
    """The spoken word for count-in beat `n` in the current language."""
    return t(_COUNT_EN[n]) if n in _COUNT_EN else str(n)


# Recording names that mean the same cue (normalized keys): a "Chorus.wav" also serves a section labelled "Refrão".
ALIASES = [
    ("intro",), ("solo",), ("verse", "verso"), ("prechorus", "prerefrao"), ("chorus", "refrao"),
    ("bridge", "ponte"), ("interlude", "interludio"), ("outro", "final", "ending"),
    ("1", "one", "um"), ("2", "two", "dois"), ("3", "three", "tres"), ("4", "four", "quatro"),
    ("5", "five", "cinco"), ("6", "six", "seis"), ("7", "seven", "sete"),
]

# Prefers the newer OneCore voices (much more natural) and falls back to the classic SAPI ones.
_PS_SCRIPT = r"""
$ErrorActionPreference = 'Stop'
$job = Get-Content -Raw -Encoding UTF8 -LiteralPath $env:SONIDUS_TTS_JOB | ConvertFrom-Json
function Find-Voice([string]$want) {
  foreach ($cat in @('HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Speech_OneCore\Voices', 'HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Speech\Voices')) {
    try {
      $c = New-Object -ComObject SAPI.SpObjectTokenCategory
      $c.SetId($cat, $false)
      $tokens = $c.EnumerateTokens()
      foreach ($t in $tokens) { if ($t.GetDescription() -like "*$want*") { return $t } }
      foreach ($t in $tokens) { if ($t.GetAttribute('Language') -match ('^(' + $script:lcid + ')')) { return $t } }
    } catch { }
  }
  return $null
}
$v = New-Object -ComObject SAPI.SpVoice
$script:lcid = [string]$job.lcid
$tok = Find-Voice $job.voice
if ($tok -ne $null) { $v.Voice = $tok }
$v.Rate = [int]$job.rate
foreach ($item in $job.items) {
  $fmt = New-Object -ComObject SAPI.SpAudioFormat
  $fmt.Type = 39
  $fs = New-Object -ComObject SAPI.SpFileStream
  $fs.Format = $fmt
  $fs.Open($item.path, 3, $false)
  $v.AudioOutputStream = $fs
  [void]$v.Speak($item.text)
  $fs.Close()
}
if ($tok -ne $null) { Write-Output $tok.GetDescription() } else { Write-Output 'default' }
"""


def normalize_key(text: str) -> str:
    """"Pré-refrão" -> "prerefrao": how recordings are matched to cues."""
    t = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode().lower()
    return "".join(c for c in t if c.isalnum())


def _clean(y: np.ndarray, sr: int) -> np.ndarray:
    """Trims silence around the word and normalizes it, so it starts right where it is placed."""
    y = y.astype(np.float32)
    peak = float(np.abs(y).max()) if y.size else 0.0
    if peak < 1e-5:
        return np.zeros(0, np.float32)
    env = np.abs(y) / peak
    above = np.flatnonzero(env > 10 ** (-40 / 20))
    start = max(0, above[0] - int(0.004 * sr))
    end = min(len(y), above[-1] + int(0.04 * sr))
    y = y[start:end] / peak * 10 ** (-3 / 20)
    fade = min(len(y) // 4, int(0.01 * sr))
    if fade > 0:
        y[-fade:] *= np.linspace(1.0, 0.0, fade, dtype=np.float32)
    return y


class CueVoice:
    """Turns cue texts into mono audio at `sr`. Cached on disk, so re-rendering after an edit is instant."""

    def __init__(self, voice: str = DEFAULT_VOICE, sr: int = 44100, recordings: str | Path | None = None, rate: int = 1):
        self.lang = lang()
        self.voice = voice if voice in VOICES else DEFAULT_VOICE
        # The Windows voice asked for, by language: "maria"/"daniel" mean female/male of the current language.
        self.voice_wanted = VOICES.get(self.voice, VOICES["maria"])[1][self.lang]
        self.sr = sr
        self.rate = int(rate)
        self.recordings: dict[str, Path] = {}
        self.used_recordings: set[str] = set()
        self.voice_name = ""
        if recordings:
            folder = Path(recordings)
            if folder.is_dir():
                for f in folder.iterdir():
                    if f.suffix.lower() in AUDIO_EXT:
                        self.recordings.setdefault(normalize_key(f.stem), f)
                for group in ALIASES:
                    hit = next((self.recordings[k] for k in group if k in self.recordings), None)
                    if hit is not None:
                        for k in group:
                            self.recordings.setdefault(k, hit)
            else:
                log.warning("Recordings folder not found: %s", folder)

    def _cache_path(self, text: str) -> Path:
        h = hashlib.sha1(f"{self.lang}|{self.voice_wanted}|{self.rate}|{text}".encode("utf-8")).hexdigest()[:16]
        return CACHE_DIR / f"{self.lang}-{self.voice_wanted}" / f"{h}.wav"

    def prepare(self, texts: list[str]) -> None:
        """Synthesizes every text that has no recording and isn't cached yet, in one PowerShell run."""
        missing = []
        for txt in dict.fromkeys(texts):
            if normalize_key(txt) in self.recordings or self._cache_path(txt).exists():
                continue
            missing.append(txt)
        if not missing:
            return
        (CACHE_DIR / f"{self.lang}-{self.voice_wanted}").mkdir(parents=True, exist_ok=True)
        job_file = CACHE_DIR / f"job-{os.getpid()}.json"
        items = [{"text": txt, "path": str(self._cache_path(txt))} for txt in missing]
        job_file.write_text(json.dumps({"voice": self.voice_wanted, "lcid": LANG_LCID[self.lang], "rate": self.rate,
                                        "items": items}, ensure_ascii=False), encoding="utf-8")
        script = base64.b64encode(_PS_SCRIPT.encode("utf-16-le")).decode()
        try:
            r = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                                "-EncodedCommand", script],
                               env={**os.environ, "SONIDUS_TTS_JOB": str(job_file)}, capture_output=True, text=True,
                               timeout=120, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        finally:
            job_file.unlink(missing_ok=True)
        if r.returncode != 0:
            raise RuntimeError(t("Windows voice didn't respond: {err}", err=(r.stderr or r.stdout).strip()[:300]))
        self.voice_name = r.stdout.strip().splitlines()[-1] if r.stdout.strip() else ""
        log.info("Voice: %s (%d new cues)", self.voice_name, len(missing))

    def get(self, text: str) -> np.ndarray:
        key = normalize_key(text)
        if key in self.recordings:
            y, _ = audio_utils.load(self.recordings[key], sr=self.sr, mono=True)
            self.used_recordings.add(key)
            return _clean(y[0], self.sr)
        path = self._cache_path(text)
        if not path.exists():
            self.prepare([text])
        y, sr = sf.read(str(path), dtype="float32", always_2d=True)
        y = audio_utils.resample(y.T, sr, self.sr)[0]
        return _clean(y, self.sr)
