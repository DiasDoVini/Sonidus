"""JSON-lines server on 127.0.0.1:47822 that turns Sonidus requests into Live API calls.

Live's API may only be touched from its main thread, so sockets are non-blocking and polled from
update_display(), which Live calls about every 100 ms.
"""

import json
import logging
import socket

import Live
from ableton.v2.control_surface import ControlSurface

PORT = 47822
VERSION = "0.1.1"

logger = logging.getLogger("Sonidus")

# The listening socket lives at module level, not on the instance: if a previous instance died half-way
# (an exception after bind), re-selecting the Control Surface would otherwise fail with "address in use"
# while the orphaned socket keeps the port open with nobody answering.
_server = None

# Drum Rack presets tried in order when a MIDI drum track is created (first match wins).
KIT_PREFERENCES = ("acoustic", "studio", "session", "kit-core", "kit")

# Instrument presets for transcribed keys / bass / guitar / other / vocals, searched in Live's Sounds and Instruments browsers by name
# (first match wins), and the built-in device inserted when no preset is found.
INSTRUMENTS = {
    "keys": {"prefer": ("grand piano", "upright piano", "piano"), "fallback": "Drift"},
    "bass": {"prefer": ("electric bass", "finger bass", "fingered bass", "picked bass", "bass guitar",
                        "upright bass", "bass"), "fallback": "Drift"},
    "guitar": {"prefer": ("acoustic guitar", "steel guitar", "nylon guitar", "clean guitar", "electric guitar",
                          "guitar"), "fallback": "Drift"},
    # "Other" is mostly pads, strings and synths behind the band.
    "other": {"prefer": ("warm pad", "pad", "string ensemble", "strings"), "fallback": "Drift"},
    # A sung melody: something sustained and voice-like, to follow or double the singer.
    "vocals": {"prefer": ("choir", "voices", "flute", "soft lead", "lead"), "fallback": "Drift"},
}


