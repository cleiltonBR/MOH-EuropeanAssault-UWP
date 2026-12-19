# European Assault 1943 — Marco M3 (jogo ligando)

Objetivo: host + menu aprovado + runtime UWP + código gerado privado num
executável único, dados do usuário importados (pasta `default.xbe`+`DATA`
e ISO), prova = logos/título no Xbox do Cleilton. CI verde não é prova.

## Onde o gen privado está (investigação 2026-12-18)

- Repositório privado `cleiltonBR/MOH-EuropeanAssault-Private`: contém
  `default.xbe`, `recompilation.zip` (~18 MB) e
  `recompilation-lote-a.tar.gz.b64.00..03`, além do workflow
  `private-xbe-recompile.yml` que regenera o gen a partir do XBE com as
  ferramentas 0.16.0 deste repo (21.149 funções, 255 stubs).
- **Compatibilidade:** o gen privado é da mesma geração do runtime
  0.16.0 deste repo — rota mais curta é usar esse gen com este runtime,
  sem atualizar para 0.19 nem regenerar. O gen do port Android (0.19)
  fica fora: misturar gerações quebraria ABI/dispatch.
- O gen **nunca** entra neste repo público. O build completo roda no
  repo privado: workflow pronto em
  `docs/private-workflow/uwp-game-package.yml` para criar como
  `.github/workflows/uwp-game-package.yml` no repo privado (via web —
  o app do GitHub não tem permissão Workflows). Ele extrai o gen,
  chama `uwp/tools/build-game.ps1` deste repo e sobe o `.appx` como
  artefato **privado**.

## Peças prontas neste repo

- `uwp/tools/build-game.ps1`: reaplica hand edits, compila runtime UWP
  (gate M2), host+menu+importação, `source/mygame/src/*.c` e o gen num
  executável `/APPCONTAINER` `/MT`, gate de imports, empacota e assina
  igual ao pacote do menu. Flags do jogo: `/bigobj /volatile:iso`
  (mesmos motivos do CMake de PC), defines `EA1943_UWP` +
  `EA1943_FULL_GAME`.
- `tools/replay_gen_hand_edits.py`: reaplica `source/gen_hand_edits.txt`
  (76 edits) no gen fresco — 59 inserções automáticas idempotentes por
  linha exata na função-alvo; **17 são MANUAL-REVIEW** (constantes e
  condições alteradas, fragmentos) e bloqueiam até aplicação manual ou
  `--force-manual` após revisão. Atômico: qualquer falha, nada é
  escrito. Teste sintético 4/4 em `tools/test_replay_gen_hand_edits.py`.
- `source/mygame/src/main.c`: entrada `ea1943_game_main(game_dir,
  save_dir)` para o host UWP; dbghelp/MessageBox/save-root de desktop
  condicionados fora do UWP (log em stderr, saves no app data passado
  pelo host). Desktop inalterado.
- Host (`uwp/host/main.cpp` + `game_import.*`): menu Armazenamento
  importa pasta (`default.xbe`+`DATA`) ou ISO (parser XDVDFS próprio,
  extrai para o app data) com progresso; "Iniciar o Jogo" sobe a thread
  do jogo, fade-out da "Dogs of War", scanout do frame do runtime
  (`xbox_FramebufferUwpFrame`) em tela cheia; botão Menu abre overlay
  de pausa com a música em volume reduzido.
- Stubs: classificação em `docs/UWP_STUBS.md`.

## Limites honestos / próximos passos

1. **Workflow privado ainda não criado** (precisa da rota web logada,
   como no M1) e build completo ainda não rodou — erros de compilação
   do gen+mygame como UWP só aparecem lá; iterar pelo log da run.
2. FMV: `video_pump` UWP continua inerte com log (M2); filmes via host
   (Media Foundation) são o passo seguinte se os logos não aparecerem.
3. Pausa é overlay + música; suspender as threads guest de verdade é
   refinamento posterior (não fingir pausa do jogo).
