"""Key signature and note spelling (C# or Db?)."""

import logging
import re
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from ..i18n import is_pt

log = logging.getLogger("sonidus.sheet")

# Krumhansl-Kessler key profiles.
MAJOR = np.array([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88])
MINOR = np.array([6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17])

STEPS = "CDEFGAB"
STEP_PC = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
# Key signature of each major tonic (pitch class -> fifths); F#/Gb is written as F# major.
MAJOR_FIFTHS = {0: 0, 7: 1, 2: 2, 9: 3, 4: 4, 11: 5, 6: 6, 1: -5, 8: -4, 3: -3, 10: -2, 5: -1}
MINOR_FIFTHS = {9: 0, 4: 1, 11: 2, 6: 3, 1: 4, 8: 5, 3: -6, 10: -5, 5: -4, 0: -3, 7: -2, 2: -1}
PT_NAMES = {"C": "Dó", "D": "Ré", "E": "Mi", "F": "Fá", "G": "Sol", "A": "Lá", "B": "Si"}


@dataclass
class Key:
    tonic: int      # pitch class
    minor: bool
    fifths: int

    @property
    def tonic_name(self) -> tuple[str, int]:
        """(step, alter) of the tonic as written in this key signature."""
        major_step, major_alter = _MAJOR_TONIC[self.fifths]
        if not self.minor:
            return major_step, major_alter
        step = STEPS[(STEPS.index(major_step) + 5) % 7]  # relative minor: a sixth up
        alter = (self.tonic - STEP_PC[step] + 6) % 12 - 6
        return step, alter

    def label(self) -> str:
        step, alter = self.tonic_name
        acc = "#" if alter > 0 else "b" if alter < 0 else ""
        return f"{step}{acc}{'m' if self.minor else ''}"

    def label_pt(self) -> str:
        step, alter = self.tonic_name
        acc = " sustenido" if alter > 0 else " bemol" if alter < 0 else ""
        return f"{PT_NAMES[step]}{acc} {'menor' if self.minor else 'maior'}"

    def label_loc(self) -> str:
        """The key's name in the current language: "F# minor" in English, "Fá sustenido menor" in pt-BR."""
        if is_pt():
            return self.label_pt()
        step, alter = self.tonic_name
        return f"{step}{'#' if alter > 0 else 'b' if alter < 0 else ''} {'minor' if self.minor else 'major'}"


_MAJOR_TONIC = {0: ("C", 0), 1: ("G", 0), 2: ("D", 0), 3: ("A", 0), 4: ("E", 0), 5: ("B", 0), 6: ("F", 1),
                7: ("C", 1), -1: ("F", 0), -2: ("B", -1), -3: ("E", -1), -4: ("A", -1), -5: ("D", -1),
                -6: ("G", -1), -7: ("C", -1)}


def make_key(tonic: int, minor: bool) -> Key:
    return Key(tonic % 12, minor, (MINOR_FIFTHS if minor else MAJOR_FIFTHS)[tonic % 12])


def estimate_key(notes) -> Key:
    """Krumhansl-Schmuckler on duration-weighted pitch classes. `notes`: objects with pitch/start/end."""
    hist = np.zeros(12)
    for n in notes:
        hist[n.pitch % 12] += max(n.end - n.start, 0) ** 0.5 + 1e-3  # long notes count more, but not linearly
    if hist.sum() == 0:
        return make_key(0, False)
    best, best_r = (0, False), -2.0
    for minor, prof in ((False, MAJOR), (True, MINOR)):
        for t in range(12):
            r = float(np.corrcoef(hist, np.roll(prof, t))[0, 1])
            if r > best_r:
                best, best_r = (t, minor), r
    return make_key(*best)


_NAME_RE = re.compile(r"^\s*([A-Ga-g])\s*([#b♯♭]|sharp|flat|is|es)?\s*(m(?!aj)|min(?:or)?|maj(?:or)?|major)?",
                      re.IGNORECASE)


