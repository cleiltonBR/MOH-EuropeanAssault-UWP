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

## Run privada #5 e correção de includes

- Job `gen`: **sucesso**. Job `package`: compilou `recomp_0001..0070+`
  por ~8,5 min e falhou em `source/mygame/src/main.c`:
  `xboxrecomp.h(46) fatal error C1083: Cannot open include file
  'kernel.h'`.
- Causa: `build-game.ps1` só passava `include/` do runtime; no CMake
  desktop os headers internos (`kernel.h`, `d3d8_xbox.h`,
  `dsound_xbox.h`, `xinput_xbox.h`, `apu.h`, `nv2a_state.h`,
  `nv2a_regs.h`, `qemu_shim.h`) chegam via `target_include_directories
  PUBLIC src/<modulo>` de cada lib, e `platform/xbox_winnt.h` via
  `src/`. Correção: replicar todos esses `/I` (kernel, d3d, audio,
  input, apu, nv2a, platform, usb, video + `src/`) de uma vez, para
  não gastar uma run longa por header.
- Antecipados da mesma família: `game_patches.c` inclui
  `"recomp/gen/recomp_funcs.h"` (shim em `gen-include/recomp/gen/`
  com cópia do header do gen) e `main.c` incluía `<tlhelp32.h>` sem
  guarda — `hitch_scan` (diagnóstico de threads) desligado sob
  `EA1943_UWP`, como já feito com dbghelp.
- Workflow privado ganhou cache do gen (`actions/cache`, chave por
  hash do `default.xbe` + ferramentas + `recomp_manual.c`): iterações
  de package não regeneram os ~5 min de gen. Diff em
  `docs/private-workflow/uwp-game-package.yml`, para colar no repo
  privado via navegador junto do redisparo.
- Pendente: redisparar e iterar o próximo erro, se houver. Nada
  provado no Xbox; gen/XBE seguem só no repo privado.

## Run privada #6 e código desktop do mygame

- Job `gen`: **sucesso** (cache do gen salvo). Job `package`:
  compilou `recomp_0000..0072` e falhou em
  `source/mygame/src/recomp_settings.c` com `C2065`:
  `STARTF_USESHOWWINDOW`, `ps`, `MAPVK_VSC_TO_VK_EX`, `WNDCLASSA` —
  a janela Win32/GDI de "Recomp Settings" não existe no container.
- Correção: sob `EA1943_UWP`, `recomp_settings.c` inteiro fica fora e
  só expõe `rs_startup`/`rs_install` documentados — quem manda nas
  opções é o menu do host (`uwp/host/menu.cpp`, `settings.ini` no app
  data, já aplicado antes do jogo iniciar); sem sequestro do item
  Credits nem thread de hotkey. Ajustes exclusivos da tela desktop
  (sangue, corpos, chuva) ficam nos padrões do jogo até serem
  expostos no menu do host — registrado, não fingido.
- Varredura antecipada da mesma família em `mygame/src/*.c`:
  `GetAsyncKeyState`/`GetForegroundWindow`/
  `GetWindowThreadProcessId` (teclas de dev F9/F10/F11/Insert/[ ],
  sem teclado no Xbox = nunca pressionadas) condicionados em
  `game_patches.c`, `ai_aim.c` e `recomp_manual.c`; carga dinâmica
  de XInput (`LoadLibraryA`/`GetProcAddress`, fora da família APP)
  fora no UWP — o pad chega pelo input do runtime/host. Em `main.c`:
  sampler de thread, pinning por CPU sets e hitch thread
  (diagnósticos desktop) desligados sob `EA1943_UWP`.
- Pendente: redisparar o workflow privado e iterar o próximo erro,
  se houver. Nada provado no Xbox; gen/XBE só no repo privado.

## Run privada #7 e referência órfã do sampler

- Job `package` falhou em `source/mygame/src/main.c(399)`:
  `error C2065 'samp_thread' undeclared` — a definição do sampler
  desktop estava fora sob `EA1943_UWP`, mas o uso em
  `game_sampler_start` (CreateThread) não.
