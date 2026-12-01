# Sonidus

Canivete suíço para edição de música com foco em montar **VS** (multitracks/playbacks para shows ao vivo),
com IA rodando **100% local**. Funciona como plugin **VST3** (Ableton Live e outras DAWs) e como app **standalone**.

## Ferramentas

| Ferramenta | O que faz | Modelos |
|---|---|---|
| **Separar stems** | Divide uma música em faixas por instrumento, todas com o mesmo sample rate e o mesmo tamanho exato da original (somadas, reconstroem a música). Stems vazios são descartados. | BS-Roformer SW (6 stems), Mel-Roformer Karaoke (voz principal × backing vocals), Demucs v4 ft (4 stems, rápido), BS-Roformer (voz/playback) |
| **Bateria → MIDI** | Separa a bateria em kick, caixa, tons, chimbal, ride e crash, detecta cada ataque com velocity e grava um MIDI no mapa General MIDI (pronto para Drum Rack). Opcionalmente exporta cada peça como áudio. Aceita a faixa de bateria ou a música inteira. | MDX23C DrumSep + detecção de ataques com modelo de vazamento aprendido por música |
| **Teclado & Baixo → MIDI** | Transcreve as notas (altura, duração e velocity) de teclado/piano ou baixo e grava um MIDI no BPM do projeto. Piano acústico usa um modelo dedicado que também capta o pedal de sustain (CC64); Rhodes, synth, órgão e pads usam o modelo genérico; o baixo é tratado como linha monofônica. Aceita o stem ou a música inteira (isola o instrumento antes). | Transkun (piano), Basic Pitch (genérico e baixo) |
| **Biblioteca** | Histórico de tudo que já foi processado (de qualquer instância do plugin ou do standalone), com busca. Abrir no Estúdio, abrir a pasta, remover da lista ou excluir os arquivos. Transcrições de um stem aparecem aninhadas sob a separação de origem. | — |
| **Estúdio** | Pistas horizontais estilo DAW: forma de onda de cada stem, MIDI da bateria por peça, piano roll do teclado e do baixo, régua, playhead, zoom (Ctrl+roda) e rolagem. Toca os stems juntos e sincronizados, com mudo/solo/volume por pista (espaço = play/pause). Cada pista pode ser arrastada para o Live ou criada como faixa com **+ Live**. O botão **FX** de cada pista (ou **F**, ou "Tratar áudio: EQ, compressor, reverb" nas Ações da pista) abre a cadeia de efeitos (abaixo). | — |
| **Tratar áudio** (Ferramentas, ou "Limpar áudio" nas Ações de uma pista) | Limpa um stem ou uma gravação (arrastado, da Biblioteca ou da pista selecionada): remove ruído (por IA em vozes, espectral nos instrumentos), reduz reverb/eco da sala, reduz vazamento de outros instrumentos, remove cliques e normaliza o loudness (BS.1770, sem passar de −1 dBFS). Três intensidades. O resultado é um arquivo novo; vindo da Biblioteca, aparece no Estúdio como pista derivada da música. | DeepFilterNet3 (ONNX, 8 MB, baixado no primeiro uso) para ruído em vozes; o resto é DSP (numpy/scipy) — veja "Licenças" |

Em breve: BPM e tom, click e guias, exportação de VS.

### Efeitos nas pistas do Estúdio (FX)

O botão **FX** de uma pista de áudio abre um editor compacto com passa-altas/baixas, EQ de 4 bandas, compressor,
saturação, delay, reverb, largura estéreo, ganho e limitador (teto −1 dB), tudo com `juce::dsp`. O efeito é ouvido
na hora, durante o play; **Ouvir original (A/B)** liga o bypass. **Igualar volume ao original** mede a música inteira
pela cadeia (BS.1770) e compensa o ganho, para a pista tratada manter o loudness e o equilíbrio da mix.
Presets: Voz guia limpa, Voz principal, Bateria punch, Baixo firme, Ambiência de igreja, Teclado aberto,
Violão brilhante, Efeito rádio. Os ajustes de cada pista ficam salvos em `%LOCALAPPDATA%\Sonidus\lane-fx.json`.

