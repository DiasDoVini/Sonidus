"""Serial job queue. The GPU runs one model at a time, so a single worker thread is enough."""

import logging
import queue
import threading
import time
import traceback
import uuid
from dataclasses import dataclass, field
from typing import Any, Callable

from .i18n import t

log = logging.getLogger("sonidus.jobs")


class JobCancelled(Exception):
    pass


@dataclass
class Job:
    type: str
    input: str
    output_dir: str | None
    options: dict[str, Any]
    id: str = field(default_factory=lambda: uuid.uuid4().hex[:12])
    status: str = "queued"  # queued | running | done | error | cancelled
    progress: float = 0.0
    message: str = ""  # set to the translated "Queued" when the job is created
    outputs: list[dict[str, str]] = field(default_factory=list)
    error: str | None = None
    created: float = field(default_factory=time.time)
    finished: float | None = None
    cancel_requested: bool = False

    def __post_init__(self) -> None:
        if not self.message:
            self.message = t("Queued")

    def to_dict(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "type": self.type,
            "input": self.input,
            "status": self.status,
            "progress": round(self.progress, 4),
            "message": self.message,
            "outputs": self.outputs,
            "error": self.error,
            "created": self.created,
            "finished": self.finished,
        }


class JobContext:
    """Handed to task functions so they can report progress and honour cancellation."""

    def __init__(self, job: Job):
        self.job = job
        self._base = 0.0
        self._span = 1.0
        self.note = ""  # appended to the final "Done" message

    def stage(self, message: str, start: float, end: float) -> None:
        self.check_cancel()
        self._base, self._span = start, end - start
        self.job.message = message
        self.job.progress = start

    def report(self, fraction: float) -> None:
        fraction = min(max(fraction, 0.0), 1.0)
        self.job.progress = max(self.job.progress, self._base + self._span * fraction)

    def check_cancel(self) -> None:
        if self.job.cancel_requested:
            raise JobCancelled()

    def add_output(self, kind: str, name: str, path: str) -> None:
        self.job.outputs.append({"kind": kind, "name": name, "path": path})


TaskFn = Callable[[JobContext], None]


class JobManager:
    def __init__(self, tasks: dict[str, TaskFn], on_done: Callable[[Job], None] | None = None):
        self.tasks = tasks
        self.on_done = on_done
        self.jobs: dict[str, Job] = {}
        self._queue: "queue.Queue[Job]" = queue.Queue()
        self._lock = threading.Lock()
        self.current: Job | None = None
        self._worker = threading.Thread(target=self._run, name="sonidus-worker", daemon=True)
        self._worker.start()

    def submit(self, job: Job) -> Job:
        if job.type not in self.tasks:
            raise ValueError(t("Unknown job type: {type}", type=job.type))
        with self._lock:
            self.jobs[job.id] = job
        self._queue.put(job)
        return job

    def get(self, job_id: str) -> Job | None:
        return self.jobs.get(job_id)

    def cancel(self, job_id: str) -> Job | None:
        job = self.jobs.get(job_id)
        if job and job.status in ("queued", "running"):
            job.cancel_requested = True
            if job.status == "queued":
                job.status, job.message = "cancelled", t("Cancelled")
        return job

    def busy(self) -> bool:
        return self.current is not None or not self._queue.empty()

    def _run(self) -> None:
        while True:
            job = self._queue.get()
            if job.status == "cancelled":
                continue
            self.current = job
            job.status, job.message = "running", t("Starting")
            ctx = JobContext(job)
            try:
                self.tasks[job.type](ctx)
                job.status, job.progress = "done", 1.0
                job.message = t("Done") + (f" · {ctx.note}" if ctx.note else "")
                job.finished = time.time()
                if self.on_done:
                    try:
                        self.on_done(job)
                    except Exception:
                        log.exception("Failed to record job %s in the history", job.id)
            except JobCancelled:
                job.status, job.message = "cancelled", t("Cancelled")
            except Exception as e:  # report any failure back to the plugin instead of killing the worker
                log.error("Job %s failed:\n%s", job.id, traceback.format_exc())
                job.status, job.error, job.message = "error", str(e), t("Error")
            finally:
                job.finished = time.time()
                self.current = None