class SonidusBridge(ControlSurface):
    def __init__(self, c_instance):
        super().__init__(c_instance)
        self._server = None
        self._clients = []  # [socket, pending bytes]
        self._open_server()

    # -- Live API differences ------------------------------------------------------------------
    # Live 12.4.16 dropped log_message (and update_display) from ableton.v2's ControlSurface. Only rely on
    # what every version has, and never let a missing helper take the bridge down.
    def _log(self, text):
        legacy = getattr(super(), "log_message", None)
        try:
            if legacy is not None:
                legacy(text)
            else:
                logger.info(text)
        except Exception:
            pass

    def _show(self, text):
        try:
            self.show_message(text)
        except Exception:
            pass

    # -- lifecycle ---------------------------------------------------------------------------
    def _open_server(self):
        global _server
        if _server is not None:  # left over from an earlier instance of this script
            try:
                _server.close()
            except OSError:
                pass
            _server = None
        server = None
        try:
            server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            server.bind(("127.0.0.1", PORT))
            server.listen(8)
            server.setblocking(False)
            self._server = _server = server
        except OSError as e:
            if server is not None:
                server.close()
            self._log("Sonidus: não consegui abrir a porta %d: %s" % (PORT, e))
            self._show("Sonidus: porta %d ocupada (feche outra instância do Live)" % PORT)
            return
        self._log("Sonidus %s: ouvindo em 127.0.0.1:%d" % (VERSION, PORT))
        self._show("Sonidus conectado")

    def disconnect(self):
        global _server
        for client, _ in self._clients:
            try:
                client.close()
            except OSError:
                pass
        self._clients = []
        if self._server is not None:
            try:
                self._server.close()
            except OSError:
                pass
            if _server is self._server:
                _server = None
            self._server = None
        parent = getattr(super(), "disconnect", None)
        if parent is not None:
            parent()

    def update_display(self):
        # Live calls this about every 100 ms on its main thread; the base class may or may not have one.
        parent = getattr(super(), "update_display", None)
        if parent is not None:
            try:
                parent()
            except Exception as e:
                self._log("Sonidus: erro no update_display do Live: %r" % (e,))
        try:
            self._poll()
        except Exception as e:  # never let a socket problem break Live's UI loop
            self._log("Sonidus: erro no poll: %r" % (e,))

    # -- networking --------------------------------------------------------------------------
    def _poll(self):
        if self._server is None:
            return
        while True:
            try:
                conn, _ = self._server.accept()
            except (BlockingIOError, InterruptedError):
                break
            except OSError:
                break
            conn.setblocking(False)
            self._clients.append([conn, b""])

        for item in list(self._clients):
            conn = item[0]
            try:
                data = conn.recv(1 << 20)
                if not data:
                    self._drop(item)
                    continue
                item[1] += data
            except (BlockingIOError, InterruptedError):
                pass
            except OSError:
                self._drop(item)
                continue

            while b"\n" in item[1]:
                line, item[1] = item[1].split(b"\n", 1)
                reply = self._handle(line)
                try:
                    conn.setblocking(True)
                    conn.sendall((json.dumps(reply) + "\n").encode("utf-8"))
                    conn.setblocking(False)
                except OSError:
                    self._drop(item)
                    break

    def _drop(self, item):
        try:
            item[0].close()
        except OSError:
            pass
        if item in self._clients:
            self._clients.remove(item)

    # -- commands ----------------------------------------------------------------------------
    def _handle(self, line):
        try:
            msg = json.loads(line.decode("utf-8"))
            cmd = msg.get("cmd")
            if cmd == "ping":
                return self._ping()
            if cmd == "import_audio":
                return self._import_audio(msg)
            if cmd == "import_midi":
                return self._import_midi(msg)
            if cmd == "set_song":
                return self._set_song(msg)
            return {"ok": False, "error": "comando desconhecido: %s" % cmd}
        except Exception as e:
            self._log("Sonidus: falha em %r: %r" % (line[:200], e))
            return {"ok": False, "error": str(e)}

    def _ping(self):
        app = Live.Application.get_application()
        live = "%d.%d.%d" % (app.get_major_version(), app.get_minor_version(), app.get_bugfix_version())
        return {"ok": True, "version": VERSION, "live": live, "tempo": self.song.tempo}

    def _new_track(self, midi, name):
        song = self.song
        if midi:
            song.create_midi_track(-1)
        else:
            song.create_audio_track(-1)
        track = song.tracks[len(song.tracks) - 1]
        track.name = name
        song.view.selected_track = track
        return track

    def _import_audio(self, msg):
        track = self._new_track(False, msg.get("name") or "Sonidus")
        track.create_audio_clip(msg["path"], float(msg.get("position", 0.0)))
        clips = list(track.arrangement_clips)
        if clips:
            # Unwarped, the stem plays exactly as rendered, so every stem stays sample-aligned.
            clips[-1].warping = bool(msg.get("warp", False))
        if msg.get("mute"):
            track.mute = True
        return {"ok": True, "message": "Faixa \"%s\" criada" % track.name}

    def _set_song(self, msg):
        """Tempo, time signature and one named locator per section (Exportar VS)."""
        song = self.song
        if msg.get("tempo"):
            song.tempo = max(20.0, min(999.0, float(msg["tempo"])))
        if msg.get("signature"):
            song.signature_numerator = int(msg["signature"])
            song.signature_denominator = 4
        keep = song.current_song_time
        added = 0
        for loc in msg.get("locators", []):
            beat = max(0.0, float(loc["beat"]))
            cue = self._cue_at(beat)
            if cue is None:
                # The API only toggles a locator at the playhead.
                song.current_song_time = beat
                song.set_or_delete_cue()
                cue = self._cue_at(beat)
            if cue is not None:
                cue.name = loc.get("name", "")
                added += 1
        song.current_song_time = keep
        return {"ok": True, "message": "Tempo %.1f BPM e %d marcadores no Live" % (song.tempo, added)}

    def _cue_at(self, beat):
        for cue in self.song.cue_points:
            if abs(cue.time - beat) < 0.01:
                return cue
        return None

    def _import_midi(self, msg):
        track = self._new_track(True, msg.get("name") or "Sonidus MIDI")
        length = float(msg.get("length", 4.0))
        track.create_midi_clip(0.0, length)
        clip = list(track.arrangement_clips)[-1]
        specs = tuple(
            Live.Clip.MidiNoteSpecification(pitch=int(p), start_time=float(s), duration=float(d),
                                            velocity=float(v), mute=False)
            for p, s, d, v in msg.get("notes", [])
        )
        if specs:
            clip.add_new_notes(specs)
        kind = msg.get("instrument", "drums")
        sound = self._load_instrument(track, kind) if kind in INSTRUMENTS else self._load_drum_kit(track)
        detail = (" com %s" % sound) if sound else ""
        return {"ok": True, "message": "Faixa MIDI \"%s\" criada%s" % (track.name, detail)}

    def _load_instrument(self, track, kind):
        """Loads the instrument's preset onto `track`; falls back to a built-in synth so the clip is never silent."""
        spec = INSTRUMENTS[kind]
        try:
            browser = Live.Application.get_application().browser
            roots = [r for r in (getattr(browser, "sounds", None), getattr(browser, "instruments", None)) if r]
            item = self._find_preset(roots, spec["prefer"])
            if item is not None:
                self.song.view.selected_track = track
                browser.load_item(item)
                return item.name
        except Exception as e:
            self._log("Sonidus: não consegui carregar um instrumento: %r" % (e,))
        try:
            track.insert_device(spec["fallback"])
            return spec["fallback"]
        except Exception:
            return None

    def _find_preset(self, roots, preferences):
        candidates = []
        for root in roots:
            stack = [(root, 0)]
            visited = 0
            while stack and visited < 4000:
                node, depth = stack.pop()
                visited += 1
                for child in node.children:
                    if child.is_loadable and not child.is_folder:
                        candidates.append(child)
                    elif child.is_folder and depth < 3:
                        stack.append((child, depth + 1))
        for pref in preferences:
            matches = [c for c in candidates if pref in c.name.lower()]
            if matches:
                # The plainest name is usually the general-purpose preset ("Grand Piano" over "Grand Piano Lo-Fi").
                return min(matches, key=lambda c: len(c.name))
        return None

    def _load_drum_kit(self, track):
        """Loads a Drum Rack preset from Live's browser onto `track`; falls back to an empty Drum Rack."""
        try:
            browser = Live.Application.get_application().browser
            item = self._find_kit(browser.drums)
            if item is not None:
                self.song.view.selected_track = track
                browser.load_item(item)
                return item.name
        except Exception as e:
            self._log("Sonidus: não consegui carregar um kit: %r" % (e,))
        try:
            track.insert_device("Drum Rack")
            return "Drum Rack vazio"
        except Exception:
            return None

    def _find_kit(self, root):
        candidates = []
        stack = [(root, 0)]
        visited = 0
        while stack and visited < 3000:
            node, depth = stack.pop()
            visited += 1
            for child in node.children:
                # Kits show up with or without ".adg"; the bare "Drum Rack" device would load silent.
                if child.is_loadable and not child.is_folder and child.name.lower() != "drum rack":
                    candidates.append(child)
                elif child.is_folder and depth < 3:
                    stack.append((child, depth + 1))
        for pref in KIT_PREFERENCES:
            for c in candidates:
                if pref in c.name.lower():
                    return c
        return candidates[0] if candidates else None
