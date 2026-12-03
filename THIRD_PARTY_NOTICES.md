# Componentes de terceiros

O Sonidus usa os componentes abaixo. Este arquivo diz o que vai **dentro** do Sonidus (código no repositório ou no
binário), o que é **instalado** junto (pacotes Python da engine) e o que é **baixado** no primeiro uso (pesos de
modelos e o banco de sons). Levantamento de 2026-12-03, com as versões do `engine/uv.lock` e do `plugin/CMakeLists.txt`.
Isto não é parecer jurídico: antes de distribuir, confira os textos oficiais de cada licença.

## Embutidos no plugin e na engine

| Componente | Uso | Licença | Onde |
|---|---|---|---|
| [JUCE](https://github.com/juce-framework/JUCE) 8.0.9 | Framework do plugin e do app | AGPLv3 **ou** licença comercial JUCE | Baixado pelo CMake (`FetchContent`) |
| VST3 SDK (dentro do JUCE 8.0.9) | Formato VST3 | GPLv3 **ou** licença proprietária Steinberg | Idem |
| [TinySoundFont](https://github.com/schellingb/TinySoundFont) | Toca as pistas MIDI do Estúdio | MIT | `plugin/Source/third_party/tsf/` (com `LICENSE`) |
| [Basic Pitch](https://github.com/spotify/basic-pitch) 0.4.0 (modelo ONNX e decodificação de notas) | Áudio → MIDI, notas para BPM/tom/acordes | Apache-2.0, Copyright 2022 Spotify AB | `engine/sonidus_engine/vendor/basic_pitch/` (com `LICENSE` e `NOTICE`) |

## Pacotes Python da engine (instalados pelo `uv sync`)

| Pacote | Versão | Licença |
|---|---|---|
| torch / torchaudio | 2.11.0 | BSD-3-Clause |
| audio-separator | 0.47.0 | MIT |
| onnxruntime | 1.31.0 | MIT |
| fastapi | 0.143.2 | MIT |
| uvicorn | 0.54.0 | BSD-3-Clause |
| librosa | 1.0.0 | ISC |
| soundfile | 0.14.0 | BSD-3-Clause |
| mido | 1.3.3 | MIT |
| numpy | 2.5.4 | BSD-3-Clause (e partes 0BSD, MIT, Zlib, CC0-1.0) |
| scipy | 1.18.1 | BSD-3-Clause |
| audioread | 3.1.0 | MIT |
| imageio-ffmpeg | 0.6.0 | BSD-2-Clause (o pacote). **Atenção:** o binário do ffmpeg que ele baixa é um build GPL; só é usado quando não há ffmpeg no PATH. Não redistribuir esse binário no instalador sem conferir |
| transkun (com o checkpoint `2.0.pt` incluído no pacote) | 2.0.1 | MIT |
| beat-this | 1.1.0 | MIT (código e pesos) |
| python-stretch (Signalsmith Stretch) | 0.3.1 | MIT |
| moduleconf | 0.1.4 | MIT |

As dependências indiretas seguem no `engine/uv.lock`. CUDA e cuDNN vêm nas wheels do PyTorch, sob os termos da NVIDIA.

## Baixados no primeiro uso

O Sonidus não redistribui estes arquivos: a engine baixa cada um da fonte original para `%LOCALAPPDATA%\Sonidus\models`
(ou a pasta de modelos do `audio-separator`), na máquina de quem usa.

| Arquivo | Uso | Fonte | Licença dos pesos |
|---|---|---|---|
| Beat This! `final0.ckpt` (~81 MB) | Batidas e compassos | CPJKU (JKU Linz) | MIT |
| DeepFilterNet3 ONNX (8 MB, conferido por SHA-256) | Ruído em vozes | Rikorose/DeepFilterNet | MIT **ou** Apache-2.0 |
| GeneralUser GS v2.0.3 | Banco GM das pistas MIDI | S. Christian Collins | Uso livre, inclusive comercial e em software. O autor pede que sites não apontem direto para os arquivos dele: um instalador público deve hospedar a própria cópia |
| `htdemucs_ft` (Demucs v4 fine-tuned) | Preset "Rápido (4 stems)" | Meta (facebookresearch/demucs), via `audio-separator` | Repositório sob MIT; a Meta não publicou licença separada para os pesos, e eles foram treinados no MUSDB18 (dados para pesquisa). Melhor opção disponível, mas não 100% clara |
| `BS-Roformer-SW.ckpt` | 6 stems (presets "Completo") | Reenvio no Hugging Face; o autor original apagou a conta | **Não declarada.** Cópias dizem MIT, mas o MIT delas cobre só o código |
| `model_bs_roformer_ep_317_sdr_12.9755.ckpt` | Voz / instrumental | viperx, distribuído pelo UVR e pelo `audio-separator` | **Não declarada** pelo autor; reempacotadores afirmam MIT |
| `mel_band_roformer_karaoke_becruily.ckpt` | Voz principal × backing vocals | becruily (Hugging Face) | **Não declarada** |
| `MDX23C-DrumSep-aufr33-jarredou.ckpt` | Peças da bateria (bumbo, caixa, tons, pratos) | aufr33 e jarredou (GitHub Release) | **Não declarada**; um espelho marca o repositório como CC BY-NC-SA 4.0 |

### Avaliados e descartados

- ADTOF (bateria → MIDI): CC BY-NC-SA. MuScriptor: não comercial. Modelos do madmom e Chordino: não comercial / GPL.
- Restauração do `audio-separator`: de-reverb do anvuew (GPL-3.0), do Sucial (CC BY-NC-SA); denoise do aufr33, VR do
  FoxJoy, Gabox e unwa publicados sem licença. Por isso de-reverb, vazamento, cliques e loudness são DSP próprio.
- Rubber Band (GPL), Verovio (LGPL-3.0), MuseScore e LilyPond (GPL), PESTO (LGPL-3.0).

## Modelos sem licença declarada

Decisão de 2026-12-03: o Sonidus é gratuito e de código aberto (AGPLv3, veja o [LICENSE](LICENSE)) e continua
usando os quatro modelos de separação marcados como "não declarada" nos presets em que são os melhores. Ele não
redistribui esses pesos: cada um é baixado da fonte original na máquina de quem usa, e a primeira execução avisa que
os autores não publicaram uma licença. Quem for redistribuir os pesos ou usar o Sonidus comercialmente deve conferir
com os autores; o `htdemucs_ft` (Demucs, Meta) é a alternativa mais clara.
