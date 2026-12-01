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
VERSION = "0.1.2"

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
            if cmd == "session_song":
                return self._session_song(msg)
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
            # Unwarped and whole, the stem plays exactly as rendered, so every stem stays sample-aligned.
            if msg.get("warp", False):
                clips[-1].warping = True
            else:
                self._whole_file(clips[-1], msg.get("seconds"))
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

    # -- Session view: one scene per song (a live / rehearsal set list) --------------------------
    def _session_song(self, msg):
        """Puts a song's stems on one Session row: one audio track per stem, matched by name (missing ones are
        created), and the row named after the song with its tempo, so launching the scene plays the song.

        msg: {"song": "Asa Morena", "tempo": 120, "signature": 4,
              "stems": [{"name": "Drums", "path": "C:/.../Drums.wav", "seconds": 236.5, "color": 0xRRGGBB},
                        {"name": "MIDI Baixo", "notes": [[pitch, beat, beats, velocity], ...], "length": 472,
                         "instrument": "bass", "muted": true}, ...]}
        MIDI stems (with "notes") go to MIDI tracks, which get an instrument when they are created. "muted" stems
        get a deactivated clip (Clip Activator off), as they are muted in the Estúdio.
        Exporting the same song again reuses its row (its clips are replaced)."""
        song = self.song
        title = (msg.get("song") or "Sonidus").strip()
        stems = [st for st in msg.get("stems", []) if st.get("path") or st.get("notes") is not None]
        if not stems:
            return {"ok": False, "error": "Nenhum stem para enviar"}

        # 1. Every stem has its track (the set list's columns).
        created = []
        targets = []
        for st in stems:
            name = (st.get("name") or "Stem").strip()
            midi = st.get("notes") is not None
            track = self._track_named(name, midi)
            if track is None:
                track = self._new_track(midi, name)
                if st.get("color") is not None:
                    try:
                        track.color = int(st["color"]) & 0xFFFFFF
                    except Exception:
                        pass
                if midi:
                    kind = st.get("instrument", "keys")
                    if kind in INSTRUMENTS:
                        self._load_instrument(track, kind)
                    else:
                        self._load_drum_kit(track)
                created.append(name)
            targets.append((track, st))

        # 2. The song's row.
        index, is_new_row = self._scene_for(title)
        scene = song.scenes[index]
        scene.name = title
        self._set_scene_tempo(scene, msg.get("tempo"), msg.get("signature"))

        # 3. One clip per stem, all starting together and playing the file exactly as rendered.
        placed = 0
        for track, st in targets:
            slot = track.clip_slots[index]
            if slot.has_clip:
                slot.delete_clip()
            if st.get("notes") is not None:
                length = max(1.0, float(st.get("length", 4.0)))
                slot.create_clip(length)
                clip = slot.clip
                if clip is not None:
                    specs = tuple(
                        Live.Clip.MidiNoteSpecification(pitch=int(p), start_time=float(b), duration=float(d),
                                                        velocity=float(v), mute=False)
                        for p, b, d, v in st["notes"])
                    if specs:
                        clip.add_new_notes(specs)
                    self._set(clip, "looping", False)
                    self._set(clip, "end_marker", length)
            else:
                if not hasattr(slot, "create_audio_clip"):
                    return {"ok": False, "error": "Esta versão do Live não cria clipes de áudio no Session (precisa do Live 12)"}
                slot.create_audio_clip(st["path"])
                clip = slot.clip
                if clip is not None:
                    self._whole_file(clip, st.get("seconds"))
            if clip is not None:
                clip.name = title
                if st.get("muted"):
                    self._set(clip, "muted", True)  # Clip Activator off: there, but silent until switched on
            placed += 1

        try:
            song.view.selected_scene = scene
        except Exception:
            pass
        detail = (", faixas criadas: %s" % ", ".join(created)) if created else ""
        where = "nova linha" if is_new_row else "linha"
        return {"ok": True, "scene": index,
                "message": "\"%s\" na %s %d do Session (%d clipes%s)" % (title, where, index + 1, placed, detail)}

    def _track_named(self, name, midi=False):
        """The audio (or MIDI) track called `name`; groups and tracks of the other kind don't count."""
        key = name.strip().lower()
        for track in self.song.tracks:
            if getattr(track, "is_foldable", False):
                continue
            is_midi = bool(getattr(track, "has_midi_input", False))
            if is_midi == bool(midi) and track.name.strip().lower() == key:
                return track
        return None

    def _set(self, obj, attr, value):
        try:
            setattr(obj, attr, value)
            return True
        except Exception as e:
            self._log("Sonidus: não consegui definir %s=%r: %r" % (attr, value, e))
            return False

    def _whole_file(self, clip, seconds=None):
        """Unwarped, from the file's first sample to its last.

        Live auto-warps long files when they are imported ("Auto-Warp Long Samples") and moves the start marker to
        the first downbeat it hears, a different spot in every stem; turning warping off keeps those markers.
        Stems rendered to the same length only stay in sync when every clip starts at sample 0.
        For unwarped clips the markers are in seconds."""
        self._set(clip, "warping", False)
        self._set(clip, "looping", False)
        length = None
        try:
            if clip.sample_length > 0 and clip.sample_rate > 0:
                length = clip.sample_length / float(clip.sample_rate)
        except Exception:
            pass
        if not length and seconds:
            length = float(seconds)
        if length:
            # A marker can never pass the other one: end out first, then start in, then the end again.
            self._set(clip, "end_marker", length)
            self._set(clip, "start_marker", 0.0)
            self._set(clip, "end_marker", length)
            self._set(clip, "loop_end", length)  # unlooped: the clip end
        else:
            self._set(clip, "start_marker", 0.0)
        self._set(clip, "loop_start", 0.0)  # unlooped: the clip start

    def _scene_for(self, title):
        """(index, new?) of the row named `title`; else the first empty row after the last one in use, so the
        set list keeps the order songs were added in; else a new row at the end."""
        song = self.song
        scenes = list(song.scenes)
        key = title.lower()
        for i, scene in enumerate(scenes):
            if scene.name.strip().lower() == key:
                return i, False
        last_used = -1
        for i, scene in enumerate(scenes):
            if scene.name.strip() or any(i < len(t.clip_slots) and t.clip_slots[i].has_clip for t in song.tracks):
                last_used = i
        index = last_used + 1
        if index >= len(scenes):
            song.create_scene(-1)
            index = len(song.scenes) - 1
        return index, True

    def _set_scene_tempo(self, scene, tempo, signature):
        """Launching the row switches Live to the song's tempo and meter (scene tempo, Live 11+)."""
        settings = []
        if tempo:
            settings += [("tempo", max(20.0, min(999.0, float(tempo)))), ("tempo_enabled", True)]
        if signature:
            settings += [("time_signature_numerator", int(signature)), ("time_signature_denominator", 4),
                         ("time_signature_enabled", True)]
        for attr, value in settings:
            if hasattr(scene, attr):
                try:
                    setattr(scene, attr, value)
                except Exception as e:
                    self._log("Sonidus: cena: não consegui definir %s: %r" % (attr, e))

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
