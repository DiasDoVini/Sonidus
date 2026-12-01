"""Exercises the Remote Script against a fake Live API (no Ableton needed).

    python ableton/tests/test_bridge.py
"""

import json
import socket
import sys
import threading
import time
import types
from pathlib import Path

# ---- fake Live -------------------------------------------------------------------------------
calls = []


class Clip:
    def __init__(self, kind):
        self.kind, self.warping, self.notes = kind, True, []

    def add_new_notes(self, specs):
        self.notes.extend(specs)


class Track:
    def __init__(self, kind):
        self.kind, self.name, self.arrangement_clips, self.devices, self.mute = kind, "", [], [], False

    def create_audio_clip(self, path, pos):
        assert self.kind == "audio"
        calls.append(("create_audio_clip", path, pos))
        self.arrangement_clips.append(Clip("audio"))

    def create_midi_clip(self, start, length):
        assert self.kind == "midi"
        calls.append(("create_midi_clip", start, length))
        self.arrangement_clips.append(Clip("midi"))

    def insert_device(self, name):
        self.devices.append(name)


class View:
    selected_track = None


class CuePoint:
    def __init__(self, time):
        self.time, self.name = time, ""


class Song:
    tempo = 120.0
    signature_numerator = 4
    signature_denominator = 4
    current_song_time = 0.0

    def __init__(self):
        self.tracks, self.view, self.cue_points = [], View(), []

    def set_or_delete_cue(self):
        for c in self.cue_points:
            if abs(c.time - self.current_song_time) < 1e-6:
                self.cue_points.remove(c)
                return
        self.cue_points.append(CuePoint(self.current_song_time))

    def create_audio_track(self, index):
        self.tracks.append(Track("audio"))

    def create_midi_track(self, index):
        self.tracks.append(Track("midi"))


class BrowserItem:
    def __init__(self, name, children=(), loadable=False):
        self.name, self.children, self.is_loadable, self.is_folder = name, list(children), loadable, bool(children)


class Browser:
    drums = BrowserItem("Drums", [BrowserItem("Drum Rack", loadable=True),
                                  BrowserItem("Kits", [BrowserItem("Kit-Core 808.adg", loadable=True),
                                                       BrowserItem("Kit-Acoustic Studio.adg", loadable=True)])])
    sounds = BrowserItem("Sounds", [
        BrowserItem("Piano & Keys", [BrowserItem("Grand Piano Lo-Fi.adg", loadable=True),
                                     BrowserItem("Grand Piano.adg", loadable=True)]),
        BrowserItem("Bass", [BrowserItem("Sub Bass.adg", loadable=True),
                             BrowserItem("Electric Bass Finger.adg", loadable=True)]),
        BrowserItem("Guitar & Plucked", [BrowserItem("Electric Guitar Crunch.adg", loadable=True),
                                         BrowserItem("Acoustic Guitar Strum.adg", loadable=True)]),
        BrowserItem("Pad", [BrowserItem("Dark Strings.adg", loadable=True), BrowserItem("Warm Pad.adg", loadable=True)]),
    ])
    instruments = BrowserItem("Instruments", [BrowserItem("Drift", loadable=True)])

    def load_item(self, item):
        calls.append(("load_item", item.name))
        song.view.selected_track.devices.append(item.name)


class App:
    browser = Browser()

    def get_major_version(self): return 12
    def get_minor_version(self): return 4
    def get_bugfix_version(self): return 6


song = Song()
live = types.ModuleType("Live")
live.Application = types.SimpleNamespace(get_application=lambda: App())
live.Clip = types.SimpleNamespace(MidiNoteSpecification=lambda **kw: kw)
sys.modules["Live"] = live


class ControlSurface:  # as in Live 12.4.16: ableton.v2 has no log_message / update_display any more
    def __init__(self, c_instance): self.song = song
    def show_message(self, *a): print("[msg]", *a)
    def disconnect(self): pass


for name in ("ableton", "ableton.v2", "ableton.v2.control_surface"):
    sys.modules[name] = types.ModuleType(name)
sys.modules["ableton.v2.control_surface"].ControlSurface = ControlSurface

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import Sonidus.sonidus_bridge as bridge_module  # noqa: E402
from Sonidus.sonidus_bridge import SonidusBridge  # noqa: E402

# A free port, so the test runs while Live (which owns 47822) is open.
with socket.socket() as _probe:
    _probe.bind(("127.0.0.1", 0))
    PORT = bridge_module.PORT = _probe.getsockname()[1]

