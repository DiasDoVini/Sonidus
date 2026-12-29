[English](README.md) | **Português (Brasil)**

# Sonidus

Canivete suíço para edição de música com foco em montar **VS** (multitracks/playbacks para shows ao vivo),
com IA rodando **100% local**. Funciona como plugin **VST3** (Ableton Live e outras DAWs) e como app **standalone**.

## Ferramentas

| Ferramenta | O que faz | Modelos |
|---|---|---|
| **Separar stems** | Divide uma música em faixas por instrumento, todas com o mesmo sample rate e o mesmo tamanho exato da original (somadas, reconstroem a música). Stems vazios são descartados. | BS-Roformer SW (6 stems), Mel-Roformer Karaoke (voz principal × backing vocals), Demucs v4 ft (4 stems, rápido), BS-Roformer (voz/playback) |
| **Bateria → MIDI** | Separa a bateria em kick, caixa, tons, chimbal, ride e crash, detecta cada ataque com velocity e grava um MIDI no mapa General MIDI (pronto para Drum Rack). Opcionalmente exporta cada peça como áudio. Aceita a faixa de bateria ou a música inteira. | MDX23C DrumSep + detecção de ataques com modelo de vazamento aprendido por música |
| **Notas → MIDI** | Transcreve as notas (altura, duração e velocity) de teclado/piano, baixo, guitarra/violão, outros (synth, pad, cordas) ou voz e grava um MIDI no BPM do projeto. Piano acústico usa um modelo dedicado que também capta o pedal de sustain (CC64); Rhodes, synth, órgão e pads usam o modelo genérico; o baixo é tratado como linha monofônica. Na guitarra as cordas de uma batida viram um acorde (até 6 notas juntas); em "outros" harmônicos e vazamento fracos são descartados. A voz (principal, backing ou o stem de voz inteiro) vira uma melodia, uma nota por vez: vibrato continua sendo uma nota só, glissandos e "scoops" entram na nota de destino e sílabas repetidas na mesma altura são separadas. Aceita o stem ou a música inteira (isola o instrumento antes). | Transkun (piano), Basic Pitch (genérico, baixo, guitarra, outros), pYIN + Basic Pitch (voz) |
| **MIDI → Partitura** | Converte o MIDI do Sonidus (ou qualquer .mid) em partitura **MusicXML** para MuseScore, Finale, Sibelius ou Dorico: estima o pulso e os compassos a partir das notas (o MIDI transcrito não tem grid), detecta fórmula de compasso, anacruse, swing (escrito reto com a indicação "Swing") e tom, quantiza escolhendo por tempo entre colcheias, semicolcheias e tercinas (tercinas só onde existem de verdade) e escreve cada instrumento na sua pauta: piano em pauta dupla com divisão de mãos, baixo em clave de fá, guitarra/violão em sol 8vb, bateria em pauta de percussão com a notação usual (chimbal em "x", bumbo, caixa, tons, pratos). Pedal de sustain, ligaduras entre compassos, pausas e figuras agrupadas por tempo. Opção **partitura da banda**: uma partitura só com todas as partes da música, nos mesmos compassos. Também no Estúdio (ações da pista MIDI, atalho **P**, e **Partitura da música** nas ações da música) e na Biblioteca. | — (algoritmos próprios, sem dependências novas) |
| **Fila (várias músicas)** | Solte uma ou várias músicas (ou uma pasta) no **Início**: os chips *Depois* escolhem o que roda em cada uma (*Só stems*, *+ Bateria MIDI*, *+ Teclado e baixo MIDI*, *+ MIDI de tudo*) e cada música vira um card com o progresso da cadeia. Na página **Fila** dá para montar a lista com seleção múltipla ou pasta, reordenar, escolher modelo e etapas, acompanhar por música (etapas, tempo restante), cancelar uma música ou tudo e tentar de novo o que falhou; a barra de baixo mostra a música e a etapa em andamento. | — (usa as ferramentas acima) |
| **Biblioteca** | Histórico de tudo que já foi processado (de qualquer instância do plugin ou do standalone), com busca. Abrir no Estúdio, abrir a pasta, remover da lista ou excluir os arquivos. Transcrições de um stem aparecem aninhadas sob a separação de origem. | — |
| **BPM, tom e acordes** | Descobre o BPM, a grade de batidas e compassos, a fórmula de compasso, o tom (com grau de certeza) e os acordes com o tempo de cada um (C, Am7, G/B…, opcionalmente simplificados para maiores/menores). Mostra tudo no painel com a cifra compasso a compasso, e grava `Analise.json`, `Acordes.json`, a cifra `Acordes.txt` e um `Acordes.mid` (acordes em bloco no BPM da música, com os nomes como marcadores) que entra no Estúdio e vai para o Live com **+ Live**. Pode rodar sozinho depois de cada separação; no Estúdio, pela lista Ações (tecla **B**) ou pelo botão na faixa Acordes; com stems, usa o baixo para achar a fundamental. | Basic Pitch (notas) + método próprio de croma/templates com Viterbi; batidas pelo Beat This! (librosa sem internet) |
| **Click e guias** | Click que segue a grade real de tempos da música (inclusive as variações de andamento da banda), com o 1 do compasso acentuado, colcheias opcionais e contagem. Detecta as partes da música (Intro, Verso, Pré-refrão, Refrão, Ponte, Solo, Interlúdio, Final) e grava uma **voz guia** em português que anuncia cada parte um compasso antes, além da contagem ("um, dois, três, quatro"). As seções aparecem numa faixa no Estúdio, onde dá para arrastar, renomear, apagar, criar e recontar o 1 do compasso antes de **Renderizar guias**. | Rastreador de tempos próprio (librosa) ou `analysis.analyze_rhythm` quando disponível; voz Maria/Daniel do Windows |
| **Transpor tom** | Muda o tom sem mudar o andamento. **Música inteira**: cria uma música nova na Biblioteca, *"<música> (Tom D)"*, com os stems e os MIDIs no novo tom, os acordes reescritos (cifra, `Acordes.mid` e a faixa de acordes, grafados no tom novo: em D o bVI é Bb, não A#), a análise de BPM e tom e a grade do click; bateria, click e guia vão junto sem mudar (opção para afinar a bateria). Abre no Estúdio como qualquer música e vai para o Live/Session. **Uma pista**: o stem ou MIDI transposto vira uma pista nova da música (mutada, para comparar). Escolha o novo tom pelo nome (com a análise de BPM e tom) ou em semitons, de -12 a +12. No Estúdio: **Transpor a música** (tecla **T**) e **Transpor esta pista**. | Signalsmith Stretch (MIT, via `python-stretch`) para o áudio, com o timbre agudo preservado nas vozes; MIDI e acordes por código próprio |
| **Exportar VS** | Junta stems, click e guia num pacote pronto para o palco, tudo alinhado na mesma amostra, com a mesma duração e taxa: **pasta de WAVs** numerada (+ mapa de tempo MIDI com as seções como marcadores e CSV de marcadores), **arquivo L/R** (click e guia num lado, banda em mono no outro), **pacote para apps de playback** (48 kHz/24-bit, nomes em inglês) e/ou **Ableton Live** (cria as faixas, o tempo e um locator por seção). Cada pista pode ser incluída, mutada (exporta o arquivo, mas fica fora do L/R e mutada no Live, ex.: baixista ao vivo) ou deixada de fora, com ganho próprio. A contagem cabe sempre: a exportação começa num início de compasso e adiciona o silêncio necessário antes da música. | — |
| **Estúdio** | Pistas horizontais estilo DAW: forma de onda de cada stem, MIDI da bateria por peça, piano roll do teclado, baixo, guitarra, outros e voz (botão **→ MIDI** em cada stem com altura definida), régua, playhead, zoom (Ctrl+roda) e rolagem. Toca os stems e os MIDIs juntos e sincronizados (cada pista MIDI com instrumento próprio: piano, guitarras, sintetizadores, baixos, bateria…), com mudo/solo/volume por pista (espaço = play/pause) e efeitos por pista de áudio (botão **FX**). Faixas de **acordes** e de **seções** acima das pistas. Cada pista pode ser arrastada para o Live ou criada como faixa com **+ Live**. | — |
| **Tratar áudio** (Ferramentas, ou "Limpar áudio" nas Ações de uma pista) | Limpa um stem ou uma gravação (arrastado, da Biblioteca ou da pista selecionada): remove ruído (por IA em vozes, espectral nos instrumentos), reduz reverb/eco da sala, reduz vazamento de outros instrumentos, remove cliques e normaliza o loudness (BS.1770, sem passar de −1 dBFS). Três intensidades. O resultado é um arquivo novo; vindo da Biblioteca, aparece no Estúdio como pista derivada da música. | DeepFilterNet3 (ONNX, 8 MB, baixado no primeiro uso) para ruído em vozes; o resto é DSP (numpy/scipy) — veja "Licenças" |

### Voz guia

A voz guia usa as vozes em português que vêm com o Windows (**Microsoft Maria** e **Microsoft Daniel**, via SAPI):
nada para baixar, e qualquer nome de seção funciona, inclusive os renomeados no Estúdio. Para usar a sua própria voz,
escolha uma pasta com gravações, um arquivo por fala, com o nome da fala: `Intro.wav`, `Verso.wav`, `Refrão.wav`
(ou `refrao.wav`), `Pré-refrão.wav`, `Ponte.wav`, `Final.wav`… e `1.wav` a `4.wav` (ou `um.wav`, `dois.wav`…) para a
contagem. Cada gravação substitui a voz do Windows só naquela fala. As falas sintetizadas ficam em cache em
`%LOCALAPPDATA%\Sonidus\tts`.

O Click e guias grava `<música> - Click.wav`, `<música> - Guia.wav` (alinhados aos stems) e `<música> - Guias.json`
(tempos, compassos e seções), que o Estúdio edita e o Exportar VS usa. Se o click sair no dobro (ou na metade) do
andamento que a banda sente, use **Pulso → Metade/Dobro** e gere de novo; se o 1 do compasso estiver deslocado, clique
com o botão direito na faixa de seções do Estúdio → **Este tempo é o 1 do compasso**.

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

Onde aparece: os chips *Depois* do Início e as etapas da página Fila são a mesma escolha (setting `queueSteps`);
soltar várias músicas na página de separação também manda para a Fila. Na lista de resultados da Fila os jobs
de uma música da fila só aparecem quando terminam (enquanto rodam, a linha da música mostra o andamento).

Novas ferramentas entram na fila com uma linha em `followUpSteps()` (`plugin/Source/Batch.cpp`): tipo do job,
opções e o stem de entrada (vazio = a música original; `"Piano|Keys"` = alternativas).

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
sem warp (todos os stems ficam alinhados sample a sample); o MIDI de bateria vira uma faixa MIDI com um kit de bateria, o de teclado com um piano, o de baixo com um baixo,
o de guitarra com uma guitarra, o de outros com um pad e o de voz com um coro/lead (o pedal de sustain é aplicado à duração das notas).
Depois de atualizar o Sonidus rode de novo `scripts\install-live-script.ps1`: o Remote Script antigo não conhece os instrumentos novos.

## Interface

Tudo gira em torno da **música**:

- **Início**: solte um arquivo (ou **Ctrl+O**) e escolha o preset. As músicas recentes aparecem como cartões com forma de onda, stems, MIDI e o progresso do que está rodando.
- **Estúdio**: a música aberta. Selecione uma pista (clique, ↑/↓) e o painel **Ações** mostra o que dá para fazer com ela (→ MIDI, criar no Live, abrir o arquivo) e com a música inteira. O cartão **Próximo passo sugerido** propõe o passo seguinte, por exemplo a bateria em MIDI depois da separação. O `⋯` de cada pista (ou o clique direito) abre as mesmas ações.
- **Fila**: a barra de baixo sempre mostra o job atual, quantos estão na fila e o último resultado (clique para abrir). A página Fila tem a lista completa.
- **Ferramentas**: todas as ferramentas, incluindo as que estão por vir.
- **Ctrl+K** busca músicas, ferramentas e ações. **?** mostra os atalhos.
- A janela se adapta a tamanhos pequenos: o painel de ações vira uma coluna de ícones (**A** alterna).

Design system, atalhos e como uma nova feature se registra (sem editar o editor): [docs/ui-redesign/README.md](docs/ui-redesign/README.md).

### Idioma

A interface vem em **inglês** por padrão. O português (Brasil) está disponível: abra **Ajustes** (a engrenagem no fim da barra à esquerda) → **Idioma** e reinicie o Sonidus. Também dá para definir a variável de ambiente `SONIDUS_LANG` como `en` ou `pt-BR`, que vale mais que a escolha salva. A engine segue o mesmo idioma (mensagens dos jobs, voz guia, nomes das seções).

Os textos da interface estão em inglês no código com `tr ("...")` (`plugin/Source/I18n.h`); a tabela em português fica em `plugin/Source/I18n.cpp` e a da engine em `engine/sonidus_engine/i18n.py`.

Os nomes de arquivos gravados em disco mantêm os nomes originais por compatibilidade com bibliotecas existentes (`<música> - Analise.json`, `- Guias.json`, `- Guia.wav`, `- Click.wav`); seções já salvas mantêm seus nomes.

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
scripts\setup-engine.ps1      # Python + PyTorch CUDA + bibliotecas (≈4 GB), na pasta engine\ do código
scripts\build-plugin.ps1      # compila VST3 + Standalone
scripts\get-soundfont.ps1     # banco General MIDI das pistas MIDI do Estúdio (≈31 MB, opcional)
```

Onde o plugin procura a engine: `"engineDir"` de `%APPDATA%\Sonidus\settings.json` (o `setup-engine.ps1` aponta para
`engine\` do código), depois a instalação por usuário em `%LOCALAPPDATA%\Sonidus\engine` e, só em build de
desenvolvimento, a pasta `engine\` de onde foi compilado. `scripts\install-engine.ps1` instala a engine nesse lugar
fixo, separada do código (é o que o instalador usa), e roda de novo para atualizar. Um build para distribuir usa
`-DSONIDUS_DEV_ENGINE=OFF` no CMake, para o binário não guardar caminhos da máquina de build.

### Instalador Windows

`scripts\build-installer.ps1` compila o build de distribuição (`plugin\build-release`), monta os arquivos em
`installer\stage` e gera `installer\output\Sonidus-<versão>-Setup.exe` com o Inno Setup 6 (`installer\Sonidus.iss`;
`-StageOnly` para parar antes do Inno Setup). O instalador põe o VST3 em `Common Files\VST3`, o app em
`Program Files\Sonidus`, instala o Remote Script e, para quem instalou, a engine em `%LOCALAPPDATA%\Sonidus\engine`
(o Python e o PyTorch, ≈5 GB, são baixados nessa hora; o instalador fica pequeno). Os modelos continuam sendo baixados
no primeiro uso de cada ferramenta.

O banco vai para `engine\data\soundfonts` (o plugin também procura em `%APPDATA%\Sonidus\soundfonts` ou no
caminho `"soundFont"` de `%APPDATA%\Sonidus\settings.json`). Sem ele as pistas MIDI tocam com um sintetizador interno.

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
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Guitar.wav" --opt instrument=guitar   # ou other
.venv\Scripts\python -m sonidus_engine.cli notes2midi "Musica - Lead Vocals.wav" --opt instrument=vocals
.venv\Scripts\python -m sonidus_engine.cli midi2sheet "Musica - Piano.mid" --opt title="Minha música"
.venv\Scripts\python -m sonidus_engine.cli midi2sheet "Musica - Piano.mid" --opt "parts=Musica - Drums.mid;Musica - Bass.mid"
.venv\Scripts\python -m sonidus_engine.cli analyze musica.mp3                     # BPM, batidas, compasso, tom
.venv\Scripts\python -m sonidus_engine.cli chords "Musica - Bass.wav" --opt simplify=true   # + acordes (usa os stems irmãos)
.venv\Scripts\python -m sonidus_engine.cli click "Musica - Drums.wav" --opt count_in=2 --opt voice=daniel
.venv\Scripts\python -m sonidus_engine.cli vsexport "Musica - Drums.wav" --opt targets='["folder","lr","playback"]' --opt count_in=1
.venv\Scripts\python -m sonidus_engine.cli enhance "Musica - Vocals.wav" --opt denoise=true --opt debleed=true --opt strength=0.65
# denoise_engine: auto (IA em arquivos de voz), ai (DeepFilterNet) ou dsp (espectral)
.venv\Scripts\python tests\drum_benchmark.py --kit blueroom --out C:\tmp\bench   # precisão com gabarito
.venv\Scripts\python tests\drum_tune.py --cache C:\tmp\tune                       # iterar nas heurísticas
.venv\Scripts\python tests\notes_eval.py synth                                # voz: melodia sintética com gabarito
.venv\Scripts\python tests\notes_eval.py stems "C:\...\Sonidus\Musica"        # notas: métricas aproximadas em stems reais
```

Opções do `midi2sheet`: `instrument` (`auto`, `piano`, `keys`, `bass`, `guitar`, `acoustic`, `vocals`, `drums`),
`quantize` (`auto`, `16`, `8`), `time_signature` (`auto`, `4/4`, `3/4`, `6/8`, `12/8`...), `bpm`, `key` (ex.: `Em`, `Bb major`),
`title`, `pedal` e `parts` (outros MIDIs para a partitura da banda). Sem `key`, o tom vem de `<música> - Analise.json`
(ferramenta BPM e tom), senão da análise do stem harmônico, senão das notas. Os MIDIs irmãos da mesma música
("Musica - X.mid") são usados para o grid, o compasso 1 e o tom, para que partituras feitas em separado batam.
O resultado é `<midi>.musicxml` (ou `<música> - Partitura.musicxml` para a banda) ao lado do MIDI.

Log da engine iniciada pelo plugin: `%LOCALAPPDATA%\Sonidus\engine.log`.

`SONIDUS_DATA_DIR` troca a pasta de dados (modelos, histórico, cache de voz) da engine **e** do plugin, útil para
testar com uma biblioteca de rascunho. O renderizador de UI aceita `ui:<chave>=<valor>` para qualquer configuração
lembrada, por exemplo `SonidusSnapshot.exe out.png page=tool:export_vs ui:vsSong=<id>` (Exportar VS com uma música escolhida).
Engine de teste ao lado da do usuário (sem tocar em `Documentos\Sonidus` nem no histórico) e a fila de ponta a ponta
pelo plugin real (a ferramenta de snapshot fecha a janela durante a primeira música e grava o estado no fim):

```powershell
$env:SONIDUS_OUTPUT_DIR = "C:\tmp\out"; $env:SONIDUS_HISTORY_FILE = "C:\tmp\history.json"
.venv\Scripts\python -m sonidus_engine.server --port 47911
$env:SONIDUS_ENGINE_PORT = "47911"
..\plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe C:\tmp\fila.png page=queue "queue=a.wav|b.mp3|c.wav" steps=drums,keys,bass model=full6 closeeditor
```
Com `-DSONIDUS_BUILD_TOOLS=ON`, `SonidusFxRender.exe <in.wav> <out.wav> <preset> [--live]` renderiza um arquivo com um
preset de FX e mostra pico/RMS antes e depois (`--live` compara com o processamento em tempo real em blocos);
`SonidusSnapshot.exe ... fx=<preset>` põe um preset em todas as pistas do Estúdio (só em memória).
Instrumentos das pistas MIDI, sem host (renderiza o que o Estúdio tocaria e mede a CPU por bloco):

```powershell
plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe C:\tmp\pt.png playtest `
    "midi=Musica - Drums.mid" "midi=Musica - Piano.mid|gm:4" "audio=Musica - Drums.wav" mutestems `
    from=30 seconds=20 wav=C:\tmp\drums.wav       # seconds=all = música inteira; log em C:\tmp\pt.log
```

## Licença

Copyright (C) 2026 DiasDoVini.

O Sonidus é software livre e de código aberto, sob a [GNU Affero General Public License v3.0](LICENSE)
(AGPLv3): qualquer pessoa pode usar, estudar, modificar e redistribuir, inclusive comercialmente, desde que mantenha
os avisos de copyright e os créditos do autor, indique o que mudou e distribua as versões modificadas sob a
mesma licença, com o código-fonte (também quando oferecidas como serviço pela rede). O JUCE e o VST3 SDK são usados
sob as licenças abertas deles (AGPLv3 e GPLv3), compatíveis com a AGPLv3.

## Licenças dos modelos

A lista completa, com a licença de cada pacote e de cada peso de modelo, está em
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Os pesos de separação são baixados pelo `audio-separator` dos
repositórios dos autores, na máquina de quem usa: o Sonidus não os redistribui. Quatro deles (BS-Roformer SW,
BS-Roformer voz, Mel-Roformer Karaoke e MDX23C DrumSep) não têm licença declarada pelos autores; o Sonidus,
gratuito e aberto, continua usando esses modelos e avisa isso na primeira execução. Quem quiser redistribuir os
pesos ou vender algo baseado neles deve conferir com os autores. O ADTOF (transcrição de bateria) foi avaliado e **não** foi incluído por ser CC BY-NC-SA.

- **Transkun** (piano → MIDI): MIT, instalado como dependência Python com o próprio checkpoint.
- **Basic Pitch** (Spotify, genérico/baixo/guitarra/outros → MIDI, e confirmação das notas da voz): Apache-2.0. O modelo ONNX e a decodificação de notas estão
  embutidos em `engine/sonidus_engine/vendor/basic_pitch/` (com `LICENSE` e `NOTICE`), porque o pacote oficial
  não instala no Python 3.12 por depender do TensorFlow.
- **pYIN** (altura da voz): implementação do librosa (ISC), sem pesos para baixar.
- MuScriptor foi avaliado e **não** foi incluído por ter licença não comercial. Para a voz, CREPE (`torchcrepe`, MIT,
  ~72 MB) e FCPE (`torchfcpe`, MIT, ~40 MB) ficaram para uma avaliação futura (exigem baixar pesos); PESTO é LGPL-3.0.
- **MIDI → Partitura** não usa bibliotecas externas. music21 (BSD) e partitura (Apache-2.0) foram avaliados, mas
  a quantização/notação de MIDI transcrito (sem grid) e a pauta de bateria precisavam de lógica própria de qualquer jeito.
  Uma prévia da partitura dentro do plugin **não** foi incluída: o Verovio (renderizador) é **LGPL-3.0** e o SVG dele
  usa recursos que o parser do JUCE não desenha; MuseScore e LilyPond são GPL. O MusicXML abre no app associado.
- **BPM, tom e acordes** (`engine/sonidus_engine/analysis.py`): método próprio sobre as notas do Basic Pitch (croma de
  graves e agudos, perfis de tonalidade, templates de acordes, Viterbi). Batidas e compassos: **Beat This!** (CPJKU,
  código e pesos MIT, dependência `beat-this`); o checkpoint `final0` (~81 MB) é baixado pela engine na primeira análise
  para `%LOCALAPPDATA%\Sonidus\models` (aparece como etapa do job). Sem internet ou sem o pacote, usa o librosa (ISC).
  Os modelos do madmom e o Chordino (NNLS) foram descartados (não comercial / GPL).
- Funções para outras ferramentas: `analysis.analyze_rhythm(path)` → `{bpm, beats, downbeats, time_signature}` e
  `analysis.analyze_key(path)` → `{key, mode, confidence}`.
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
- **Signalsmith Stretch** (Geraint Luff / Signalsmith Audio, transposição de áudio): MIT, pelo wrapper `python-stretch`
  (MIT, dependência da engine, wheel de ~100 KB). Rubber Band (usado pelo `pedalboard`) foi descartado por ser GPL.
- **TinySoundFont** (toca as pistas MIDI do Estúdio): MIT, embutido em `plugin/Source/third_party/tsf/` (com `LICENSE`).
- **GeneralUser GS** v2.0.3 (S. Christian Collins, banco GM das pistas MIDI): uso livre, inclusive comercial e em
  software; não vai no git, é baixado por `scripts\get-soundfont.ps1` junto com a licença. O autor pede que sites não
  apontem direto para os arquivos dele: um instalador público deve levar ou hospedar a própria cópia.