- Correção: stub UWP `samp_thread` no-op ao lado do `samp_dump`
  (mesmo padrão de `hitch_thread`) e `game_sampler_start` retorna
  cedo no UWP, sem alocar nem criar thread — diagnóstico desktop,
  gameplay não passa por aqui.
- Varredura completa de `main.c` e `mygame/src/*.c` por símbolos
  definidos em blocos condicionados fora no UWP (samp, hitch,
  pinning, tlhelp, dbghelp, settings): nenhum outro uso órfão —
  os demais já têm stub/uso condicionado.
- Pendente: redisparar o workflow privado. Nada provado no Xbox;
  gen/XBE só no repo privado.


## Run privada #8 — link: screenfx UWP

Compilou tudo; o link falhou com 6 unresolved externals
`recomp_screenfx_bar/timer/trigger/rain/get/set_menu_cb`
(game_patches.obj, recomp_manual.obj). As definições vivem no
`screen_fx.c` desktop (janela layered GDI+ sobre a janela do jogo),
excluído do build UWP — não no `recomp_settings.c`, que só consome
get/set. Correção: `src/video/screen_fx_uwp.c` no alvo UWP, com o
estado real e a mesma semântica do desktop (níveis 0..3 por tipo com
defaults e env `RECOMP_SCREEN_*`, throttle de 140 ms e fila de
splatters, chuva sustentada com força e janela de 1,5 s, callback de
menu registrado, barra/timer com janela de visibilidade de 200 ms) e
accessors `recomp_screenfx_uwp_*` para o scanout do host desenhar.

**Limite registrado:** o desenho dos splatters/barra/timer pelo host
ainda não existe — nada é fingido na tela; o estado fica consistente
(configurações, lógica de chuva e chamadas de HUD se comportam como
no desktop) até o overlay do host consumir os accessors.

Varredura de outras famílias desktop excluídas no UWP
(`fb_present.c`, `war_cursor.c`, `gpu_present.c`): símbolos
referenciados por mygame/runtime já têm equivalente UWP
(`recomp_osd_show` em `fb_present_uwp.c`) ou não são referenciados
fora dos próprios arquivos desktop — nenhuma outra família pendente
conhecida para o próximo link.

## Marco: menu rodando no Xbox + correção de mojibake (2026-12-19)

Run privada #9 verde gerou o pacote completo 0.2.9.0 (13,6 MB).
Cleilton instalou no Xbox Series X e o **menu aprovado está rodando
na TV** (foto 2026-12-19) — primeiro marco provado no console. O jogo
em si ainda não foi testado: sem importação/início, logos/título
seguem sem prova.

Defeito visto na foto: todo texto acentuado em mojibake
("GrÃ¡ficos", "OPÃ‡Ã•ES", "â€¹/â€º"). Causa: as fontes do host são
UTF-8 com literais wide `L"..."`, mas a compilação não passava
`/utf-8` — o MSVC leu os bytes como Windows-1252 e gravou cada byte
como um caractere. Reproduzido localmente: decodificar os literais
reais como cp1252 gera exatamente as formas da foto; a fonte em si
está correta (324 literais wide, nenhum mojibake; conversões já
eram CP_UTF8; glifos ★ ‹ › — existem na Segoe UI).

Correção: `/utf-8` nos três pontos de compilação
(`uwp/tools/build-game.ps1` opts comuns, `uwp/tools/build-package.ps1`,
CMake UWP do runtime) + gate anti-mojibake no build-game: após o
link, o build falha se "Gráficos/OPÇÕES/Áudio/Resolução/Padrões" em
UTF-16LE não estiverem no exe ou se a forma quebrada estiver.
Versão sobe sozinha pelo número da run (próxima: 0.2.10.0).

Pedido adicional do Cleilton no mesmo pacote: **ocultar/exibir o menu**
para ver a imagem de fundo. Botão **View** alterna: oculta todos os
painéis (fade suave de ~0,33 s via camada D2D com opacidade; véu e
moldura acompanham, arte vai a opacidade total em tela cheia, tela
limpa sem nenhuma dica). Apertar View de novo — ou qualquer comando
de navegação/ação — traz o menu de volta exatamente onde estava,
sem perder seleção nem valores (o comando que reexibe não executa
ação). Dica discreta no rodapé no mesmo estilo: pílula "View —
Ocultar Menu", que some junto com o menu. Menu aprovado intacto
quando visível; é modo temporário.

