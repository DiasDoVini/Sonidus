"""Local HTTP API used by the Sonidus plugin. Binds to 127.0.0.1 only."""

import argparse
import logging
import os
import sys
import threading
import time
from pathlib import Path
from typing import Any

import uvicorn
from fastapi import FastAPI, HTTPException, Request
from pydantic import BaseModel, Field

from . import __version__
from .config import DATA_DIR, DEFAULT_OUTPUT_DIR, DEFAULT_PORT, HOST, ensure_dirs
from .i18n import t
from .jobs import Job, JobManager

log = logging.getLogger("sonidus.server")

app = FastAPI(title="Sonidus Engine", version=__version__)
state: dict[str, Any] = {"manager": None, "last_request": time.time(), "device": None}


class JobRequest(BaseModel):
    type: str
    input: str
    output_dir: str | None = None
    options: dict[str, Any] = Field(default_factory=dict)


@app.middleware("http")
async def touch(request: Request, call_next):
    state["last_request"] = time.time()
    return await call_next(request)


def manager() -> JobManager:
    if state["manager"] is None:
        from .tasks import registry

        from . import history

        state["manager"] = JobManager(registry(), on_done=history.add_job)
    return state["manager"]


def device_info() -> dict[str, Any]:
    if state["device"] is None:
        import torch

        if torch.cuda.is_available():
            state["device"] = {"device": "cuda", "name": torch.cuda.get_device_name(0)}
        else:
            state["device"] = {"device": "cpu", "name": "CPU"}
    return state["device"]


PACKAGE_DIR = Path(__file__).resolve().parent


def code_signature() -> tuple:
    """Name, size and mtime of every engine source file: changes when the code on disk is updated."""
    files = sorted(PACKAGE_DIR.rglob("*.py")) + [PACKAGE_DIR.parent / "pyproject.toml", PACKAGE_DIR.parent / "uv.lock"]
    sig = []
    for f in files:
        try:
            st = f.stat()
        except OSError:
            continue
        sig.append((str(f.relative_to(PACKAGE_DIR.parent)), st.st_size, st.st_mtime_ns))
    return tuple(sig)


STARTUP_SIGNATURE = code_signature()


@app.get("/health")
def health():
    # stale: the code on disk changed since this process started (update / new tool), so it may not know
    # about job types the plugin sends. The plugin restarts a stale engine once it is not busy.
    busy = state["manager"] is not None and state["manager"].busy()
    return {"ok": True, "version": __version__, "output_dir": str(DEFAULT_OUTPUT_DIR),
            "stale": code_signature() != STARTUP_SIGNATURE, "busy": busy, **device_info()}


@app.get("/presets")
def presets():
    from .separation import PRESETS

    return [{"id": p.id, "label": p.label, "description": p.description, "stems": list(p.stems)} for p in PRESETS.values()]


@app.post("/jobs")
def create_job(req: JobRequest):
    try:
        job = manager().submit(Job(type=req.type, input=req.input, output_dir=req.output_dir, options=req.options))
    except ValueError as e:
        raise HTTPException(400, str(e))
    return job.to_dict()


@app.get("/jobs")
def list_jobs():
    return [j.to_dict() for j in sorted(manager().jobs.values(), key=lambda j: j.created, reverse=True)]


@app.get("/jobs/{job_id}")
def get_job(job_id: str):
    job = manager().get(job_id)
    if not job:
        raise HTTPException(404, t("Job not found"))
    return job.to_dict()


@app.post("/jobs/{job_id}/cancel")
def cancel_job(job_id: str):
    job = manager().cancel(job_id)
    if not job:
        raise HTTPException(404, t("Job not found"))
    return job.to_dict()


@app.get("/history")
def get_history():
    from . import history

    return {"file": str(history.HISTORY_FILE), "entries": history.load()}


class DeleteRequest(BaseModel):
    delete_files: bool = False


@app.post("/history/{entry_id}/delete")
def delete_history(entry_id: str, req: DeleteRequest):
    from . import history

    removed = history.delete(entry_id, req.delete_files)
    if not removed:
        raise HTTPException(404, t("Item not found"))
    return {"removed": removed}


@app.post("/shutdown")
def shutdown():
    threading.Timer(0.2, lambda: os._exit(0)).start()
    return {"ok": True}


def _idle_watchdog(timeout: float) -> None:
    """The plugin starts the engine on demand; let it exit once nobody has talked to it for a while."""
    while True:
        time.sleep(15)
        busy = state["manager"] is not None and state["manager"].busy()
        if not busy and time.time() - state["last_request"] > timeout:
            log.info("No activity for %.0f s, shutting down", timeout)
            os._exit(0)


def main() -> None:
    parser = argparse.ArgumentParser(description="Sonidus local AI engine")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    parser.add_argument("--idle-timeout", type=float, default=0, help="seconds without requests before exiting (0 = never)")
    parser.add_argument("--log-file", help="redirect stdout/stderr here (used when launched by the plugin)")
    args = parser.parse_args()

    # Launched from the plugin there is no console: stdout/stderr are null and tqdm would crash writing to them.
    if args.log_file or sys.stderr is None:
        log_path = Path(args.log_file) if args.log_file else DATA_DIR / "engine.log"
        log_path.parent.mkdir(parents=True, exist_ok=True)
        sys.stdout = sys.stderr = open(log_path, "a", encoding="utf-8", buffering=1)

    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    ensure_dirs()
    from . import history

    history.prune_missing()
    if (n := history.backfill()):
        log.info("%d old folders imported into the library", n)
    if args.idle_timeout > 0:
        threading.Thread(target=_idle_watchdog, args=(args.idle_timeout,), daemon=True).start()
    # Warm up torch/model code in the background so the first job starts faster.
    threading.Thread(target=lambda: (device_info(), manager()), daemon=True).start()
    uvicorn.run(app, host=HOST, port=args.port, log_level="warning")


if __name__ == "__main__":
    main()
