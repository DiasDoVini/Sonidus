"""Persistent library of finished jobs, shared by every plugin instance and the standalone app.

Stored as one JSON file that the plugin also reads directly (so the library shows up instantly,
even before the engine has started). Only the engine writes it, always atomically (write + rename).
"""

import json
import logging
import os
import threading
import time
import uuid
from pathlib import Path
from typing import Any

from .config import DATA_DIR, DEFAULT_OUTPUT_DIR
from .i18n import t

log = logging.getLogger("sonidus.history")

HISTORY_FILE = Path(os.environ.get("SONIDUS_HISTORY_FILE", DATA_DIR / "history.json"))
_lock = threading.Lock()

AUDIO_EXT = {".wav", ".flac", ".aif", ".aiff", ".mp3"}
MIDI_EXT = {".mid", ".midi"}


def load() -> list[dict[str, Any]]:
    try:
        data = json.loads(HISTORY_FILE.read_text(encoding="utf-8"))
        return data.get("entries", []) if isinstance(data, dict) else []
    except FileNotFoundError:
        return []
    except Exception:
        log.exception("Unreadable history.json; starting empty")
        return []


def _save(entries: list[dict[str, Any]]) -> None:
    HISTORY_FILE.parent.mkdir(parents=True, exist_ok=True)
    tmp = HISTORY_FILE.with_suffix(".json.tmp")
    tmp.write_text(json.dumps({"version": 1, "entries": entries}, ensure_ascii=False, indent=1), encoding="utf-8")
    os.replace(tmp, HISTORY_FILE)


def _norm(p: str | Path) -> str:
    return os.path.normcase(os.path.abspath(str(p)))


def _parent_of(entries: list[dict[str, Any]], source: str) -> dict[str, Any] | None:
    """The entry that produced `source` (e.g. the separation whose Drums stem fed Drums -> MIDI)."""
    s = _norm(source)
    for e in entries:
        if any(_norm(o["path"]) == s for o in e.get("outputs", [])):
            return e
    return None


def add_job(job) -> dict[str, Any] | None:
    if not job.outputs:
        return None
    with _lock:
        entries = load()
        # A job that rewrote the files of an earlier one (converting a MIDI to sheet music again) replaces it.
        rewritten = {_norm(o["path"]) for o in job.outputs}
        entries = [e for e in entries
                   if not e.get("outputs") or not all(_norm(o["path"]) in rewritten for o in e["outputs"])]
        parent = None if job.options.get("as_song") else _parent_of(entries, job.input)
        # Derived from a derived track (e.g. FX on a denoised vocal): attach to the song itself, since the
        # Studio shows one song with all of its derived tracks.
        seen = set()
        while parent and parent.get("parent") and parent["id"] not in seen:
            seen.add(parent["id"])
            parent = next((e for e in entries if e["id"] == parent["parent"]), parent)
        entry = {
            "id": job.id,
            "type": job.type,
            "title": parent["title"] if parent else (job.options.get("title") or Path(job.input).stem),
            "source": job.input,
            "parent": parent["id"] if parent else None,
            "created": job.created,
            "finished": job.finished or time.time(),
            "options": job.options,
            "message": job.message,
            "outputs": job.outputs,
        }
        entries.insert(0, entry)
        _save(entries)
        return entry


def delete(entry_id: str, delete_files: bool) -> list[str]:
    """Removes an entry and the entries derived from it. Returns the ids removed."""
    with _lock:
        entries = load()
        doomed = {entry_id}
        changed = True
        while changed:  # children of children
            changed = False
            for e in entries:
                if e.get("parent") in doomed and e["id"] not in doomed:
                    doomed.add(e["id"])
                    changed = True

        removed = [e for e in entries if e["id"] in doomed]
        if delete_files:
            still_used = {_norm(o["path"]) for e in entries if e["id"] not in doomed for o in e.get("outputs", [])}
            folders = set()
            for e in removed:
                for o in e.get("outputs", []):
                    p = Path(o["path"])
                    if _norm(p) in still_used:
                        continue
                    folders.add(p.parent)
                    try:
                        p.unlink(missing_ok=True)
                        Path(str(p) + ".asd").unlink(missing_ok=True)  # Live's analysis files
                    except OSError:
                        log.warning("Could not delete %s (in use?)", p)
            for f in folders:
                try:
                    if f.is_dir() and not any(f.iterdir()):
                        f.rmdir()
                except OSError:
                    pass
        _save([e for e in entries if e["id"] not in doomed])
        return [e["id"] for e in removed]


def backfill() -> int:
    """Adds folders already in Documents/Sonidus (from before the library existed) as entries."""
    if not DEFAULT_OUTPUT_DIR.is_dir():
        return 0
    with _lock:
        entries = load()
        known = {_norm(Path(o["path"]).parent) for e in entries for o in e.get("outputs", [])}
        added = 0
        for folder in sorted(DEFAULT_OUTPUT_DIR.iterdir()):
            if not folder.is_dir() or _norm(folder) in known:
                continue
            files = sorted(f for f in folder.iterdir() if f.suffix.lower() in AUDIO_EXT | MIDI_EXT)
            if not files:
                continue
            outputs = []
            for f in files:
                kind = "midi" if f.suffix.lower() in MIDI_EXT else "audio"
                name = f.stem.split(" - ")[-1] if " - " in f.stem else f.stem
                outputs.append({"kind": kind, "name": name, "path": str(f)})
            mtime = max(f.stat().st_mtime for f in files)
            entries.append({
                "id": uuid.uuid4().hex[:12],
                "type": "drums2midi" if any(o["kind"] == "midi" for o in outputs) and len(outputs) <= 8
                        and not any(o["name"] in ("Vocals", "Lead Vocals", "Bass") for o in outputs) else "separate",
                "title": folder.name,
                "source": "",
                "parent": None,
                "created": mtime,
                "finished": mtime,
                "options": {"imported": True},
                "message": t("Imported from folder"),
                "outputs": outputs,
            })
            added += 1
        if added:
            entries.sort(key=lambda e: e.get("finished") or 0, reverse=True)
            _save(entries)
        return added


def prune_missing() -> None:
    """Drops outputs whose files were deleted by hand, and entries left with nothing."""
    with _lock:
        entries = load()
        changed = False
        kept = []
        for e in entries:
            outs = [o for o in e.get("outputs", []) if Path(o["path"]).exists()]
            if len(outs) != len(e.get("outputs", [])):
                changed = True
                e["outputs"] = outs
            if outs:
                kept.append(e)
            else:
                changed = True
        if changed:
            _save(kept)