## Jogo fecha ao iniciar (relato 2026-12-19) — instrumentação

Cleilton importou a **pasta** do jogo (100%, "pronto para iniciar") e
ao apertar Iniciar o app fechou na hora, voltando à tela inicial do
Xbox, sem logos. Importação provada; início do jogo não.

Auditoria do caminho (sem chute — causa ainda não provada):
- Se `ea1943_game_main` apenas retornasse erro (ex.: XBE não abre),
  a thread terminava e o app ficava no menu — mas o retorno era
  ignorado, então nem isso aparecia. Fechar o app inteiro é crash
  (exceção não tratada) ou saída do processo: o guest/runtime tem
  caminhos de `ExitProcess` (HalReturnToFirmware quando o título
  desiste no boot, presenter D3D) e `exit()`.
- No UWP o VEH de diagnóstico do desktop estava desligado e
  stdout/stderr do runtime/jogo não iam para lugar nenhum: qualquer
  falha era silenciosa por construção. Isso é defeito nosso,
  corrigido agora.

Correção/instrumentação entregue:
- Host: `SetUnhandledExceptionFilter` + `std::set_terminate` +
  `atexit` gravam código/endereço/módulo (ou saída limpa indevida)
  em `ultimo-erro.txt` no app data antes de sair.
- stdout/stderr redirecionados para `jogo-saida.log` (sem buffer no
  UWP, inclusive no boot do jogo): os estágios `[BOOT-UWP]`, XBE
  carregado, memória, kernel e "Starting game..." ficam registrados
  até a última linha antes da falha.
- Retorno da thread do jogo tratado: volta ao menu com painel
  "O jogo terminou" + últimas linhas do log, em vez de silêncio.
- Pré-condições com motivo na tela (`GameDataProblem`): não
  importado, default.xbe ausente/incompleto/sem XBEH, DATA
  ausente/vazia, pasta de saves impossível — painel PT-BR, sem crash.
- Menu Armazenamento: novo item **Ver Último Erro / Log** mostra a
  última falha + últimas linhas do registro na TV (A/B fecha).

Próximo teste dele decide a causa: iniciar de novo; se fechar,
reabrir e abrir Armazenamento > Ver Último Erro / Log e fotografar.

## Diagnóstico não gravou nada (0.2.11.0) — correção

Relato: Iniciar fechou o app de novo; ao reabrir, Ver Último Erro/Log
disse "nenhuma falha registrada" e "jogo ainda não foi iniciado".
Importação pasta XBE 100% já provada. Ou seja: a instrumentação da
0.2.11.0 não gravou nada — defeito nosso, não do console dele.

Auditoria do porquê (código, não chute):
- stdout/stderr eram redirecionados com **dois `_wfreopen_s` para o
  mesmo arquivo**: o segundo abre com compartilhamento incompatível,
  falha e fecha o stream — stderr, onde o boot escreve
  (`[BOOT-UWP]` é a primeira linha da thread), morria calado. E
  nenhum marcador era gravado antes de criar a thread do jogo: morte
  sem exceção tratável (`ExitProcess` do runtime, kill do sistema)
  não deixava prova nem do toque em Iniciar.
- `WriteLastError` usava `std::ofstream` (aloca; pode falhar com a
  pilha estourada) e só era chamado de filtro de exceção/terminate/
  atexit — nenhum dos três roda num `ExitProcess` (ex.:
  HalReturnToFirmware quando o título desiste no boot, KeBugCheck).

Correção entregue:
- **Log de etapas `inicio-jogo.log`** no app data, uma linha por
  etapa com `WriteFile+FlushFileBuffers+CloseHandle`: toque em
  Iniciar (host, antes da thread), pré-condições, thread criada/
  entrou, `ea1943_game_main`, XBE aberto (tamanho), memória, kernel,
  caminhos, bridge, dispatch, entry point do guest. A última linha
  sempre nomeia onde morreu, mesmo com kill do sistema.
- stdout/stderr: **um único HANDLE** (`CreateFileW` +
  `_open_osfhandle` + `_dup2` para fds 1 e 2), sem buffer; sucesso/
  falha do redirecionamento também vira etapa no log.
