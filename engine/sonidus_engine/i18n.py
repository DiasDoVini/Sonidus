"""Tiny i18n layer: English is the default; Brazilian Portuguese (pt-BR) is an option.

The language comes from the environment variable SONIDUS_LANG ("pt", "pt-br", "pt_BR"... -> pt-BR; anything else or
unset -> "en"). The plugin sets it when it spawns the engine.

    t("Job not found")                      -> "Job not found" / "Job não encontrado"
    t("File not found: {src}", src=path)    -> str.format is applied after translating

Source strings are the English texts; `PT` maps each one to its Portuguese translation (a missing entry falls back
to the English text). Only text that reaches the user is translated; log messages are English only.
"""

import os


def lang() -> str:
    """"pt-BR" when SONIDUS_LANG asks for Brazilian Portuguese, else "en"."""
    v = os.environ.get("SONIDUS_LANG", "").strip().lower().replace("_", "-")
    return "pt-BR" if v == "pt" or v.startswith("pt-") else "en"


def is_pt() -> bool:
    return lang() == "pt-BR"


def t(en_text: str, **fmt) -> str:
    text = PT.get(en_text, en_text) if is_pt() else en_text
    return text.format(**fmt) if fmt else text


PT = {
    # -- jobs
    "Queued": "Na fila",
    "Starting": "Iniciando",
    "Done": "Concluído",
    "Error": "Erro",
    "Cancelled": "Cancelado",
    "Imported from folder": "Importado da pasta",
    "Unknown job type: {type}": "Tipo de job desconhecido: {type}",
    "Job not found": "Job não encontrado",
    "Item not found": "Item não encontrado",
    # -- shared errors
    "File not found: {src}": "Arquivo não encontrado: {src}",
    "Render not found: {path}": "Render não encontrado: {path}",
    "The MIDI has no notes": "O MIDI não tem notas",
    "Choose a .mid file": "Escolha um arquivo .mid",
    "Preparing audio": "Preparando áudio",
    "Writing": "Gravando",
    "Reading the audio": "Lendo o áudio",
    # -- analysis
    "Loading audio": "Carregando áudio",
    "Downloading the beat model (~80 MB, first time only)": "Baixando o modelo de batidas (~80 MB, só na primeira vez)",
    "Detecting beats and time signature": "Detectando batidas e compasso",
    "Detecting the key": "Detectando o tom",
    "Listening to the harmony": "Ouvindo a harmonia",
    "Chords ({n})": "Acordes ({n})",
    "Chord chart (.txt)": "Cifra (.txt)",
    "Chords": "Acordes",
    "Key: {key}  ·  {bpm:g} BPM  ·  {num}/{den}": "Tom: {key}  ·  {bpm:g} BPM  ·  {num}/{den}",
    "major": "maior",
    "minor": "menor",
    # -- drums
    "Isolating the drums from the song": "Isolando a bateria da música",
    "Separating the drum pieces (DrumSep)": "Separando peças da bateria (DrumSep)",
    "Detecting hits": "Detectando ataques",
    "Writing MIDI": "Gravando MIDI",
    "Drums MIDI ({n} notes, {bpm:.1f} BPM)": "Drums MIDI ({n} notas, {bpm:.1f} BPM)",
    # -- notes
    "Unknown instrument: {inst}": "Instrumento desconhecido: {inst}",
    "the keys": "o teclado",
    "the bass": "o baixo",
    "the guitar": "a guitarra",
    "the other instruments": "os outros instrumentos",
    "the voice": "a voz",
    "Isolating {what} from the song": "Isolando {what} da música",
    "Transcribing the notes (Transkun)": "Transcrevendo as notas (Transkun)",
    "Following the melody (pYIN + Basic Pitch)": "Acompanhando a melodia (pYIN + Basic Pitch)",
    "Transcribing the notes (Basic Pitch)": "Transcrevendo as notas (Basic Pitch)",
    "{label} MIDI ({n} notes, {bpm:.1f} BPM)": "{label} MIDI ({n} notas, {bpm:.1f} BPM)",
    # -- separation
    "Full (6 stems)": "Completo (6 stems)",
    "Vocals, drums, bass, guitar, piano and other — BS-Roformer SW":
        "Voz, bateria, baixo, guitarra, piano e outros — BS-Roformer SW",
    "Full + backing vocals": "Completo + backing vocals",
    "6 stems, with the vocals split into lead and backing vocals":
        "6 stems e a voz dividida em voz principal e backing vocals",
    "Fast (4 stems)": "Rápido (4 stems)",
    "Vocals, drums, bass and other — Demucs v4 fine-tuned": "Voz, bateria, baixo e outros — Demucs v4 fine-tuned",
    "Vocals / Playback": "Voz / Playback",
    "Separates just the vocals from the instrumental — BS-Roformer": "Separa só a voz do instrumental — BS-Roformer",
    "Unknown preset: {preset}": "Preset desconhecido: {preset}",
    "Writing stems": "Gravando stems",
    "Separating 6 stems (BS-Roformer)": "Separando 6 stems (BS-Roformer)",
    "Separating lead and backing vocals": "Separando voz principal e backing vocals",
    "Separating 4 stems (Demucs)": "Separando 4 stems (Demucs)",
    "Separating the vocals (BS-Roformer)": "Separando voz (BS-Roformer)",
    "empty: {stems}": "sem conteúdo: {stems}",
    # -- enhance
    "No treatment chosen": "Nenhum tratamento escolhido",
    "Removing clicks": "Removendo cliques",
    "{n} clicks": "{n} cliques",
    "Removing noise (AI)": "Removendo ruído (IA)",
    "noise: AI (DeepFilterNet)": "ruído: IA (DeepFilterNet)",
    "noise: spectral": "ruído: espectral",
    "Analyzing the spectrum": "Analisando o espectro",
    "Removing noise": "Removendo ruído",
    "Reducing reverb and echo": "Reduzindo reverb e eco",
    "Reducing bleed": "Reduzindo vazamento",
    "Normalizing loudness": "Normalizando loudness",
    " (limited by the peak)": " (limitado pelo pico)",
    "noise floor {before:.0f} → {after:.0f} dB": "ruído de fundo {before:.0f} → {after:.0f} dB",
    "Writing the new track": "Gravando a nova pista",
    "peak {peak:.1f} dBFS, {lufs:.1f} LUFS": "pico {peak:.1f} dBFS, {lufs:.1f} LUFS",
    # -- transpose
    "Choose a transposition between -12 and +12 semitones (not zero)":
        "Escolha uma transposição entre -12 e +12 semitons (diferente de zero)",
    "Key {key}": "Tom {key}",
    "Drums have no pitch: choose a track with notes": "Bateria não tem tom: escolha uma pista com notas",
    "Transposing the notes": "Transpondo as notas",
    "{n} notes, {st:+d} semitones": "{n} notas, {st:+d} semitons",
    "{tag} ({st:+d} semitones)": "{tag} ({st:+d} semitons)",
    "{st:+d} semitones": "{st:+d} semitons",
    "Changing the pitch of the audio": "Mudando o tom do áudio",
    "No song files to transpose": "Nenhum arquivo da música para transpor",
    "Changing the pitch: {label}": "Mudando o tom: {label}",
    "Transposing MIDI and chords": "Transpondo MIDI e acordes",
    "{done} stems transposed": "{done} stems transpostos",
    ", {copied} copied unchanged (drums, click, guide)": ", {copied} copiados sem mudar (bateria, click, guia)",
    "({st:+d} semitones) · {what}": "({st:+d} semitons) · {what}",
    # -- click and guides
    "Finding the tempo and time signature": "Encontrando os tempos e compassos",
    "Couldn't find a steady pulse in this song": "Não encontrei um pulso estável nesta música",
    "Detecting the song's sections": "Detectando as partes da música",
    "Reading the edited sections": "Lendo as seções editadas",
    "Reading the song": "Lendo a música",
    "Rendering the click and guide voice": "Gravando o click e a voz guia",
    "Sections ({n}, {bpm:.0f} BPM)": "Seções ({n}, {bpm:.0f} BPM)",
    "{n} sections": "{n} seções",
    "the count-in doesn't fit before the song (Export VS adds the room)":
        "a contagem não cabe antes da música (o Exportar VS adiciona o espaço)",
    "{n} own recordings": "{n} gravações próprias",
    "The file is in use (close it in Live or in the Studio): {name}":
        "O arquivo está em uso (feche-o no Live ou no Estúdio): {name}",
    "Section": "Seção",
    "One": "Um", "Two": "Dois", "Three": "Três", "Four": "Quatro", "Five": "Cinco", "Six": "Seis", "Seven": "Sete",
    "Windows voice didn't respond: {err}": "A voz do Windows não respondeu: {err}",
    # -- sections (stored/spoken labels; see sections.py)
    "Intro": "Intro", "Verse": "Verso", "Pre-chorus": "Pré-refrão", "Chorus": "Refrão", "Bridge": "Ponte",
    "Solo": "Solo", "Interlude": "Interlúdio", "Outro": "Final",
    # -- vsexport
    "Choose at least one export format": "Escolha pelo menos um formato de exportação",
    "All tracks are excluded from the export": "Todas as pistas estão fora da exportação",
    "Preparing the tracks": "Preparando as pistas",
    "Writing the tracks": "Gravando as pistas",
    "Tempo map and markers": "Mapa de tempo e marcadores",
    "Average tempo: {bpm:.1f} BPM  ·  time signature {ts}/4  ·  {sr} Hz":
        "Tempo médio: {bpm:.1f} BPM  ·  compasso {ts}/4  ·  {sr} Hz",
    "The song starts on bar {bar} ({time}) — {n} bar(s) of count-in before it":
        "A música começa no compasso {bar} ({time}) — contagem de {n} compasso(s) antes",
    "Sections:": "Seções:",
    "Multitrack ({n} tracks)": "Multitrack ({n} pistas)",
    "Playback-app package (48 kHz)": "Pacote para apps de playback (48 kHz)",
    "VS L/R (click on the left)": "VS L/R (click à esquerda)",
    "VS L/R (click on the right)": "VS L/R (click à direita)",
    "Live session": "Sessão do Live",
    "{n} tracks": "{n} pistas",
    "{sec:.1f}s before the song for the count-in": "{sec:.1f}s antes da música para a contagem",
    "stems {db:.1f} dB so they don't clip": "stems {db:.1f} dB para não distorcer",
    # -- sheet
    "Score": "Partitura",
    "Score {part}": "Partitura {part}",
    "Reading the MIDI": "Lendo o MIDI",
    "Finding the tempo, time signature and downbeat": "Encontrando tempo, compasso e cabeça do compasso",
    "Quantizing": "Quantizando",
    "Writing the score": "Escrevendo a partitura",
    "{label} ({bars} bars, {ts}{key})": "{label} ({bars} compassos, {ts}{key})",
    "Piano": "Piano", "Keys": "Teclado", "Bass": "Baixo", "Electric guitar": "Guitarra",
    "Acoustic guitar": "Violão", "Vocals": "Voz", "Melody": "Melodia", "Drums": "Bateria",
    "Kick": "Bumbo", "Rim": "Aro", "Snare": "Caixa", "Claps": "Palmas", "Floor tom": "Surdo",
    "Tom 1": "Tom 1", "Tom 2": "Tom 2",
    "Hi-hat": "Chimbal", "Open hi-hat": "Chimbal aberto", "Pedal hi-hat": "Chimbal (pé)",
    "Crash": "Prato de ataque", "China": "China", "Splash": "Splash", "Ride": "Condução",
    "Ride bell": "Cúpula", "Cowbell": "Cowbell", "Tambourine": "Pandeirola", "Percussion": "Percussão",
    "Pno.": "Pno.", "Kbd.": "Tecl.", "Bs.": "Bx.", "Gtr.": "Gtr.", "Ac. Gtr.": "Vl.", "Vox": "Voz", "Mel.": "Mel.",
    "Dr.": "Bat.",
}