**Aplicar e criar nova pista** renderiza o stem pela mesma cadeia (mesmo código do tempo real, mesmo sample rate
e tamanho exato) e a engine registra o arquivo na Biblioteca como derivado da música (job `fx`): ele aparece como
nova pista no Estúdio, pronto para **+ Live**.

### Criar faixas no Live com um clique (+ Live)

Um VST3 não consegue criar faixas no host, então o Sonidus usa um **Remote Script** do Live (`ableton/Sonidus`):

```powershell
scripts\install-live-script.ps1
```

Depois **reinicie o Live** e em **Preferências → Link, Tempo & MIDI → Control Surface** escolha **Sonidus** (sem portas MIDI).
O Estúdio mostra "Live conectado". Cada **+ Live** cria uma faixa no fim do set com o clipe no compasso 1 do Arrangement,
sem warp (todos os stems ficam alinhados sample a sample); o MIDI de bateria vira uma faixa MIDI com um kit de bateria, o de teclado com um piano e o de baixo com um baixo
(o pedal de sustain é aplicado à duração das notas).

## Interface

Tudo gira em torno da **música**:

- **Início**: solte um arquivo (ou **Ctrl+O**) e escolha o preset. As músicas recentes aparecem como cartões com forma de onda, stems, MIDI e o progresso do que está rodando.
- **Estúdio**: a música aberta. Selecione uma pista (clique, ↑/↓) e o painel **Ações** mostra o que dá para fazer com ela (→ MIDI, criar no Live, abrir o arquivo) e com a música inteira. O cartão **Próximo passo sugerido** propõe o passo seguinte, por exemplo a bateria em MIDI depois da separação. O `⋯` de cada pista (ou o clique direito) abre as mesmas ações.
- **Fila**: a barra de baixo sempre mostra o job atual, quantos estão na fila e o último resultado (clique para abrir). A página Fila tem a lista completa.
- **Ferramentas**: todas as ferramentas, incluindo as que estão por vir.
- **Ctrl+K** busca músicas, ferramentas e ações. **?** mostra os atalhos.
- A janela se adapta a tamanhos pequenos: o painel de ações vira uma coluna de ícones (**A** alterna).

Design system, atalhos e como uma nova feature se registra (sem editar o editor): [docs/ui-redesign/README.md](docs/ui-redesign/README.md).

## Arquitetura

```
┌────────────── DAW / Standalone ──────────────┐         ┌──────────── Engine (Python) ────────────┐
│ Plugin JUCE (C++)                            │  HTTP   │ FastAPI em 127.0.0.1:47821              │
│ - UI, arrastar arquivos para dentro e p/ fora│ ──────► │ - fila de jobs (1 por vez na GPU)       │
│ - lê o BPM do projeto                        │ ◄────── │ - audio-separator (Roformer/Demucs/MDX) │
│ - inicia a engine sob demanda                │ progresso│ - PyTorch CUDA                          │
└──────────────────────────────────────────────┘         └─────────────────────────────────────────┘
```

O processamento é offline (não roda no thread de áudio). A engine é um processo separado: um crash de modelo
nunca derruba o Ableton, ela é compartilhada por todas as instâncias do plugin e se encerra após 30 min ociosa.

- `engine/` – engine de IA (Python 3.12, `uv`)
- `plugin/` – plugin JUCE 8 (CMake)
- `ableton/` – Remote Script do Live (+ teste com Live simulado em `ableton/tests`)
- `scripts/` – setup, build e instalação do Remote Script

Histórico: `%LOCALAPPDATA%\Sonidus\history.json` (escrito só pela engine, lido direto pelo plugin).

## Setup

Requisitos: Windows 10/11, GPU NVIDIA recomendada (roda em CPU, bem mais lento), Visual Studio 2022 Build Tools (C++), CMake.

```powershell
scripts\setup-engine.ps1      # Python + PyTorch CUDA + bibliotecas (≈4 GB)
scripts\build-plugin.ps1      # compila VST3 + Standalone
```

Os modelos (≈0,7–1,6 GB cada) são baixados na primeira vez que cada ferramenta é usada, em `%LOCALAPPDATA%\Sonidus\models`.

### Ableton Live

O build copia o VST3 para `%LOCALAPPDATA%\Programs\Common\VST3`. No Live: **Preferências → Plug-Ins →
ativar "Use VST3 Plug-In Custom Folder"** e apontar para essa pasta (ou rode `build-plugin.ps1 -SystemVst3`
para copiar para a pasta do sistema). Depois **Rescan**. O Sonidus aparece em *Plug-Ins → Sonidus*.