- `ultimo-erro.txt` por `CreateFileW/WriteFile/Flush` diretos;
  VEH adicional registra stack overflow/fastfail/illegal/div-zero,
  que nem sempre passam pelo filtro de não tratadas no container.
- **Guarda no HalReturnToFirmware** (runtime, `XBOXRECOMP_UWP`): em
  vez de `ExitProcess` fechando o app, chama `ea1943_fatal_exit` do
  host — grava o motivo, volta ao menu com painel de erro e encerra
  só a thread do jogo (estado do runtime inutilizável; painel pede
  reabrir o app para tentar de novo). Stub no gate M2.
- Tela Ver Último Erro/Log agora mostra última falha + etapas do
  início + saída do jogo; painel "O jogo terminou" inclui o motivo.

Não declarado resolvido: prova é o próximo teste dele — iniciar; se
não entrar nos logos, a tela de último erro tem que mostrar a etapa
onde parou (fotografar).

Run privada #12 falhou na compilação do host: `CreateFileW` e
`AddVectoredExceptionHandler` sem declaração — o `uwp/host/main.cpp`
nunca incluía `<windows.h>`, só subconjuntos via headers winrt.
Correção: `<windows.h>` antes dos headers winrt (família APP já vem
do `/DWINAPI_FAMILY=WINAPI_FAMILY_APP` dos scripts); varredura dos
símbolos Win32 novos do arquivo (WriteFile, FlushFileBuffers,
CloseHandle, GetLastError, GetModuleHandleExW, GetModuleFileNameW,
WideCharToMultiByte, SetUnhandledExceptionFilter, ExitThread) —
todos declarados por ele.

Run privada #13: mesmo erro, linhas +9 — `<windows.h>` entrou, mas
`CreateFileW` e `AddVectoredExceptionHandler` continuaram sem
declaração sob `WINAPI_FAMILY_APP`: são APIs da partição **desktop**,
não do container. Correção para a partição APP de verdade:
- Logs via **`CreateFile2`** (equivalente APP, mesma semântica de
  acesso/compartilhamento/disposição) com `WriteFile` +
  `FlushFileBuffers` + `CloseHandle` — flush por etapa mantido.
- **VEH removido** (não há rota APP): captura fica no filtro SEH de
  não tratadas (`SetUnhandledExceptionFilter`, APP) +
  `std::set_terminate`/`atexit`; stack overflow/fastfail caem nesse
  filtro quando o sistema o invoca e, se nem isso rodar, a última
  linha do `inicio-jogo.log` nomeia onde morreu.
- Varredura de `main.cpp`/`menu.cpp`/`game_import.cpp` símbolo a
  símbolo contra a partição APP: restantes são APP
  (`WriteFile`, `FlushFileBuffers`, `CloseHandle`, `GetLastError`,
  `GetModuleHandleExW`, `GetModuleFileNameW`, `WideCharToMultiByte`,
  `ExitThread`), WinRT ou D2D/DWrite/WIC — nenhuma outra desktop.

## Log do Xbox (0.2.14.0, 2026-12-19) e correção do 0xC0000008

Foto do Cleilton da tela Ver Último Erro/Log: importação da pasta XBE
ok, etapas do início todas ok (XBE aberto 3.686.400 bytes, memória,
APU/OHCI, kernel, caminhos, kernel bridge, dispatch/watchdog) até
"chamando entry point do guest (logos a seguir)" — então **exceção
não tratada 0xC0000008 (STATUS_INVALID_HANDLE) em ntdll.dll**, sem
saída do jogo registrada.

Diagnóstico no código: as bridges resolviam o handle do guest com
`bridge_resolve_handle`, que passa valores sem tag **inalterados**
para o Win32 — handle falso da thread principal (`0xBEEF0001`),
sintéticos (`0xDEAD0001`, `0xBEEF0010`, CD-ROM) e até VA do guest
como ponteiro de KEVENT (`XBOX_TO_NATIVE(object)` em
KeWaitForSingleObject/KeSetEvent/KeResetEvent/KeResume/SuspendThread).
No desktop, Wait/SetEvent/Close com handle inválido retorna erro e o
guest segue; no Xbox em Dev Mode, o ntdll **levanta**
STATUS_INVALID_HANDLE e o processo morre — nas primeiras chamadas do
guest, antes de qualquer logo.

