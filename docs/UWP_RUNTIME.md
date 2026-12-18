# European Assault 1943 — runtime como UWP (Marco M2)

Objetivo do M2: as bibliotecas do runtime (`source/xboxrecomp-0.16.0`)
compilarem como UWP x64 no CI, com gate real — nada de descobrir API de
desktop só no Xbox do Cleilton.

## Como o gate funciona

- Opção CMake `XBOXRECOMP_UWP=ON`: define
  `WINAPI_FAMILY=WINAPI_FAMILY_APP` (APIs de desktop somem dos headers e
  o compilador acusa o uso), compila com `/APPCONTAINER` e CRT estático
  `/MT` (zero dependência, sem Microsoft.VCLibs).
- `uwp/tools/build-package.ps1`, depois de empacotar o menu, configura e
  compila o runtime e linka **todas** as bibliotecas numa DLL de teste
  com `/WHOLEARCHIVE` + `/APPCONTAINER`, só com libs permitidas
  (`windowsapp`, `d3d11`, `dxgi`, `dxguid`, `xaudio2_8`, `mfplat`,
  `mfreadwrite`, `mfuuid`, `mf`, `bcrypt`, `xinput`).
- `dumpbin /dependents` nessa DLL: se aparecer `GDI32`, `WINMM`,
  `DBGHELP` ou CRT dinâmico, o build **falha**. `D3DCOMPILER_47` é
  inbox no UWP (`D3DCompile` consta da lista oficial de DLLs UWP da
  Microsoft), então compilação de shader em runtime é permitida e não
  é import proibido — correção registrada em 2026-12-18.
- Erros de compilação/link são emitidos como anotações `::error::` da
  run, para leitura sem login.

## APIs de desktop removidas/condicionadas e substitutos

| Onde | Desktop | UWP | Comportamento |
|---|---|---|---|
| `src/apu` link | `kernel32 winmm ole32` | `xaudio2_8 windowsapp` | XAudio2 é o backend real |
| `src/apu/apu_core.c` | fallback `waveOut` (winmm) | inerte, retorna erro | Sem XAudio2, monitor sem saída e log registra; nunca finge áudio |
| `src/audio` link | `ole32` | `windowsapp` | Media Foundation continua (WMA→PCM) |
| `src/d3d` link | `d3dcompiler` | via `#pragma comment(lib)` | `D3DCOMPILER_47` é inbox no UWP; `D3DCompile` em runtime é permitido |
| `src/d3d` | smoke test offline | fora do alvo UWP | Teste de desktop, não entra no pacote |
| `src/input` | `mkb_input.c` (raw input mouse/teclado) | `mkb_input_uwp.c` | Camada desativada (estado documentado de desligado): pad físico passa intacto; contadores de teclas F zerados |
| `src/kernel` link | `kernel32 gdi32 d3dcompiler` | `bcrypt d3d11 dxguid windowsapp` | Crypto via BCrypt (permitido) |
| `src/nv2a` link | `kernel32` | `windowsapp` | — |
| `src/video` link | `ole32 d3dcompiler` | `windowsapp` | FMV via Media Foundation continua |
| `src/kernel/kernel_path.c` | `shlobj`/CSIDL | criação recursiva `CreateDirectoryW` | Host passa game/save dir explícitos (app data, M4) |
| `src/video/fb_present.c`+`gpu_present.c`+`screen_fx.c`+`war_cursor.c` | janela GDI/D3D11 desktop | `fb_present_uwp.c` | Host é dono da CoreWindow/swap chain; runtime guarda estado e converte o frame (mesma conversão) para scanout do host via `xbox_FramebufferUwpFrame()` |
| `src/video/video_pump.c` | janela própria p/ FMV | inerte com log, retorna -1 | FMV é do host (Media Foundation na textura/swap chain, M3); nunca finge tocar |
| `src/kernel/icon_swap.c` | redraw GDI de prompts | `icon_swap_uwp.c` | No Xbox o pad é Xbox: arte original dos prompts já é a certa; publish/serial reais, downsample real |
| `src/d3d/d3d8_device.c` | pump `PeekMessage` | fora no UWP | Quem bombeia mensagens é o host (CoreWindow/dispatcher) |
| `src/kernel/kernel_bridge.c` | `timeBeginPeriod` (winmm) | fora no UWP | Timer de alta resolução continua; sem winmm no container |
| `src/kernel/nv2a_gpu.c` | screenshot GDI+, `GetClientRect` | log/OSD, tamanho lógico | PNG é do host (M3); dump BMP do framebuffer continua |
| debug keys (`nv2a_pb_exec`, `nv2a_pb_replay`) | `GetAsyncKeyState` | fora no UWP | Sem teclado desktop no container; caminhos de debug, não gameplay |

Nada aqui é stub silencioso de gameplay: o único caminho inerte é o
fallback waveOut, que já era secundário atrás do XAudio2.

## Estado

- Runs #8–#11: erros pontuais corrigidos um a um (waveOut,
  WAVEFORMATEX, CSIDL). Run #12: `video_pump.c` WNDCLASSA — janela
  desktop; correção em lote acima (apresentador UWP, icon_swap UWP,
  pump/winmm/GDI+/debug keys condicionados).
- Runs #13–#29: link whole-archive iterado símbolo a símbolo
  (`__acrt_iob_func` → CRT estático explícito no gate; globais do
  apresentador/mkb; título de janela do replay condicionado; símbolos
  do código do título — `recomp_lookup`, `recomp_lookup_manual`,
  `fe_menu_get_pb_state`, `g_fe_cursor` — em
  `uwp/tools/runtime_gate_stubs.c`, **só do gate, nunca empacotado**;
  definições reais vêm do código gerado privado no M3).
- **M2 FECHADO: run #30 verde** (2026-12-18, commit `3744d50`,
  https://github.com/cleiltonBR/MOH-EuropeanAssault-UWP/actions/runs/50411480266).
  Runtime inteiro compila com `WINAPI_FAMILY_APP` + `/APPCONTAINER` +
  `/MT`, linka whole-archive só com libs permitidas e o gate de
  imports passou: só `api-ms-win-core-*`, `d3d11.dll`,
  `D3DCOMPILER_47.dll` (inbox UWP) e `KERNEL32.dll` — sem
  GDI32/WINMM/DBGHELP/CRT dinâmico. Pacote do menu intacto
  (artefato 3,38 MB). **Nada provado no Xbox** — CI verde não é
  prova de aparelho; nenhum teste pedido ao usuário nesta etapa.

## Próximos passos

- **M3:** ligar o jogo com o código gerado privado (fora do repo
  público), host faz scanout do frame e FMV, prova = logos/título no Xbox.
- **M4:** importação dos dados do usuário nos dois formatos exigidos —
  pasta com `default.xbe` + `DATA` e arquivo ISO (extraído para a pasta
  de dados do app) — saves em app data, controle mapeado, áudio.