Uso: coloque o Sonidus em qualquer faixa, arraste uma música do navegador do Live (ou do Explorer) para dentro do
plugin, processe, e arraste os resultados de volta para as faixas do Live (o chip "Todos" cria uma faixa por arquivo).
Os resultados ficam salvos no set e em `Documentos\Sonidus\<música>`.

## Desenvolvimento

```powershell
cd engine
.venv\Scripts\python -m sonidus_engine.cli separate musica.mp3 --preset full6 --out C:\tmp\out
.venv\Scripts\python -m sonidus_engine.cli drums2midi bateria.wav --opt bpm=120
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Piano.wav" --opt instrument=keys --opt model=piano
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Bass.wav" --opt instrument=bass
.venv\Scripts\python -m sonidus_engine.cli enhance "Musica - Vocals.wav" --opt denoise=true --opt debleed=true --opt strength=0.65
# denoise_engine: auto (IA em arquivos de voz), ai (DeepFilterNet) ou dsp (espectral)
.venv\Scripts\python tests\drum_benchmark.py --kit blueroom --out C:\tmp\bench   # precisão com gabarito
.venv\Scripts\python tests\drum_tune.py --cache C:\tmp\tune                       # iterar nas heurísticas
```

Log da engine iniciada pelo plugin: `%LOCALAPPDATA%\Sonidus\engine.log`.

Com `-DSONIDUS_BUILD_TOOLS=ON`, `SonidusFxRender.exe <in.wav> <out.wav> <preset> [--live]` renderiza um arquivo com um
preset de FX e mostra pico/RMS antes e depois (`--live` compara com o processamento em tempo real em blocos);
`SonidusSnapshot.exe ... fx=<preset>` põe um preset em todas as pistas do Estúdio (só em memória).

## Licenças dos modelos

Os pesos são baixados pelo `audio-separator` dos repositórios dos autores; verifique a licença de cada modelo antes
de distribuir comercialmente. O ADTOF (transcrição de bateria) foi avaliado e **não** foi incluído por ser CC BY-NC-SA.

- **Transkun** (piano → MIDI): MIT, instalado como dependência Python com o próprio checkpoint.
- **Basic Pitch** (Spotify, genérico/baixo → MIDI): Apache-2.0. O modelo ONNX e a decodificação de notas estão
  embutidos em `engine/sonidus_engine/vendor/basic_pitch/` (com `LICENSE` e `NOTICE`), porque o pacote oficial
  não instala no Python 3.12 por depender do TensorFlow.
- MuScriptor foi avaliado e **não** foi incluído por ter licença não comercial.
- **Tratamento de áudio**: os modelos de restauração que o `audio-separator` baixa foram avaliados e **não** são usados:
  de-reverb do anvuew (GPL-3.0), de-reverb/eco do Sucial (CC BY-NC-SA), e denoise do aufr33, modelos VR do FoxJoy
  (UVR-DeNoise/De-Echo) e de vazamento (Gabox, unwa) publicados sem licença. Por isso de-reverb, vazamento,
  cliques e loudness são DSP próprio.
- **DeepFilterNet3** (Hendrik Schröter et al., [Rikorose/DeepFilterNet](https://github.com/Rikorose/DeepFilterNet)),
  MIT **ou** Apache-2.0, à escolha (código e pesos): remove ruído em vozes. O export ONNX oficial
  (`models/DeepFilterNet3_onnx.tar.gz`, 8 MB, conferido por SHA-256) é baixado para `%LOCALAPPDATA%\Sonidus\models\DeepFilterNet3`
  no primeiro uso; o pré/pós-processamento do libDF foi reimplementado em numpy (`engine/sonidus_engine/dfn.py`) porque
  o pacote `deepfilternet` não instala no Python 3.12. Sem internet, o denoise usa o método espectral.
  Copyright Hendrik Schröter; textos das licenças em
  [LICENSE-MIT](https://github.com/Rikorose/DeepFilterNet/blob/main/LICENSE-MIT) e
  [LICENSE-APACHE](https://github.com/Rikorose/DeepFilterNet/blob/main/LICENSE-APACHE).
