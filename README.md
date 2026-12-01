# Sonidus

Canivete suíço para edição de música com foco em montar **VS** (multitracks/playbacks para shows ao vivo),
com IA rodando **100% local**. Funciona como plugin **VST3** (Ableton Live e outras DAWs) e como app **standalone**.

## Ferramentas

| Ferramenta | O que faz | Modelos |
|---|---|---|
| **Separar stems** | Divide uma música em faixas por instrumento, todas com o mesmo sample rate e o mesmo tamanho exato da original (somadas, reconstroem a música). Stems vazios são descartados. | BS-Roformer SW (6 stems), Mel-Roformer Karaoke (voz principal × backing vocals), Demucs v4 ft (4 stems, rápido), BS-Roformer (voz/playback) |
| **Bateria → MIDI** | Separa a bateria em kick, caixa, tons, chimbal, ride e crash, detecta cada ataque com velocity e grava um MIDI no mapa General MIDI (pronto para Drum Rack). Opcionalmente exporta cada peça como áudio. Aceita a faixa de bateria ou a música inteira. | MDX23C DrumSep + detecção de ataques com modelo de vazamento aprendido por música |
| **Teclado & Baixo → MIDI** | Transcreve as notas (altura, duração e velocity) de teclado/piano ou baixo e grava um MIDI no BPM do projeto. Piano acústico usa um modelo dedicado que também capta o pedal de sustain (CC64); Rhodes, synth, órgão e pads usam o modelo genérico; o baixo é tratado como linha monofônica. Aceita o stem ou a música inteira (isola o instrumento antes). | Transkun (piano), Basic Pitch (genérico e baixo) |
| **Fila (várias músicas)** | Processa várias músicas de uma vez: escolha várias (seleção múltipla), uma pasta inteira, ou arraste várias para a ferramenta de separação. Reordene ou tire da lista, escolha o modelo e as etapas (presets como *Separar + MIDI de tudo*) e cada música é separada e depois passa pelas etapas seguintes nos próprios stems. Progresso por música, tempo restante da fila, cancelar uma música ou tudo, tentar de novo o que falhou. | — (usa as ferramentas acima) |
| **Biblioteca** | Histórico de tudo que já foi processado (de qualquer instância do plugin ou do standalone), com busca. Abrir no Estúdio, abrir a pasta, remover da lista ou excluir os arquivos. Transcrições de um stem aparecem aninhadas sob a separação de origem. | — |
| **Estúdio** | Pistas horizontais estilo DAW: forma de onda de cada stem, MIDI da bateria por peça, piano roll do teclado e do baixo, régua, playhead, zoom (Ctrl+roda) e rolagem. Toca os stems juntos e sincronizados, com mudo/solo/volume por pista (espaço = play/pause). Cada pista pode ser arrastada para o Live ou criada como faixa com **+ Live**. | — |

Em breve: BPM e tom, click e guias, exportação de VS.

### Fila de processamento

Cada música tem uma cadeia de etapas: a primeira separa a música e as seguintes rodam nos stems que ela gerou
(Bateria → MIDI no stem *Drums*, Teclado no *Piano*, Baixo no *Bass*). Uma etapa cujo stem não existe (a separação
descarta stems vazios, e o modelo de 4 stems não tem piano) é **pulada**, não dá erro. As músicas andam em ordem,
um job por vez na engine, então a primeira fica pronta enquanto as outras ainda rodam.

A fila vive na sessão do plugin (no processador, não na janela) e não na engine:
- **fechar a janela do plugin não para nada**: a sessão continua enviando as etapas e cada resultado entra na Biblioteca
  (é a engine que grava o histórico, com as transcrições aninhadas sob a separação);
- se a engine reiniciar (atualização, crash) e perder o job em andamento, a etapa é enviada de novo;
- a fila é salva no set do Live / no estado do standalone: ao reabrir, o que faltava continua (um job que terminou
  enquanto o set estava fechado é reaproveitado se a engine ainda o tiver);
- se a instância do plugin for removida, o job que já estava na engine termina e vai para a Biblioteca; as etapas
  seguintes daquela música não rodam.

Novas ferramentas entram na fila com uma linha em `followUpSteps()` (`plugin/Source/Batch.cpp`): tipo do job,
opções e o stem de entrada (vazio = a música original; `"Piano|Keys"` = alternativas).

### Criar faixas no Live com um clique (+ Live)

Um VST3 não consegue criar faixas no host, então o Sonidus usa um **Remote Script** do Live (`ableton/Sonidus`):

```powershell
scripts\install-live-script.ps1
```

Depois **reinicie o Live** e em **Preferências → Link, Tempo & MIDI → Control Surface** escolha **Sonidus** (sem portas MIDI).
O Estúdio mostra "Live conectado". Cada **+ Live** cria uma faixa no fim do set com o clipe no compasso 1 do Arrangement,
sem warp (todos os stems ficam alinhados sample a sample); o MIDI de bateria vira uma faixa MIDI com um kit de bateria, o de teclado com um piano e o de baixo com um baixo
(o pedal de sustain é aplicado à duração das notas).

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
.venv\Scripts\python tests\drum_benchmark.py --kit blueroom --out C:\tmp\bench   # precisão com gabarito
.venv\Scripts\python tests\drum_tune.py --cache C:\tmp\tune                       # iterar nas heurísticas
```

Log da engine iniciada pelo plugin: `%LOCALAPPDATA%\Sonidus\engine.log`.

Engine de teste ao lado da do usuário (sem tocar em `Documentos\Sonidus` nem no histórico) e a fila de ponta a ponta
pelo plugin real (a ferramenta de snapshot fecha a janela durante a primeira música e grava o estado no fim):

```powershell
$env:SONIDUS_OUTPUT_DIR = "C:\tmp\out"; $env:SONIDUS_HISTORY_FILE = "C:\tmp\history.json"
.venv\Scripts\python -m sonidus_engine.server --port 47911
$env:SONIDUS_ENGINE_PORT = "47911"
..\plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe C:\tmp\fila.png tool=3 "queue=a.wav|b.mp3|c.wav" steps=drums,keys,bass model=full6 closeeditor
```

## Licenças dos modelos

Os pesos são baixados pelo `audio-separator` dos repositórios dos autores; verifique a licença de cada modelo antes
de distribuir comercialmente. O ADTOF (transcrição de bateria) foi avaliado e **não** foi incluído por ser CC BY-NC-SA.

- **Transkun** (piano → MIDI): MIT, instalado como dependência Python com o próprio checkpoint.
- **Basic Pitch** (Spotify, genérico/baixo → MIDI): Apache-2.0. O modelo ONNX e a decodificação de notas estão
  embutidos em `engine/sonidus_engine/vendor/basic_pitch/` (com `LICENSE` e `NOTICE`), porque o pacote oficial
  não instala no Python 3.12 por depender do TensorFlow.
- MuScriptor foi avaliado e **não** foi incluído por ter licença não comercial.