Correção (kernel_bridge.c): novo `bridge_resolve_handle_checked` —
só resolve handle que a camada emitiu (slot vivo da tabela de tokens)
ou pseudo-handle; todo o resto vira NULL e a bridge responde ao guest
com STATUS_INVALID_HANDLE **como status**, sem tocar o Win32.
Aplicado a waits (Nt/Ke, single/multiple), NtSet/Clear/PulseEvent,
KeSet/ResetEvent, release de mutant/semáforo, suspend/resume/alert
thread, NtDuplicateObject, NtCancelTimer, arquivos
(read/write/query/set/volume/flush/directory), evento de conclusão
de I/O, RootDirectory e IoBuild*. Bridges que reconhecem sintético
por valor (NtDeviceIoControlFile/CD-ROM) leem o token cru e não
mudam. NtClose já era seguro (só fecha token da tabela).

Instrumentação: as primeiras 64 chamadas kernel do guest vão para o
`inicio-jogo.log` (ordinal, slot, retorno do guest, args e resultado,
flush por linha via host) — se ainda cair dentro de uma bridge, a
última linha sem "-> retornou" nomeia a chamada exata. Stub
`ea1943_stage_log` no gate M2.

Saída do jogo: `jogo-saida.log` ficou vazio apesar dos printf do
boot — o `_open_osfhandle`+`_dup2` reportava ok sem religar os
FILE* padrão do container. Host agora usa um único `_wfreopen_s` em
stdout + `_dup2(1,2)`, aponta STD_OUTPUT/STD_ERROR para o arquivo
(GetStdHandle inválido no container não pode ser fechado/esperado
pelo runtime) e escreve linha de prova pelos dois streams antes de
declarar ok no log de etapas.

Não declarado resolvido: prova é logos/título no Xbox dele; se cair,
a foto do log agora nomeia a chamada kernel exata.

## Log do Xbox 0.2.15.0 — ainda 0xC0000008, depois da 64ª chamada

Foto do Cleilton (2026-12-19, `3243837_6_cpid.jpg`): exceção
0xC0000008 no ntdll, mesmo endereço, mas as chamadas kernel #60–#64
todas retornaram 0. Ordinais identificados: **279 = RtlEqualString**
(slot 97) e **289 = RtlInitAnsiString** (slot 6) alternando, com o
ponteiro da string avançando (0x10650, 0x10656, ...) — varredura de
strings do boot, inofensiva. A falha veio ~1 s depois da #64, fora da
janela instrumentada: outra thread ou chamada não registrada.

Varredura de handles fora da bridge já corrigida achou a mesma classe
de defeito em quatro bridges que recebem VA do guest (não token) e
ainda tinham fallback `h = XBOX_TO_NATIVE(guest_va)` — VA do guest
como HANDLE direto no Win32: **KePulseEvent (123), KeReleaseMutant
(131), KeReleaseSemaphore (132) e KeSetEventBoostPriority (146)**.
Corrigidas no padrão do KeSetEvent: guest-event/shadow/token checado,
senão nada é sinalizado e o guest vê o resultado do desktop. Também
guardados: `SetEvent(g_vbl_ack_event)` com evento possivelmente NULL;
todo `CloseHandle(CreateThread(...))` de arquivo compilado no UWP
(thread que não nasce devolve NULL e `CloseHandle(NULL)` levanta
0xC0000008 no container); eventos internos de pool/pss com fallback
para caminho de uma thread se a criação falhar; e as `xbox_Nt*/Ke*`
de kernel_sync/kernel_thread devolvendo STATUS_INVALID_HANDLE para
NULL/INVALID sem tocar o Win32. Restantes `CloseHandle(CreateThread)`
são de arquivos desktop fora do build UWP (mkb_input, recomp_settings,
sampler/hitch/PGO guardados).

