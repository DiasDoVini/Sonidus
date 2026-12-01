"""Turns the tqdm bars that the model libraries print into job progress callbacks."""

import contextlib
import threading
from typing import Callable

import tqdm.std

_original_update = tqdm.std.tqdm.update
_local = threading.local()


def _patched_update(self, n=1):
    result = _original_update(self, n)
    cb = getattr(_local, "callback", None)
    # Byte-counting bars are model downloads, not inference; they'd make progress jump to 100%.
    if cb and self.total and self.unit not in ("B", "iB"):
        cb(self.n / self.total)
    return result


tqdm.std.tqdm.update = _patched_update


@contextlib.contextmanager
def capture(callback: Callable[[float], None]):
    """Routes progress of every tqdm bar updated on this thread to `callback` (0..1)."""
    _local.callback = callback
    try:
        yield
    finally:
        _local.callback = None
