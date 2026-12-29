**English** | [Português (Brasil)](README.pt-BR.md)

# Sonidus

A Swiss Army knife for music editing, focused on building **VS** (multitracks/playbacks for live shows),
with AI running **100% locally**. It works as a **VST3** plugin (Ableton Live and other DAWs) and as a **standalone** app.

## Tools

| Tool | What it does | Models |
|---|---|---|
| **Separate stems** | Splits a song into per-instrument tracks, all with the same sample rate and exactly the same length as the original (summed, they rebuild the song). Empty stems are discarded. | BS-Roformer SW (6 stems), Mel-Roformer Karaoke (lead vocals × backing vocals), Demucs v4 ft (4 stems, fast), BS-Roformer (vocals/playback) |
| **Drums → MIDI** | Separates the drums into kick, snare, toms, hi-hat, ride and crash, detects each hit with velocity and writes a MIDI file on the General MIDI map (ready for a Drum Rack). Optionally exports each piece as audio. Accepts the drum track or the whole song. | MDX23C DrumSep + hit detection with a per-song learned bleed model |
| **Notes → MIDI** | Transcribes the notes (pitch, duration and velocity) of keyboard/piano, bass, guitar, others (synth, pad, strings) or vocals and writes a MIDI file at the project BPM. Acoustic piano uses a dedicated model that also captures the sustain pedal (CC64); Rhodes, synth, organ and pads use the generic model; bass is handled as a monophonic line. On guitar, the strings of a strum become a chord (up to 6 simultaneous notes); on "others", weak harmonics and bleed are discarded. Vocals (lead, backing or the whole vocal stem) become a melody, one note at a time: vibrato remains a single note, glissandos and "scoops" go into the target note and repeated syllables on the same pitch are split. Accepts the stem or the whole song (isolates the instrument first). | Transkun (piano), Basic Pitch (generic, bass, guitar, others), pYIN + Basic Pitch (vocals) |
| **MIDI → Sheet music** | Converts Sonidus MIDI (or any .mid) into **MusicXML** sheet music for MuseScore, Finale, Sibelius or Dorico: estimates the pulse and the measures from the notes (transcribed MIDI has no grid), detects time signature, pickup measure, swing (written straight with the "Swing" marking) and key, quantizes choosing per beat between eighth notes, sixteenth notes and triplets (triplets only where they really exist) and writes each instrument on its own staff: piano on a grand staff with hand splitting, bass in bass clef, guitar in treble 8vb, drums on a percussion staff with the usual notation (hi-hat as "x", kick, snare, toms, cymbals). Sustain pedal, ties across measures, rests and figures grouped by beat. **Band score** option: a single score with all the parts of the song, on the same measures. Also in the Studio (MIDI lane actions, shortcut **P**, and **Song score** in the song actions) and in the Library. | — (own algorithms, no new dependencies) |
| **Queue (multiple songs)** | Drop one or several songs (or a folder) on **Home**: the *Then* chips choose what runs on each one (*Stems only*, *+ Drums MIDI*, *+ Keys and bass MIDI*, *+ MIDI of everything*) and each song becomes a card with the progress of its chain. On the **Queue** page you can build the list with multi-select or a folder, reorder, choose the model and steps, follow each song (steps, time remaining), cancel one song or everything and retry what failed; the bottom bar shows the song and step in progress. | — (uses the tools above) |
| **Library** | History of everything ever processed (from any plugin instance or the standalone), with search. Open in the Studio, open the folder, remove from the list or delete the files. Transcriptions of a stem appear nested under the separation they came from. | — |
| **BPM, key and chords** | Finds the BPM, the beat and measure grid, the time signature, the key (with a confidence level) and the chords with the timing of each (C, Am7, G/B…, optionally simplified to major/minor). Shows everything in the panel with the chart measure by measure, and writes `Analise.json`, `Acordes.json`, the chord chart `Acordes.txt` and an `Acordes.mid` (block chords at the song's BPM, with the names as markers) that goes into the Studio and to Live with **+ Live**. It can run by itself after each separation; in the Studio, through the Actions list (key **B**) or the button on the Chords lane; with stems, it uses the bass to find the root. | Basic Pitch (notes) + own chroma/templates method with Viterbi; beats by Beat This! (librosa offline) |
| **Click and guides** | A click that follows the song's real beat grid (including the band's tempo variations), with the downbeat accented, optional eighth notes and a count-in. Detects the song's parts (Intro, Verse, Pre-chorus, Chorus, Bridge, Solo, Interlude, Ending) and records a **guide voice** (English or Portuguese, following the app language) that announces each part one measure ahead, plus the count-in ("one, two, three, four"). The sections appear on a lane in the Studio, where you can drag, rename, delete, create and recount the downbeat before **Render guides**. | Own beat tracker (librosa) or `analysis.analyze_rhythm` when available; Windows Maria/Daniel voice |
| **Transpose key** | Changes the key without changing the tempo. **Whole song**: creates a new song in the Library, *"<song> (Key D)"*, with the stems and MIDIs in the new key, the chords rewritten (chart, `Acordes.mid` and the chord lane, spelled in the new key: in D the bVI is Bb, not A#), the BPM and key analysis and the click grid; drums, click and guide go along unchanged (option to tune the drums). It opens in the Studio like any song and goes to Live/Session. **One track**: the transposed stem or MIDI becomes a new track of the song (muted, for comparison). Choose the new key by name (with the BPM and key analysis) or in semitones, from -12 to +12. In the Studio: **Transpose song** (key **T**) and **Transpose this track**. | Signalsmith Stretch (MIT, via `python-stretch`) for audio, with high timbre preserved on vocals; MIDI and chords by own code |
| **Export VS** | Gathers stems, click and guide into a stage-ready package, all aligned to the same sample, with the same length and rate: a numbered **folder of WAVs** (+ MIDI tempo map with the sections as markers and a CSV of markers), an **L/R file** (click and guide on one side, band in mono on the other), a **package for playback apps** (48 kHz/24-bit, English names) and/or **Ableton Live** (creates the tracks, the tempo and a locator per section). Each track can be included, muted (exports the file, but stays out of the L/R and muted in Live, e.g. a live bassist) or left out, with its own gain. The count-in always fits: the export starts on a measure start and adds the silence needed before the song. | — |
| **Studio** | DAW-style horizontal tracks: the waveform of each stem, drum MIDI per piece, piano roll for keyboard, bass, guitar, others and vocals (**→ MIDI** button on each stem with defined pitch), ruler, playhead, zoom (Ctrl+wheel) and scrolling. Plays the stems and MIDIs together and in sync (each MIDI track with its own instrument: piano, guitars, synthesizers, basses, drums…), with mute/solo/volume per track (space = play/pause) and per-audio-track effects (**FX** button). **Chords** and **sections** lanes above the tracks. Each track can be dragged to Live or created as a track with **+ Live**. | — |
| **Clean audio** (Tools, or "Clean audio" in a track's Actions) | Cleans a stem or a recording (dragged in, from the Library or from the selected track): removes noise (AI on vocals, spectral on instruments), reduces room reverb/echo, reduces bleed from other instruments, removes clicks and normalizes loudness (BS.1770, never above −1 dBFS). Three strengths. The result is a new file; when it comes from the Library, it appears in the Studio as a track derived from the song. | DeepFilterNet3 (ONNX, 8 MB, downloaded on first use) for noise on vocals; the rest is DSP (numpy/scipy) — see "Licenses" |

### Guide voice

The guide voice uses the voices that come with Windows (via SAPI): in English **Microsoft Zira** and **David**, in Portuguese **Maria** and **Daniel**:
nothing to download, and any section name works, including the ones renamed in the Studio. To use your own voice,
pick a folder with recordings, one file per phrase, named after the phrase: `Intro.wav`, `Verse.wav`, `Chorus.wav`, `Pre-chorus.wav`, `Bridge.wav`, `Outro.wav`… and `1.wav` to `4.wav`
(or `one.wav`, `two.wav`…) for the count-in. The Portuguese names (`Verso.wav`, `Refrão.wav`, `Pré-refrão.wav`, `Ponte.wav`, `Final.wav`, `um.wav`…) work too. Each recording replaces the Windows voice only for that phrase. Synthesized phrases are cached in
`%LOCALAPPDATA%\Sonidus\tts`.

Click and guides writes `<song> - Click.wav`, `<song> - Guia.wav` (aligned with the stems) and `<song> - Guias.json`
(beats, measures and sections), which the Studio edits and Export VS uses. If the click comes out at double (or half) the
tempo the band feels, use **Pulse → Half/Double** and generate again; if the downbeat is shifted, right-click
the Studio's sections lane → **This beat is the downbeat**.

### Processing queue

Each song has a chain of steps: the first separates the song and the following ones run on the stems it generated
(Drums → MIDI on the *Drums* stem, Keys on *Piano*, Bass on *Bass*). A step whose stem doesn't exist (separation
discards empty stems, and the 4-stem model has no piano) is **skipped**, not an error. Songs go in order,
one job at a time on the engine, so the first is ready while the others are still running.

The queue lives in the plugin session (in the processor, not in the window) and not in the engine:
- **closing the plugin window doesn't stop anything**: the session keeps sending the steps and each result goes into the Library
  (it is the engine that writes the history, with the transcriptions nested under the separation);
- if the engine restarts (update, crash) and loses the job in progress, the step is sent again;
- the queue is saved in the Live set / in the standalone's state: on reopening, what was left continues (a job that finished
  while the set was closed is reused if the engine still has it);