4. Prova do M3 continua sendo o teste do Cleilton no Xbox:
   instalar, importar a cópia dele (pasta ou ISO), logos/título.

## Run privada #1 e correção de layout (2026-12-18)

Workflow privado criado (commit 97545b0) e run #1 falhou no replay:
76 edits FAIL, `recomp_*.c`/`recomp_globals.h` ausentes no gen extraído
e funções não definidas nos arquivos achados — layout interno do gen
privado difere do esperado. Correção: replay agnóstico de layout
(resolve o arquivo real de cada função varrendo todos os `.c`; edits já
aplicados detectados PRESENT por linha exata na função, sem reaplicar;
provado localmente com gen sintético de arquivo único em subpasta) e
build-game auto-localizando GenDir + fontes recursivas + árvore do gen
(só nomes/tamanhos) no log. Pendente redisparar o workflow privado e
iterar até o artefato sair.

## Bloqueio do gen resolvido: gen fresco + sem hand edits (2026-12-18)

Run privada #3 falhou no replay: gen parcial guardado no repo privado
(`recompilation.zip` até `recomp_0021`, lote-a até `recomp_0025`) +
linhas absolutas de outra geração de gen. Os 76 hand edits são
majoritariamente diagnósticos/experimentos do port PC (AI-TUNING,
CORPSE-EXPERIMENT, HIT-DBG, IMPACT-DBG, SHOT-PROBE...) e alguns
funcionais (MOVIE-SKIP, FIRE-RATE, BLOOD, LOD, EMITTER-CAP, SCREEN-FX).

Rota decidida e implementada:
- `docs/private-workflow/uwp-game-package.yml` agora tem dois jobs:
  `gen` (ubuntu-latest) gera o gen **completo fresco** do `default.xbe`
  com as mesmas etapas/ferramentas do `private-xbe-recompile.yml`
  (xbe_parser → disasm → func_id → abi_analysis → recomp `--all
  --split 250`, Python 3.11 + capstone — tudo disponível no runner,
  nenhuma ferramenta extra necessária) e sobe como artefato privado
  `ea1943-fresh-gen` (7 dias); `package` (windows-2022) baixa o gen e
  compila com `-SkipHandEdits`.
- `uwp/tools/build-game.ps1` aceita `-SkipHandEdits`: registra no log
  e no `build-info.txt` que os edits foram pulados e por quê.
  Comportamento original do jogo na primeira prova; edits funcionais
  voltam depois, um a um, com replay por função/offset relativo —
  nunca por linha absoluta de outra geração.
- Gen/XBE continuam só no repo privado; nada disso entra neste repo.

Pendente: colar o workflow atualizado no repo privado via web
(rota logada) e redisparar; iterar erros de compilação do gen fresco
pelo log da run. Prova continua sendo logos/título no Xbox.

## Run privada #4 e correção da linha de comando

- Job `gen`: **sucesso** — gen fresco completo gerado, artefato privado
  `ea1943-fresh-gen`.
- Job `package`: falhou com "The command line is too long" ao compilar o
  executável completo (host+runtime+jogo+gen) numa única linha `cl.exe`
  com centenas de fontes; erro secundário ao ler `game_build.log`
  inexistente mascarava a causa.
- Correção em `uwp/tools/build-game.ps1`: compilação em objetos e link
  via arquivos de resposta (`compile-cpp.rsp`, `compile-c.rsp`,
  `link.rsp`) — listas de fontes/objetos/libs fora da linha de comando;
  pastas de objetos separadas C++/C (host `main.cpp` × jogo `main.c`);
  `/MP` para compilar o gen em paralelo; contagem de objetos conferida
  contra fontes. Tratamento de erro refeito (`Invoke-Logged`): log
  ausente reporta a causa original (código de saída), nunca mascara;
  anotações `::error::` com as primeiras linhas de erro reais
  (C/LNK/unresolved/fatal).
- Pendente: redisparar o workflow privado e iterar o próximo erro, se
  houver. Nada provado no Xbox.