# ---- run -------------------------------------------------------------------------------------
bridge = SonidusBridge(None)
stop = threading.Event()


def live_ui_loop():  # Live calls update_display ~10x per second on its main thread
    while not stop.is_set():
        bridge.update_display()
        time.sleep(0.1)


threading.Thread(target=live_ui_loop, daemon=True).start()


def send(msg):
    with socket.create_connection(("127.0.0.1", PORT), timeout=5) as s:
        s.sendall((json.dumps(msg) + "\n").encode())
        buf = b""
        while b"\n" not in buf:
            buf += s.recv(4096)
        return json.loads(buf.decode())


r = send({"cmd": "ping"})
assert r["ok"] and r["live"] == "12.4.6", r
r = send({"cmd": "import_audio", "name": "Drums", "path": "C:/x/Drums.wav", "position": 0.0, "warp": False})
assert r["ok"], r
t = song.tracks[-1]
assert t.kind == "audio" and t.name == "Drums" and t.arrangement_clips[-1].warping is False
r = send({"cmd": "import_midi", "name": "Song - Drums MIDI", "notes": [[36, 0.0, 0.125, 100], [38, 1.0, 0.125, 90]], "length": 8.0})
assert r["ok"], r
t = song.tracks[-1]
assert t.kind == "midi" and len(t.arrangement_clips[-1].notes) == 2
assert t.devices == ["Kit-Acoustic Studio.adg"], t.devices  # preferred acoustic kit, not the empty rack
r = send({"cmd": "import_midi", "name": "Song - Piano MIDI", "instrument": "keys",
          "notes": [[60, 0.0, 2.0, 80], [64, 0.0, 2.0, 70]], "length": 4.0})
assert r["ok"], r
assert song.tracks[-1].devices == ["Grand Piano.adg"], song.tracks[-1].devices  # plain preset over the Lo-Fi one
r = send({"cmd": "import_midi", "name": "Song - Bass MIDI", "instrument": "bass",
          "notes": [[40, 0.0, 1.0, 100]], "length": 4.0})
assert r["ok"], r
assert song.tracks[-1].devices == ["Electric Bass Finger.adg"], song.tracks[-1].devices  # a real bass before "Sub Bass"
r = send({"cmd": "import_midi", "name": "Song - Guitar MIDI", "instrument": "guitar",
          "notes": [[40, 0.0, 1.0, 100], [47, 0.0, 1.0, 90], [52, 0.0, 1.0, 90]], "length": 4.0})
assert r["ok"], r
assert song.tracks[-1].devices == ["Acoustic Guitar Strum.adg"], song.tracks[-1].devices
r = send({"cmd": "import_midi", "name": "Song - Other MIDI", "instrument": "other",
          "notes": [[60, 0.0, 4.0, 70]], "length": 4.0})
assert r["ok"], r
assert song.tracks[-1].devices == ["Warm Pad.adg"], song.tracks[-1].devices
r = send({"cmd": "import_midi", "name": "Song - Lead Vocals MIDI", "instrument": "vocals",
          "notes": [[67, 0.0, 0.5, 90], [69, 0.5, 1.0, 90]], "length": 4.0})
assert r["ok"], r
assert song.tracks[-1].kind == "midi" and len(song.tracks[-1].arrangement_clips[-1].notes) == 2
assert song.tracks[-1].devices == ["Drift"], song.tracks[-1].devices  # no voice-like preset here: built-in synth
r = send({"cmd": "import_audio", "name": "Baixo", "path": "C:/x/Bass.wav", "mute": True})
assert r["ok"] and song.tracks[-1].mute is True, r
song.current_song_time = 3.0
song.cue_points.append(CuePoint(8.0))  # a locator already there is renamed, not toggled away
r = send({"cmd": "set_song", "tempo": 95.0, "signature": 3,
          "locators": [{"beat": 8.0, "name": "Intro"}, {"beat": 40.5, "name": "Refrão"}]})
assert r["ok"] and song.tempo == 95.0 and song.signature_numerator == 3, r
assert sorted((c.time, c.name) for c in song.cue_points) == [(8.0, "Intro"), (40.5, "Refrão")], song.cue_points
assert song.current_song_time == 3.0  # playhead restored
r = send({"cmd": "nope"})
assert not r["ok"]
stop.set()
bridge.disconnect()
print("OK:", r, "\nchamadas:", calls)