- if the plugin instance is removed, the job already on the engine finishes and goes to the Library; the
  following steps of that song don't run.

Where it shows up: the *Then* chips on Home and the steps on the Queue page are the same choice (setting `queueSteps`);
dropping several songs on the separation page also sends them to the Queue. In the Queue's results list, the jobs
of a queued song only appear when they finish (while they run, the song's row shows the progress).

New tools enter the queue with one line in `followUpSteps()` (`plugin/Source/Batch.cpp`): job type,
options and the input stem (empty = the original song; `"Piano|Keys"` = alternatives).

### Effects on Studio tracks (FX)

The **FX** button on an audio track opens a compact editor with high/low-pass filters, 4-band EQ, compressor,
saturation, delay, reverb, stereo width, gain and limiter (−1 dB ceiling), all with `juce::dsp`. The effect is heard
immediately, during play; **Hear original (A/B)** turns on the bypass. **Match volume to original** measures the whole song
through the chain (BS.1770) and compensates the gain, so the processed track keeps the loudness and balance of the mix.
Presets: Clean guide voice, Lead vocal, Punchy drums, Solid bass, Church ambience, Open keys,
Bright acoustic guitar, Radio effect. Each track's settings are saved in `%LOCALAPPDATA%\Sonidus\lane-fx.json`.

**Apply and create new track** renders the stem through the same chain (same code as the real-time one, same sample rate
and exact length) and the engine registers the file in the Library as derived from the song (job `fx`): it appears as a
new track in the Studio, ready for **+ Live**.

### Create tracks in Live with one click (+ Live)

A VST3 can't create tracks in the host, so Sonidus uses a Live **Remote Script** (`ableton/Sonidus`):

```powershell
scripts\install-live-script.ps1
```

Then **restart Live** and in **Preferences → Link, Tempo & MIDI → Control Surface** choose **Sonidus** (no MIDI ports).
The Studio shows "Live connected". Each **+ Live** creates a track at the end of the set with the clip at measure 1 of the Arrangement,
unwarped (all stems stay aligned sample by sample); the drum MIDI becomes a MIDI track with a drum kit, the keyboard one with a piano, the bass one with a bass,
the guitar one with a guitar, the others one with a pad and the vocals one with a choir/lead (the sustain pedal is applied to the note durations).
After updating Sonidus, run `scripts\install-live-script.ps1` again: the old Remote Script doesn't know the new instruments.

## Interface

Everything revolves around the **song**:

- **Home**: drop a file (or **Ctrl+O**) and choose the preset. Recent songs appear as cards with waveform, stems, MIDI and the progress of what is running.
- **Studio**: the open song. Select a track (click, ↑/↓) and the **Actions** panel shows what can be done with it (→ MIDI, create in Live, open the file) and with the whole song. The **Suggested next step** card proposes the next step, for example drums to MIDI after separation. The `⋯` on each track (or right-click) opens the same actions.
- **Queue**: the bottom bar always shows the current job, how many are queued and the last result (click to open). The Queue page has the full list.
- **Tools**: all the tools, including the ones that are coming.
- **Ctrl+K** searches songs, tools and actions. **?** shows the shortcuts.
- The window adapts to small sizes: the actions panel becomes a column of icons (**A** toggles).

### Language

The interface is in **English** by default. Portuguese (Brazil) is available: open **Settings** (the gear at the bottom of the left rail) → **Language** and restart Sonidus. You can also set the `SONIDUS_LANG` environment variable to `en` or `pt-BR`, which takes precedence over the saved choice. The engine follows the same language (job messages, guide voice, section names).

UI texts are written in English in the source with `tr ("...")` (`plugin/Source/I18n.h`); the Portuguese table lives in `plugin/Source/I18n.cpp` and the engine's in `engine/sonidus_engine/i18n.py`. To add a language, add a table in those two files.

File names written to disk keep their original names for compatibility with existing libraries (`<song> - Analise.json`, `- Guias.json`, `- Guia.wav`, `- Click.wav`); sections already saved keep their labels.

## Architecture

```
┌────────────── DAW / Standalone ──────────────┐         ┌──────────── Engine (Python) ────────────┐
│ JUCE plugin (C++)                            │  HTTP   │ FastAPI at 127.0.0.1:47821              │
│ - UI, drag files in and out                  │ ──────► │ - job queue (1 at a time on the GPU)    │
│ - reads the project BPM                      │ ◄────── │ - audio-separator (Roformer/Demucs/MDX) │
│ - starts the engine on demand                │ progress│ - PyTorch CUDA                          │
└──────────────────────────────────────────────┘         └─────────────────────────────────────────┘
```

Processing is offline (it doesn't run on the audio thread). The engine is a separate process: a model crash
never takes Ableton down, it is shared by all plugin instances and shuts down after 30 min idle.

- `engine/` – AI engine (Python 3.12, `uv`)
- `plugin/` – JUCE 8 plugin (CMake)
- `ableton/` – Live Remote Script (+ test with a simulated Live in `ableton/tests`)
- `scripts/` – setup, build and Remote Script installation

History: `%LOCALAPPDATA%\Sonidus\history.json` (written only by the engine, read directly by the plugin).

## Setup

Requirements: Windows 10/11, NVIDIA GPU recommended (runs on CPU, much slower), Visual Studio 2022 Build Tools (C++), CMake.

```powershell
scripts\setup-engine.ps1      # Python + PyTorch CUDA + libraries (≈4 GB), in the source's engine\ folder
scripts\build-plugin.ps1      # builds VST3 + Standalone
scripts\get-soundfont.ps1     # General MIDI bank for the Studio's MIDI tracks (≈31 MB, optional)
```

Where the plugin looks for the engine: `"engineDir"` in `%APPDATA%\Sonidus\settings.json` (`setup-engine.ps1` points it to
the source's `engine\`), then the per-user install at `%LOCALAPPDATA%\Sonidus\engine` and, only in a
development build, the `engine\` folder it was built from. `scripts\install-engine.ps1` installs the engine at that
fixed location, separate from the source (it is what the installer uses), and runs again to update. A build meant for distribution uses
`-DSONIDUS_DEV_ENGINE=OFF` in CMake, so the binary doesn't keep paths from the build machine.

### Windows installer

`scripts\build-installer.ps1` compiles the distribution build (`plugin\build-release`), assembles the files in
`installer\stage` and generates `installer\output\Sonidus-<version>-Setup.exe` with Inno Setup 6 (`installer\Sonidus.iss`;
`-StageOnly` to stop before Inno Setup). The installer puts the VST3 in `Common Files\VST3`, the app in
`Program Files\Sonidus`, installs the Remote Script and, for those who opt in, the engine in `%LOCALAPPDATA%\Sonidus\engine`
(Python and PyTorch, ≈5 GB, are downloaded at that moment; the installer stays small). Models are still downloaded
on the first use of each tool.

The bank goes to `engine\data\soundfonts` (the plugin also looks in `%APPDATA%\Sonidus\soundfonts` or in the
`"soundFont"` path in `%APPDATA%\Sonidus\settings.json`). Without it, the MIDI tracks play with a built-in synthesizer.

Models (≈0.7–1.6 GB each) are downloaded the first time each tool is used, to `%LOCALAPPDATA%\Sonidus\models`.

### Ableton Live

The build copies the VST3 to `%LOCALAPPDATA%\Programs\Common\VST3`. In Live: **Preferences → Plug-Ins →
turn on "Use VST3 Plug-In Custom Folder"** and point it to that folder (or run `build-plugin.ps1 -SystemVst3`
to copy to the system folder). Then **Rescan**. Sonidus appears under *Plug-Ins → Sonidus*.

Usage: put Sonidus on any track, drag a song from Live's browser (or from Explorer) into the
plugin, process it, and drag the results back to Live's tracks (the "All" chip creates one track per file).
The results are saved in the set and in `Documentos\Sonidus\<song>`.

## Development

```powershell
cd engine
.venv\Scripts\python -m sonidus_engine.cli separate musica.mp3 --preset full6 --out C:\tmp\out
.venv\Scripts\python -m sonidus_engine.cli drums2midi bateria.wav --opt bpm=120
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Piano.wav" --opt instrument=keys --opt model=piano
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Bass.wav" --opt instrument=bass
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Guitar.wav" --opt instrument=guitar   # or other
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Lead Vocals.wav" --opt instrument=vocals
.venv\Scripts\python -m sonidus_engine.cli midi2sheet "Musica - Piano.mid" --opt title="My song"
.venv\Scripts\python -m sonidus_engine.cli midi2sheet "Musica - Piano.mid" --opt "parts=Musica - Drums.mid;Musica - Bass.mid"
.venv\Scripts\python -m sonidus_engine.cli analyze musica.mp3                     # BPM, beats, time signature, key
.venv\Scripts\python -m sonidus_engine.cli chords "Musica - Bass.wav" --opt simplify=true   # + chords (uses the sibling stems)
.venv\Scripts\python -m sonidus_engine.cli click "Musica - Drums.wav" --opt count_in=2 --opt voice=daniel
.venv\Scripts\python -m sonidus_engine.cli vsexport "Musica - Drums.wav" --opt targets='["folder","lr","playback"]' --opt count_in=1
.venv\Scripts\python -m sonidus_engine.cli enhance "Musica - Vocals.wav" --opt denoise=true --opt debleed=true --opt strength=0.65
# denoise_engine: auto (AI on vocal files), ai (DeepFilterNet) or dsp (spectral)
.venv\Scripts\python tests\drum_benchmark.py --kit blueroom --out C:\tmp\bench   # accuracy against ground truth
.venv\Scripts\python tests\drum_tune.py --cache C:\tmp\tune                       # iterate on the heuristics
.venv\Scripts\python tests\notes_eval.py synth                                # vocals: synthetic melody with ground truth
.venv\Scripts\python tests\notes_eval.py stems "C:\...\Sonidus\Musica"        # notes: approximate metrics on real stems
```

`midi2sheet` options: `instrument` (`auto`, `piano`, `keys`, `bass`, `guitar`, `acoustic`, `vocals`, `drums`),
`quantize` (`auto`, `16`, `8`), `time_signature` (`auto`, `4/4`, `3/4`, `6/8`, `12/8`...), `bpm`, `key` (e.g. `Em`, `Bb major`),
`title`, `pedal` and `parts` (other MIDIs for the band score). Without `key`, the key comes from `<song> - Analise.json`
(BPM and key tool), otherwise from the analysis of the harmonic stem, otherwise from the notes. The sibling MIDIs of the same song
("Musica - X.mid") are used for the grid, measure 1 and the key, so that scores made separately line up.
The result is `<midi>.musicxml` (or `<song> - Partitura.musicxml` for the band) next to the MIDI.

Log of the engine started by the plugin: `%LOCALAPPDATA%\Sonidus\engine.log`.

`SONIDUS_DATA_DIR` changes the data folder (models, history, voice cache) of the engine **and** the plugin, useful for
testing with a scratch library. The UI renderer accepts `ui:<key>=<value>` for any remembered setting,
for example `SonidusSnapshot.exe out.png page=tool:export_vs ui:vsSong=<id>` (Export VS with a chosen song).
A test engine alongside the user's (without touching `Documentos\Sonidus` or the history) and the end-to-end queue
through the real plugin (the snapshot tool closes the window during the first song and writes the state at the end):

```powershell
$env:SONIDUS_OUTPUT_DIR = "C:\tmp\out"; $env:SONIDUS_HISTORY_FILE = "C:\tmp\history.json"
.venv\Scripts\python -m sonidus_engine.server --port 47911
$env:SONIDUS_ENGINE_PORT = "47911"
..\plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe C:\tmp\fila.png page=queue "queue=a.wav|b.mp3|c.wav" steps=drums,keys,bass model=full6 closeeditor
```
With `-DSONIDUS_BUILD_TOOLS=ON`, `SonidusFxRender.exe <in.wav> <out.wav> <preset> [--live]` renders a file with an
FX preset and shows peak/RMS before and after (`--live` compares with real-time processing in blocks);
`SonidusSnapshot.exe ... fx=<preset>` puts a preset on all the Studio's tracks (in memory only).
MIDI track instruments, without a host (renders what the Studio would play and measures CPU per block):

```powershell
plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe C:\tmp\pt.png playtest `
    "midi=Musica - Drums.mid" "midi=Musica - Piano.mid|gm:4" "audio=Musica - Drums.wav" mutestems `
    from=30 seconds=20 wav=C:\tmp\drums.wav       # seconds=all = whole song; log at C:\tmp\pt.log
```

## License

Copyright (C) 2026 DiasDoVini.

Sonidus is free and open-source software, under the [GNU Affero General Public License v3.0](LICENSE)
(AGPLv3): anyone may use, study, modify and redistribute it, including commercially, as long as they keep
the copyright notices and the author's credits, state what was changed and distribute modified versions under the
same license, with the source code (also when offered as a service over the network). JUCE and the VST3 SDK are used
under their open licenses (AGPLv3 and GPLv3), compatible with the AGPLv3.

## Model licenses

The full list, with the license of each package and each model weight, is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The separation weights are downloaded by `audio-separator` from the
authors' repositories, on the user's machine: Sonidus does not redistribute them. Four of them (BS-Roformer SW,
BS-Roformer vocals, Mel-Roformer Karaoke and MDX23C DrumSep) have no license declared by their authors; Sonidus,
free and open, keeps using these models and warns about it on first run. Anyone who wants to redistribute the
weights or sell something based on them should check with the authors. ADTOF (drum transcription) was evaluated and was **not** included because it is CC BY-NC-SA.

- **Transkun** (piano → MIDI): MIT, installed as a Python dependency with its own checkpoint.
- **Basic Pitch** (Spotify, generic/bass/guitar/others → MIDI, and confirmation of the vocal notes): Apache-2.0. The ONNX model and the note decoding are
  embedded in `engine/sonidus_engine/vendor/basic_pitch/` (with `LICENSE` and `NOTICE`), because the official package
  doesn't install on Python 3.12 since it depends on TensorFlow.
- **pYIN** (vocal pitch): librosa implementation (ISC), no weights to download.
- MuScriptor was evaluated and was **not** included because it has a non-commercial license. For vocals, CREPE (`torchcrepe`, MIT,
  ~72 MB) and FCPE (`torchfcpe`, MIT, ~40 MB) were left for a future evaluation (they require downloading weights); PESTO is LGPL-3.0.
- **MIDI → Sheet music** uses no external libraries. music21 (BSD) and partitura (Apache-2.0) were evaluated, but
  the quantization/notation of transcribed MIDI (with no grid) and the drum staff needed custom logic anyway.
  A preview of the score inside the plugin was **not** included: Verovio (the renderer) is **LGPL-3.0** and its SVG
  uses features that JUCE's parser doesn't draw; MuseScore and LilyPond are GPL. The MusicXML opens in the associated app.
- **BPM, key and chords** (`engine/sonidus_engine/analysis.py`): own method over the Basic Pitch notes (bass and treble
  chroma, key profiles, chord templates, Viterbi). Beats and measures: **Beat This!** (CPJKU,
  code and weights MIT, `beat-this` dependency); the `final0` checkpoint (~81 MB) is downloaded by the engine on the first analysis
  to `%LOCALAPPDATA%\Sonidus\models` (it appears as a job step). Without internet or without the package, it uses librosa (ISC).
  The madmom models and Chordino (NNLS) were discarded (non-commercial / GPL).
- Functions for other tools: `analysis.analyze_rhythm(path)` → `{bpm, beats, downbeats, time_signature}` and
  `analysis.analyze_key(path)` → `{key, mode, confidence}`.
- **Audio cleanup**: the restoration models that `audio-separator` downloads were evaluated and are **not** used:
  anvuew's de-reverb (GPL-3.0), Sucial's de-reverb/echo (CC BY-NC-SA), and aufr33's denoise, FoxJoy's VR models
  (UVR-DeNoise/De-Echo) and the bleed ones (Gabox, unwa) published without a license. That's why de-reverb, bleed reduction,
  click removal and loudness are own DSP.
- **DeepFilterNet3** (Hendrik Schröter et al., [Rikorose/DeepFilterNet](https://github.com/Rikorose/DeepFilterNet)),
  MIT **or** Apache-2.0, at your choice (code and weights): removes noise on vocals. The official ONNX export
  (`models/DeepFilterNet3_onnx.tar.gz`, 8 MB, checked by SHA-256) is downloaded to `%LOCALAPPDATA%\Sonidus\models\DeepFilterNet3`
  on first use; libDF's pre/post-processing was reimplemented in numpy (`engine/sonidus_engine/dfn.py`) because
  the `deepfilternet` package doesn't install on Python 3.12. Without internet, denoise uses the spectral method.
  Copyright Hendrik Schröter; license texts at
  [LICENSE-MIT](https://github.com/Rikorose/DeepFilterNet/blob/main/LICENSE-MIT) and
  [LICENSE-APACHE](https://github.com/Rikorose/DeepFilterNet/blob/main/LICENSE-APACHE).
- **Signalsmith Stretch** (Geraint Luff / Signalsmith Audio, audio transposition): MIT, through the `python-stretch` wrapper
  (MIT, engine dependency, ~100 KB wheel). Rubber Band (used by `pedalboard`) was discarded because it is GPL.
- **TinySoundFont** (plays the Studio's MIDI tracks): MIT, embedded in `plugin/Source/third_party/tsf/` (with `LICENSE`).
- **GeneralUser GS** v2.0.3 (S. Christian Collins, GM bank for the MIDI tracks): free to use, including commercially and in
  software; it is not in git, it is downloaded by `scripts\get-soundfont.ps1` together with the license. The author asks that sites not
  link directly to his files: a public installer should ship or host its own copy.