def parse_key(value) -> Key | None:
    """Reads what analysis.analyze_key (another module) returns: a dict or a name like "F#m" / "Bb major"."""
    if value is None:
        return None
    if isinstance(value, dict):
        if "tonic" in value and isinstance(value["tonic"], int):
            return make_key(value["tonic"], bool(value.get("minor") or value.get("mode") == "minor"))
        for k in ("key", "name", "label"):
            if k in value:
                key = parse_key(value[k])
                if key:
                    mode = str(value.get("mode", "")).lower()
                    if mode in ("minor", "major"):
                        key = make_key(key.tonic, mode == "minor")
                    return key
        return None
    if isinstance(value, (tuple, list)) and value:
        return parse_key(value[0])
    m = _NAME_RE.match(str(value))
    if not m:
        return None
    pc = STEP_PC[m.group(1).upper()]
    acc = (m.group(2) or "").lower()
    pc += 1 if acc in ("#", "♯", "sharp", "is") else -1 if acc in ("b", "♭", "flat", "es") else 0
    mode = (m.group(3) or "").lower()
    minor = mode.startswith("m") and not mode.startswith("maj")
    if "minor" in str(value).lower() or "menor" in str(value).lower():
        minor = True
    return make_key(pc, minor)


def key_from_song(midi: Path) -> Key | None:
    """The key found by the BPM / key / chords tool: its "<song> - Analise.json" when the song was analysed, else
    its analyze_key() on the song's harmonic stems. None when that module is not there."""
    if " - " not in midi.stem:
        return None
    base = midi.stem.rsplit(" - ", 1)[0]
    report = midi.with_name(f"{base} - Analise.json")
    if report.exists():
        try:
            import json

            key = parse_key(json.loads(report.read_text(encoding="utf-8")))
            if key:
                log.info("Key from the song analysis (%s): %s", report.name, key.label())
                return key
        except Exception:
            log.info("Could not read %s", report.name, exc_info=True)
    stems = [midi.with_name(f"{base} - {label}{ext}") for label in ("Piano", "Other", "Guitar")
             for ext in (".wav", ".flac")]
    return key_from_analysis([p for p in stems if p.exists()][:1])


def key_from_analysis(paths: list[Path]) -> Key | None:
    """Uses the song analysis module (BPM / key / chords tool) when it is available."""
    if not paths:
        return None
    try:
        from ..analysis import analyze_key  # type: ignore[attr-defined]
    except Exception:
        return None
    for p in paths:
        if p is None or not p.exists():
            continue
        try:
            key = parse_key(analyze_key(p))
            if key:
                log.info("Key from the analysis (%s): %s", p.name, key.label())
                return key
        except Exception:
            log.info("analyze_key could not read %s", p.name, exc_info=True)
    return None


# -- spelling -----------------------------------------------------------------------------------------------------

# Chromatic notes relative to the tonic, as (degree 0-6, alteration relative to the major scale of the tonic).
_MAJOR_SPELL = {0: (0, 0), 1: (0, 1), 2: (1, 0), 3: (2, -1), 4: (2, 0), 5: (3, 0), 6: (3, 1), 7: (4, 0),
                8: (5, -1), 9: (5, 0), 10: (6, -1), 11: (6, 0)}
_MINOR_SPELL = {0: (0, 0), 1: (1, -1), 2: (1, 0), 3: (2, -1), 4: (2, 0), 5: (3, 0), 6: (3, 1), 7: (4, 0),
                8: (5, -1), 9: (5, 0), 10: (6, -1), 11: (6, 0)}


def spell(midi: int, key: Key) -> tuple[str, int, int]:
    """(step, alter, octave) of a MIDI pitch in `key`."""
    step0, _ = key.tonic_name
    rel = (midi - key.tonic) % 12
    degree, _ = (_MINOR_SPELL if key.minor else _MAJOR_SPELL)[rel]
    step = STEPS[(STEPS.index(step0) + degree) % 7]
    alter = (midi - STEP_PC[step] + 6) % 12 - 6
    if abs(alter) > 2:  # cannot happen with the tables above, but never write a triple sharp
        alter = 0
        step = next(s for s in STEPS if STEP_PC[s] == midi % 12) if midi % 12 in STEP_PC.values() else step
    # Octave follows the written letter: B#3 sounds as C4, Cb4 as B3.
    octave = (midi - alter) // 12 - 1
    return step, alter, octave
