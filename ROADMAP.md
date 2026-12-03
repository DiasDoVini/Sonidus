# Sonidus: roadmap de lançamento

<!-- pm:kanban-note -->
> **Acompanhamento:** o andamento de cada item deste roadmap fica no kanban local (`pm status`; veja a seção "Gestão do projeto" no CLAUDE.md). Este arquivo é a estratégia; o quadro é o estado.

Auditoria de 2026-12-03, feita só por leitura (sem build, sem testes executados, sem alteração de código).

## Estado atual

**Status:** alpha. Funciona na máquina do autor (Windows 11, GPU NVIDIA, Ableton Live 12.4.16), mas ainda não pode ser instalado por outra pessoa. **Pronto para lançar:** cerca de 40%.

- **O que existe:** plugin VST3 e app standalone (JUCE 8.0.9, C++20), engine de IA local (Python 3.12, FastAPI em `127.0.0.1:47821`, PyTorch CUDA) e Remote Script do Ableton Live (`ableton/Sonidus`, TCP local em 47822).
- **Ferramentas:** separação de stems, bateria e notas para MIDI, MIDI para partitura (MusicXML), fila de várias músicas, biblioteca, BPM/tom/acordes, click e voz guia, transposição, exportação de VS, Estúdio com FX por pista, tratamento de áudio e envio para o Arrangement e o Session do Live.
- **Tamanho:** cerca de 19 mil linhas no plugin e 8,6 mil na engine e no Remote Script; 34 commits; `README.md` extenso, com licenças dos componentes anotadas.
- **Testes:** só `ableton/tests/test_bridge.py` (Live simulado). Em `engine/tests/` há benchmarks e ferramentas de avaliação, não uma suíte de regressão. Não há testes do plugin nem CI.
- **Pendência de verificação:** a correção do envio para o Session (clipes começando na amostra 0 e pistas MIDI indo junto) passou no Live simulado, mas não foi testada no Live real.
- **Empacotamento:** não existe instalador. O binário guarda o caminho da pasta `engine/` da máquina de build (`SONIDUS_ENGINE_DIR`), com alternativa em `%APPDATA%\Sonidus\settings.json`. O ambiente Python ocupa cerca de 5 GB e os modelos são baixados no primeiro uso.

### Riscos

1. **Sem remote no GitHub.** Todo o histórico existe em um único disco, e há precedente de disco corrompido (D:, out/2026). É o item mais urgente.
2. **Sem arquivo `LICENSE`.** Do jeito que está, não pode ser distribuído.
3. **Licença dos pesos dos modelos de separação** (BS-Roformer SW, Mel-Roformer Karaoke, Demucs v4 ft, MDX23C DrumSep, BS-Roformer voz) não está documentada modelo a modelo.
4. **Remote Script depende de API não oficial do Live** (`ableton.v2`), que já quebrou na versão 12.4.16.
5. **API local sem autenticação:** uma página web aberta no navegador pode, em princípio, enviar requisições simples para `127.0.0.1` (ex.: `POST /shutdown`). Revisar antes de publicar.
6. **Windows + NVIDIA** como alvo real; em CPU funciona, porém bem mais lento.

### Sobreposição com o App2DAW Link

| | Sonidus | App2DAW Link |
|---|---|---|
| Função | Processamento offline de arquivos (IA) e montagem de VS | Captura em tempo real do áudio de um app do Windows |
| Formatos | VST3 + Standalone, JUCE 8.0.9 | VST3 + Standalone, JUCE 8.0.9 |
| DSP | FX por pista (filtros, EQ 4 bandas, compressor, saturação, delay, reverb, largura, limitador) | Cadeia fixa (EQ 5 bandas, compressor, ambiência, largura, boost/limiter) |

**Conclusão:** não há sobreposição da função principal. Há repetição na cadeia de efeitos e na infraestrutura (CMake, JUCE, look and feel, instalador). **Recomendação:** manter como dois produtos. Reaproveitar o mesmo modelo de instalador, CI, licença e página. Uma integração (capturar com o App2DAW e mandar para o Sonidus) fica para depois do 1.0.

## Histórico

