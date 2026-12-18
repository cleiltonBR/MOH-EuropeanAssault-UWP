# Port UWP/Xbox — auditoria e marcos (2026-12-18)

Projeto separado do port Android. Branch de trabalho: `uwp/port-foundation`
(head auditado: `08c4aec`, 2026-11-27). Nada aqui declara o jogo funcionando:
só prova no Xbox em Developer Mode fecha cada marco.

## O que a auditoria confirmou (com prova no código)

- O host continua Win32 desktop: `source/mygame/CMakeLists.txt` cria
  `add_executable(... WIN32 ...)` e linka `d3d11 dxgi dxguid xinput winmm
  dbghelp`. Não há host UWP, manifesto, `.appx`/`.msix` nem workflow de
  pacote — o único workflow é o de auditoria de fontes
  (`.github/workflows/uwp-source-audit.yml`, roda `tools/uwp_audit.py`).
- O runtime (`source/xboxrecomp-0.16.0`) distingue só Windows × POSIX:
  `src/platform/CMakeLists.txt` usa `if(WIN32)` com o `<windows.h>` real e
  não tem alvo UWP/Xbox. O mesmo padrão aparece em `src/d3d` (D3D11 no
  Windows, OpenGL/SDL no POSIX) e `src/input` (XInput + raw input no
  Windows, SDL no POSIX).
- O código gerado do jogo **não está** no repo público:
  `source/mygame/src/recomp/gen/` contém só `recomp_types.h`. Sem o `gen`
  privado não há executável do jogo para empacotar — por desenho, e assim
  continua (nenhum XBE/dado do jogo neste repo).
- O launcher (GDI+) e as ferramentas de desktop não fazem parte do alvo
  UWP; configurações terão que viver dentro do app.

## Retificações ao documento de status

`docs/UWP_PORTING_STATUS.md` e `docs/PRIVATE_XBE_PIPELINE.md` se contradizem
e precisam ser lidos assim:

- Vale a parte nova: a recompilação privada rodou (21.149 funções, 21.142
  traduzidas, 0 falhas, 255 stubs não resolvidos concentrados nas seções de
  biblioteca Xbox D3D/DSOUND/XPP/XGRPH, auditoria de stubs em andamento).
- Estão **desatualizados** o trecho final do status ("recompilação pendente,
  sem Capstone") e o do pipeline ("execução ainda pendente"). São restos da
  etapa anterior à primeira rodada privada bem-sucedida.
- Continua verdade: nenhum pacote UWP, nenhum frame, nada provado no Xbox.
  Número de funções traduzidas não é jogo rodando.
- Ponto que o status não registra: a base aqui é o xboxrecomp **0.16.0**,
  enquanto o port Android já regenerou com o 0.19.0. Atualizar a base é
  decisão separada (mexe no `gen` e nos hand edits), não pré-requisito do
  marco 1.

## Bloqueios reais até o jogo no Xbox (em ordem)

1. **Host UWP**: ciclo de vida, apresentação D3D11 na CoreWindow, controle
   por `Windows.Gaming.Input`, dados em app data. → marco 1 (este pacote).
2. **Runtime compilando como UWP**: APIs desktop precisam ser substituídas
   ou condicionadas com comportamento real, nunca stub silencioso que afete
   o jogo. Frentes conhecidas: inspeção de processo/thread/módulos,
   `dbghelp`/símbolos, afinidade/prioridade de CPU, message boxes/janelas,
   `getenv`/`_putenv`, travessia de filesystem, `winmm`, XInput/raw input,
   compilação de shader em runtime (`d3dcompiler`) e vídeo (Media
   Foundation). O portão de prova é linkar contra `windowsapp.lib`: o que
   não é permitido no app container nem linka.
3. **Código gerado integrado**: `gen` privado + reaplicação **automatizada**
   dos hand edits (`source/gen_hand_edits.txt` hoje é lista manual por
   linha, sem replay) + classificação/implementação dos 255 stubs.
4. **Dados do jogo no console**: como a cópia do usuário chega ao app
   (pasta escolhida/importada, USB) e onde saves/estado gravável vivem
   (app data). Nada de dado do jogo dentro do pacote público.
5. **Áudio e vídeo UWP**: XAudio2 no app container e o caminho de FMV.
6. **Validação no Xbox**: logos/menu/gameplay, suspender/retomar,
   desempenho e orçamento de memória de jogo no Dev Mode.

## Marcos

- **M1 — Pacote instalável de diagnóstico (este trabalho).** Host UWP real
  em `uwp/host/`: ciclo de vida, swap chain D3D11, controle
  `Windows.Gaming.Input` (cor por botão + vibração no A) e log em app data.
  CI (`windows-2022`) compila, empacota `.appx` x64 e assina com certificado
  de desenvolvimento gerado no runner. Prova exigida: instalar pelo Device
  Portal e ver o X mudar de cor com os botões. Não contém o jogo.
- **M2 — Runtime UWP compilando.** Alvo UWP explícito no CMake do runtime e
  job de CI que compila as bibliotecas do runtime para UWP x64 linkando só
  contra APIs permitidas. Cada API desktop removida/condicionada fica
  registrada com o comportamento substituto.
- **M3 — Jogo ligando no pacote (privado).** Workflow privado injeta o `gen`
  + hand edits automatizados, linka o executável completo e gera o `.appx`
  só no repo privado. Prova: logos/título no Xbox.
- **M4 — Jogável.** Dados do jogo importados, saves em app data, controle
  mapeado, áudio; prova: primeira missão jogável do início ao trecho
  combinado, com log.
- **M5 — Estável.** Suspender/retomar, desempenho, resolução, configurações
  dentro do app e pacote final de sideload com roteiro.

## Regras que valem para todos os marcos

- Trabalho só em `uwp/port-foundation` até marco verificado; `main` intacta.
- Nenhum XBE, dado do jogo ou código gerado no repo público.
- Stub silencioso que afete comportamento do jogo é proibido; o que não
  der para implementar fica registrado como bloqueio, não disfarçado.
- Build verde no CI não é prova de Xbox. Cada marco fecha com teste curto
  no console e o resultado registrado aqui.