Instrumentação ampliada: anel das **últimas 200 chamadas kernel**
(todas as threads, com tid, ordinal, slot, ret, args e resultado) em
memória; as primeiras 64 seguem direto no `inicio-jogo.log` e, na
falha, o host despeja o anel inteiro no log (filtro de exceção,
terminate e saída fatal) com flush por linha. A próxima foto nomeia a
chamada e a thread exatas onde parou, mesmo depois da 64ª.

Não declarado resolvido: prova continua sendo logos/título no Xbox.

## Log 0.2.16.0 (2026-12-19, foto do Cleilton) — #799 e painel legível

Progresso provado: 799 chamadas kernel registradas. Últimas: tid=6448
277 RtlEnterCriticalSection / 294 RtlLeaveCriticalSection, 99
KeDelayExecutionThread, 189 NtCreateEvent, 255 PsCreateSystemThreadEx,
246 ObReferenceObjectByHandle (token 0x48000002), 143
KeSetBasePriorityThread (objeto 0x80001000); tid=6828 (thread nova)
277/294 e por fim **#799 ordinal 234 NtWaitForSingleObjectEx** sobre o
token **0x48000001** (evento de startup, slot 1 da tabela). Falha
0xC0000008 depois dela; o "-> retornou" não é visível porque a linha
era truncada/cortada na TV (reclamação dele: textos grandes ocultos).

Causa tratada: `bridge_resolve_handle_checked` empresta o HANDLE da
tabela sem referência — um NtClose concorrente do mesmo token (ou do
mesmo HANDLE emitido com o mesmo token a outro dono) fecha o objeto
debaixo da espera, e no Xbox esperar num handle fechado levanta
STATUS_INVALID_HANDLE em vez de WAIT_FAILED. Correção: novo
`bridge_dup_handle` duplica o HANDLE antes de toda espera
(NtWaitForSingleObject/Ex, NtWaitForMultipleObjectsEx,
KeWaitForSingleObject, KeWaitForMultipleObjects) e fecha o duplicado
depois; duplicação que falha vira status para o guest, nunca exceção.
Vizinho da mesma classe: KeSetBasePriorityThread passava
`XBOX_TO_NATIVE(objeto guest)` para Get/SetThreadPriority — agora
resolve shadow/token ou vira no-op.

Painel Último erro/log legível: quebra de linha (wrap) em trechos que
cabem, fonte menor, painel quase tela cheia, rolagem no D-pad
cima/baixo, 40 linhas de etapas, e linhas do anel curtas com o NOME
da chamada (`#799 NtWaitForSingleObjectEx(234) tid=6828 a=48000001
... -> resultado`), sem corte lateral. Anel 200 + flush mantidos.

Não declarado resolvido: prova continua sendo logos/título no Xbox.

## Log 0.2.17.0 (2026-12-19, foto do Cleilton) — AV na critical section

Progresso provado: handle inválido (0xC0000008) sumiu; 799 -> 1156
chamadas kernel. Agora exceção 0xC0000005 (access violation) dentro do
próprio exe, após #1156 RtlLeaveCriticalSection(294) tid=2560 sobre a
CS guest 0x83912EF0, sem retorno registrado. Antes: NtSetEvent ok,
threads 2284/2560 entrando/saindo da mesma CS, KeDelayExecutionThread ok.

Causas tratadas na auditoria das critical sections:
1. TryEnter tinha tabela shadow PRÓPRIA na bridge, separada da tabela
   de Enter/Leave (kernel_rtl.c): lock tomado com TryEnter não excluía
   ninguém no caminho Enter, e o Leave dele soltava shadow sem dono —
   LeaveCriticalSection sem dono é indefinido no Win32 e falha no
   container. Agora xbox_RtlTryEnterCriticalSection usa a MESMA shadow.
2. Chave da shadow era o ponteiro cru: o mesmo objeto guest é visível
   no VA base, nos mirrors de 64 MB e na janela contígua
   0x80000000+físico (a CS do log está em 0x83912EF0). Alias diferente
   = shadow diferente = mesmo defeito. Chave agora é o VA guest
   canônico (contígua -> físico, mirrors módulo 64 MB).
3. Leave sem dono agora é recusado e registrado em jogo-saida.log
   (tid, CS, dono, recursão) em vez de derrubar o processo.

## Persistência da importação (pedido do Cleilton, mesmo pacote)