| Data | Marco |
|---|---|
| 2026-10-15 | Início do projeto: VST3 + Standalone com separação de stems e bateria para MIDI, primeira instalação no Ableton |
| 2026-10-15 | Correções de arrastar arquivos, engine de IA e reprodução; biblioteca de processos e Estúdio |
| 2026-11-30 | Retomada: correção do loop na inicialização da engine; teclado e baixo para MIDI; baseline no git |
| 2026-11-30 | Redesign da UI (área de trabalho por música e registro de ações) |
| 2026-11-30 | Frentes em paralelo: BPM/tom/acordes, click e voz guia, exportação de VS, fila, tratamento de áudio, MIDI para partitura, guitarra/vozes para MIDI, instrumentos MIDI |
| 2026-12-01 | Merge de todas as frentes na `main` |
| 2026-12-01 | Remote Script compatível com Live 12.4.16 e envio de música para uma linha do Session |
| 2026-12-01 | Transposição de tom (música inteira ou pista) |
| 2026-12-01 | Correções do Session: stems na amostra 0 e pistas MIDI junto (falta confirmar no Live real) |

## Para lançar (checklist priorizado)

### P0: proteger e destravar
- [ ] Criar repositório **privado** `DiasDoVini/Sonidus` e fazer push. Pronto quando `git remote -v` e o GitHub mostrarem os 34 commits. (S)
- [ ] Decidir a licença (ver abaixo) e adicionar `LICENSE` e `THIRD_PARTY_NOTICES`. (M)
- [ ] Levantar a licença de **cada** peso baixado pelo `audio-separator`; trocar ou marcar como opcional o que não permitir o uso pretendido. (M)
- [ ] Confirmar no Live real o envio para o Session. (S)

### P1: instalável por terceiros
- [ ] Remover a dependência do caminho de desenvolvimento: engine instalada em local fixo por usuário. (M)
- [ ] Instalador Windows (Inno Setup): VST3 em `Common Files\VST3`, standalone, Remote Script e bootstrap da engine (`uv sync` com barra de progresso). Não embutir o PyTorch: o GitHub Releases limita cada arquivo a 2 GB. (L)
- [ ] Primeira execução: detecção de GPU/CUDA, modo CPU, espaço em disco, download de modelos e do banco GM (hospedar cópia própria do GeneralUser GS, como o autor pede). (M)
- [ ] Testar em uma máquina limpa (ou VM) sem Visual Studio e sem Python; testar sem GPU NVIDIA. (M)
- [ ] Proteger a API local (validar cabeçalho `Host`/`Origin` e usar um token por sessão). (S)
- [ ] Metadados do plugin: `COMPANY_WEBSITE` hoje é `https://sonidus.local`; revisar `BUNDLE_ID` e códigos de fabricante antes do 1.0 (mudar depois quebra projetos salvos). Verificar se o nome "Sonidus" está livre. (S)
- [ ] Assinatura de código no Windows (ver abaixo). (M)
- [ ] Rodar `pluginval` no VST3 e corrigir o que falhar. (S)

### P2: qualidade e apresentação
- [ ] Testes automatizados da engine (grade de batidas, quantização/partitura, transposição, exportação de VS) com áudio sintético ou próprio. (M)
- [ ] CI no GitHub Actions (Windows): testes Python, teste do bridge, build do VST3 e artefato de release. (M)
- [ ] Inglês como idioma padrão (ver seções de idiomas e refatoração). (L)
- [ ] README em inglês com requisitos, instalação, GIFs e limitações; `README.pt-BR.md`. (M)
- [ ] Antes de tornar o repositório público: revisar e-mails de autor no histórico, screenshots e textos com nomes de músicas de terceiros; considerar e-mail `noreply`. (M)
- [ ] Site simples (GitHub Pages) e vídeo de 2 a 3 minutos: música própria ou livre → stems → click/guia → Session do Live. (M)
- [ ] Beta fechado com 3 a 5 músicos que montam VS. (M)

### Licença: avaliação

Conferir os textos oficiais antes de decidir; isto não é parecer jurídico.

- **JUCE 8** tem dupla licença: **AGPLv3** ou licença comercial JUCE. Há um nível gratuito "Starter" com teto de receita (em torno de US$ 20 mil) e níveis pagos (valores a conferir em juce.com).
- **VST3 SDK:** a cópia dentro do JUCE 8.0.9 ainda é GPLv3 **ou** licença proprietária da Steinberg (exige contrato assinado). A partir do VST 3.8 (out/2025) o SDK é **MIT**; atualizar o JUCE para uma versão que traga o 3.8 simplifica o caso fechado.
- **ffmpeg** vem pelo `imageio-ffmpeg` quando não há um no PATH; conferir a licença do binário se ele for redistribuído.
- Componentes já anotados no README: Basic Pitch (Apache-2.0), Transkun, Beat This!, Signalsmith Stretch, TinySoundFont (MIT), DeepFilterNet3 (MIT/Apache-2.0), GeneralUser GS (uso livre).

