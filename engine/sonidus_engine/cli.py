"""Runs a job synchronously from the command line (dev/testing without the plugin).

    python -m sonidus_engine.cli separate song.mp3 --preset full6 --out C:/tmp/out
    python -m sonidus_engine.cli drums2midi drums.wav --opt sensitivity=0.6 --opt bpm=120
    python -m sonidus_engine.cli notes2midi "Song - Piano.wav" --opt instrument=keys --opt model=piano
    python -m sonidus_engine.cli notes2midi "Song - Bass.wav" --opt instrument=bass
    python -m sonidus_engine.cli notes2midi "Song - Guitar.wav" --opt instrument=guitar   # or other
    python -m sonidus_engine.cli notes2midi "Song - Lead Vocals.wav" --opt instrument=vocals
    python -m sonidus_engine.cli midi2sheet "Song - Piano.mid" --opt quantize=auto
    python -m sonidus_engine.cli analyze song.mp3              # BPM, beat grid, time signature, key
    python -m sonidus_engine.cli chords "Song - Bass.wav" --opt simplify=true   # + chords (uses the sibling stems)
    python -m sonidus_engine.cli click "Song - Drums.wav" --opt count_in=2 --opt voice=daniel
    python -m sonidus_engine.cli vsexport "Song - Drums.wav" --opt targets='["folder","lr","playback"]'         --opt tracks='[{"label":"Bass","mode":"mute"},{"label":"Guia","gain_db":-3}]' --opt count_in=2
    python -m sonidus_engine.cli enhance "Song - Vocals.wav" --opt denoise=true --opt dereverb=true --opt strength=0.65
"""

import argparse
import json
import logging
import sys
import threading
import time

from .config import ensure_dirs
from .jobs import Job, JobContext
from .tasks import registry


def _parse_value(v: str):
    try:
        return json.loads(v)
    except json.JSONDecodeError:
        return v


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("type", choices=["separate", "drums2midi", "notes2midi", "midi2sheet", "analyze", "chords", "click", "vsexport", "enhance", "fx", "transpose"])
    parser.add_argument("input")
    parser.add_argument("--out")
    parser.add_argument("--preset", default=None)
    parser.add_argument("--opt", action="append", default=[], help="key=value (JSON values allowed)")
    args = parser.parse_args()

    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    ensure_dirs()
    options = dict(kv.split("=", 1) for kv in args.opt)
    options = {k: _parse_value(v) for k, v in options.items()}
    if args.preset:
        options["preset"] = args.preset

    job = Job(type=args.type, input=args.input, output_dir=args.out, options=options)
    ctx = JobContext(job)
    done = threading.Event()

    def ticker():
        last = None
        while not done.wait(1.0):
            line = f"{job.progress * 100:5.1f}%  {job.message}"
            if line != last:
                print(line, flush=True)
                last = line

    threading.Thread(target=ticker, daemon=True).start()
    t0 = time.time()
    try:
        registry()[args.type](ctx)
    finally:
        done.set()
    print(f"OK em {time.time() - t0:.1f}s")
    for o in job.outputs:
        print(f"  [{o['kind']}] {o['name']}: {o['path']}")


if __name__ == "__main__":
    sys.exit(main())