Dados importados vivem no LocalFolder (identidade do pacote estável:
CleiltonBR.MOHEuropeanAssaultUWP / CN=CleiltonBR), então instalar por
cima mantém a cópia; Iniciar já validava pelos arquivos
(GameDataProblem). O que faltava: GameDataReady existia mas nunca era
chamada — o menu abria sem dizer que o jogo já estava importado.
Agora a abertura detecta default.xbe (XBEH) + DATA e mostra
"Jogo importado. Pronto para jogar — Armazenamento > Iniciar o Jogo.",
sem reimportar. Detecção pelos arquivos, sem depender de marcador.

Não declarado resolvido: prova continua sendo logos/título no Xbox.

## Pasta externa selecionável (SSD) — pedido do Cleilton

Armazenamento > "Pasta Externa (SSD)": FolderPicker do sistema +
FutureAccessList (token "ea1943-externa", persiste entre versões com
a mesma identidade do pacote). Cria saves/, texturas/ e config/ na
pasta escolhida; SaveDir passa a apontar para <externa>/saves,
settings.ini para <externa>/config/settings.ini (editável no SSD) e
TexturesDir para <externa>/texturas (texturas customizadas futuras).
"Usar Armazenamento Interno" limpa token e marcador e volta ao
LocalFolder. Se o SSD não estiver conectado, ExternalDir devolve
vazio e tudo cai para o interno sem quebrar. Limite real do
container: o acesso é só à pasta que ele escolher no seletor (sem
capability ampla de disco); caminho bruto fora dela continua negado.

## Tipo App/Jogo no Dev Mode — limitação provada, sem fingir

Ele define o pacote como "jogo" no Dev Home, mas ao instalar versão
nova por cima volta a "app". Investigação: a classificação App/Game
de pacote sideload NÃO vem do manifesto — é preferência do Dev
Home/Device Portal por pacote instalado (Microsoft Learn, "What's
new for UWP on Xbox One": em Dev Home, Games & Apps > View > App
details > mudar o tipo para App/Game; e "Device Portal for Xbox":
a preferência é do console). Não há elemento de manifesto
(TargetDeviceFamily Windows.Xbox já declarado, categoria, extensão)
que fixe "jogo" para sideload; a capability restrita
expandedResources concede recursos de Game Mode mas é concedida por
título via ID@Xbox/Partner Center e pacote mirando Xbox com ela é
rejeitado em certificação — não é a chave da listagem e não foi
declarada (risco de instalação sem prova de efeito na listagem).

Solução persistente do lado do console (documentada pela Microsoft
em "Device Portal for Xbox", Preference Settings): no Device Portal
> Settings > marcar "Treat UWP apps as games by default" — todos os
pacotes UWP passam a ser identificados como jogos (com mais
recursos), inclusive após instalar versão nova por cima. É a rota
que resolve o pedido dele sem depender de redefinir a cada versão.

Resolução 1440p testada por ele sem iniciar: não é defeito gráfico —
o crash é no boot, antes de desenhar qualquer frame.

## Log 0.2.19.0 — queda depois da chamada kernel #1182

Foto do Cleilton: fim do anel com #1173–#1182 TODAS retornando 0
(RtlEnter/LeaveCriticalSection em 83912EF0/83912F28/005245F8,
NtClose token 48000005 ok). A linha da falha ficou fora da foto
(topo do painel rolado) — código da exceção desconhecido nesta
foto. Queda é depois da #1182, fora das chamadas kernel
registradas: inicialização gráfica/áudio/FMV ou código guest sem
bridge.