**Recomendação:** open source em **AGPLv3**. Custo zero, compatível com JUCE e VST3, e combina com a proposta "IA 100% local". Se quiser vender no futuro, decidir **antes** de aceitar contribuições externas (ou exigir CLA), usando JUCE comercial + VST3 MIT.

### Formatos e plataformas

| Item | Decisão sugerida |
|---|---|
| VST3 + Standalone (Windows) | 1.0 |
| Assinatura Windows | Para open source, avaliar SignPath Foundation (elegibilidade a verificar). O Azure Artifact Signing, pelo que se encontrou, não atende pessoa física no Brasil. Alternativa: certificado pago. O beta pode sair sem assinatura, com aviso sobre o SmartScreen |
| macOS (VST3/AU) | Depois do 1.0. A engine hoje é só Windows (`uv` restrito a win32, vozes SAPI, caminhos de AppData). Exige Mac, Apple Developer (US$ 99/ano) e notarização |
| CLAP | Opcional, pós-1.0 (`clap-juce-extensions`) |
| ASIO no standalone | Opcional; conferir os termos atuais do ASIO SDK |
| Max for Live | Não necessário: o Remote Script já cria faixas e linhas. Um device M4L só valeria como alternativa se a API do Remote Script voltar a quebrar |

## Canais de lançamento

| Prioridade | Canal | Para quê |
|---|---|---|
| 1 | GitHub Releases | Download do instalador, changelog, issues |
| 1 | GitHub Pages | Página com vídeo, requisitos e download |
| 2 | r/ableton | Público principal da integração com o Live (conferir regras de autopromoção) |
| 2 | KVR Audio (base de produtos + fórum) | Catálogo de plugins |
| 2 | r/WeAreTheMusicMakers | Divulgação nos espaços permitidos |
| 2 | Comunidades brasileiras de VS/multitracks (ministérios de louvor, bandas de baile): YouTube e grupos | Quem mais precisa de click e voz guia em português |
| 3 | Gearspace | Discussão técnica e feedback |
| 3 | Product Hunt | Ângulo "IA local, sem assinatura" |
| 4 | itch.io | Espelho opcional |
| — | Plugin Boutique | Só se virar produto comercial |

## Idiomas

- **Inglês:** padrão da interface, README, site e mensagens de erro.
- **Português (Brasil):** tradução completa; é o idioma atual e o primeiro público.
- **Espanhol:** terceiro, pelo público de VS e multitracks na América Latina.
- A voz guia precisa de escolha de idioma (hoje usa as vozes pt-BR Maria/Daniel do Windows); em inglês e espanhol dependerá das vozes instaladas ou de gravações do usuário.

## Refatoração para inglês

**Tamanho: L** (principalmente por não existir nenhuma camada de i18n).

| Área | Situação | Tamanho |
|---|---|---|
| Identificadores | Já em inglês | — |
| Comentários | Quase todos em inglês (16 de ~1150 linhas de comentário têm acento, em geral citando termos da UI) | S |
| Strings da UI (C++) | Em português: cerca de 520 literais `"..."_u`, mais textos sem acento; sem `TRANS`/`LocalisedStrings` | L |
| Mensagens da engine, do Remote Script e dos scripts PowerShell | Em português (etapas, erros, rótulos de presets) | M |
| Nomes gravados em disco | `Guia`, `Analise.json`, `Acordes.*`, `Guias.json`, nomes de seção (Intro, Verso, Refrão…), presets de FX | M: separar rótulo exibido de chave interna e manter leitura do formato antigo |
| README e `docs/ui-redesign` | README em português (~240 linhas); doc de UI em inglês com termos da interface em português | M |
| Commits | Parte em português | Não reescrever; usar inglês daqui em diante |

Ordem sugerida: (1) camada de tradução no plugin com inglês como chave; (2) engine devolvendo códigos ou chaves em vez de frases; (3) nomes de arquivo com compatibilidade; (4) docs.

## Manutenção pós-lançamento

- Testar cada atualização do Live 12 contra o Remote Script; manter o `test_bridge.py` no CI.
- Atualizar `uv.lock` (PyTorch/CUDA, `audio-separator`) em ciclos curtos, com teste em GPU antes de publicar.
- Monitorar se os links de download dos modelos continuam válidos; conferir hash.
- Templates de issue pedindo versão do Windows, GPU, versão do Live e `engine.log`.
- Versionamento semântico, `CHANGELOG.md` e uma versão coerente entre plugin, engine e Remote Script.
- Aviso de nova versão (checagem do GitHub Releases) e instalador que atualiza o Remote Script junto.
- Limpeza local: remover os 3 worktrees restantes em `.claude/worktrees` e os branches `claude/*` já mesclados.