Resposta (instrumentação fora da bridge, flush por linha no
inicio-jogo.log): host D3D11 device/swapchain, controle
Windows.Gaming.Input, primeiro frame do jogo no scanout, primeiro
Present com jogo rodando; presenter UWP ativo, NV2A definiu
framebuffer, primeiro frame apresentado, primeiro flip GPU;
FMV solicitado pelo guest (video_pump UWP); APU init/VP/DSP/mixer,
XAudio2 ok ou indisponível, thread de frames; OHCI separado da
APU no boot; primeira abertura de arquivo de dados do guest
(caminho + status) na bridge. Guarda: pitch do framebuffer fora
de 1–8 bytes/pixel é recusado no presenter (leitura além do
framebuffer derrubaria o processo). Painel Último erro/log: código
da última falha FIXO no topo, fora da rolagem — a foto sempre
captura. Nada declarado resolvido sem logos/título no Xbox.
Painel (precisão do Cleilton): primeira tela já mostra o essencial
sem rolar — código/módulo da falha + última etapa + últimas ~8
chamadas, fixos no topo; rolagem só para o histórico completo.
Foto única basta.
Painel (reforço do Cleilton): primeira tela = resumo do erro em
português simples — o que aconteceu (código traduzido: handle
inválido, violação de acesso, estouro de pilha, instrução ilegal,
divisão por zero, fastfail), código + módulo, onde parou (última
etapa) e próxima ação (fotografar esta tela). Detalhes técnicos
completos só atrás da rolagem. Uma foto do resumo basta.

Run privada #20 falhou cedo no build do runtime
("build runtime falhou", sem o erro real). Correcao: declaracao
central platform/ea1943_stage_log.h + stub fraco no runtime
(/alternatename no MSVC; membro de lib estatica so entra se
ninguem definiu -- host real e gate M2 nao duplicam), includes
dos arquivos instrumentados conferidos, e build-game.ps1 agora
captura cmake/build do runtime em log e emite as linhas de erro
reais (C/LNK/MSB/CMake) como ::error::, igual compile/link.

Log Xbox 0.2.22.0 (foto 2026-12-19): resumo em portugues funcionou.
Violacao de acesso 0xC0000005 no exe apos #1183/#1184
RtlEnter/LeaveCriticalSection (retornaram 0); queda em codigo
guest/runtime sem bridge. Defeito do resumo: "ONDE PAROU" pegou
linha do host da abertura seguinte (controle detectado) -- corrigido
para ultima etapa do jogo antes da linha FALHA, ignorando host
pos-crash. Captura de excecao agora registra tipo de acesso
(leitura/escrita/execucao) + endereco que falhou, RIP como offset
no exe e retornos da pilha como offsets, para mapear a funcao.
Dispatch kernel sem bridge ja retornava 0; agora tambem nomeia o
ordinal/caller no log de etapas em vez de seguir mudo. Nada
declarado resolvido sem logos/titulo no Xbox.
Run privada #23 falhou na compilacao do host: main.cpp error C2712
(__try em funcao com objetos C++ que exigem unwinding). Varredura
de pilha movida para ScanStackReturns, funcao separada sem objetos
com destrutor; comportamento identico.

Log Xbox 0.2.24.0 (foto 2026-12-19): violacao de acesso, ESCRITA em
0x7666445C (bytes "\dfv" -- endereco montado de texto/caminho ou VA
guest sem traducao de base), RIP exe+0x9C9E9A, apos #1193
RtlLeaveCriticalSection ok. Dois defeitos de exibicao persistiam:
pilha cortada (linha longa + truncamento 240) e ONDE PAROU pegando
linha host pos-crash (janela de 40 linhas nao alcancava a FALHA,
empurrada pelo dump do anel de 200 linhas).
Correcoes: build-game.ps1 linka com /MAP e publica
MOHEuropeanAssaultUWP.map no artefato privado (mapeia exe+0x... ate
a funcao; o offset da 0.2.24.0 nao tem mapa retroativo). Resumo com
linhas curtas separadas (Acesso/VA guest/RIP/Pilha[i]), so nome do
modulo, bytes do endereco como texto e VA guest correspondente via
ea1943_guest_mem_offset. ONDE PAROU via uwp/host/log_parse.h com
janela de 600 linhas, provado por tools/test_log_parse.cpp (4 casos,
incl. foto 0.2.24.0: #1193, nunca host). Quebra do painel 92->76
caracteres. Auditoria de ponteiro host truncado ao guest:
ObReferenceObjectByName e IoBuildSynchronousFsdRequest devolviam
(uint32_t)(uintptr_t)ptr; agora bridge_native_to_guest_va converte
para VA guest ou 0 com log. Causa exata da escrita ainda nao provada
-- proxima foto + mapa nomeiam a funcao. Nada declarado resolvido
sem logos/titulo no Xbox.
