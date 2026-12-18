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
  `D3DCOMPILER`, `DBGHELP` ou CRT dinâmico, o build **falha**.
- Erros de compilação/link são emitidos como anotações `::error::` da
  run, para leitura sem login.

## APIs de desktop removidas/condicionadas e substitutos

| Onde | Desktop | UWP | Comportamento |
|---|---|---|---|
| `src/apu` link | `kernel32 winmm ole32` | `xaudio2_8 windowsapp` | XAudio2 é o backend real |
| `src/apu/apu_core.c` | fallback `waveOut` (winmm) | inerte, retorna erro | Sem XAudio2, monitor sem saída e log registra; nunca finge áudio |
| `src/audio` link | `ole32` | `windowsapp` | Media Foundation continua (WMA→PCM) |
| `src/d3d` link | `d3dcompiler` | removido | Shaders devem ser pré-compilados no CI (M3); compilação em runtime não existe no UWP |
| `src/d3d` | smoke test offline | fora do alvo UWP | Teste de desktop, não entra no pacote |
| `src/input` | `mkb_input.c` (raw input mouse/teclado) | fora do alvo UWP | Controle é Windows.Gaming.Input/XInput; mouse/teclado não é caminho do Xbox |
| `src/kernel` link | `kernel32 gdi32 d3dcompiler` | `bcrypt d3d11 dxguid windowsapp` | Crypto via BCrypt (permitido) |
| `src/nv2a` link | `kernel32` | `windowsapp` | — |
| `src/video` link | `ole32 d3dcompiler` | `windowsapp` | FMV via Media Foundation continua |

Nada aqui é stub silencioso de gameplay: o único caminho inerte é o
fallback waveOut, que já era secundário atrás do XAudio2.

## Estado

- Sonda inicial (run #8/#9): só a APU falhou, pelo fallback waveOut —
  corrigido acima. As demais bibliotecas compilaram com a família APP.
- Confirmação final: run verde com gate de link/imports (registrar
  número aqui ao fechar o M2).

## Próximos passos

- **M3:** ligar o jogo com o código gerado privado (fora do repo
  público), pré-compilar shaders no CI, prova = logos/título no Xbox.
- **M4:** importação dos dados do usuário nos dois formatos exigidos —
  pasta com `default.xbe` + `DATA` e arquivo ISO (extraído para a pasta
  de dados do app) — saves em app data, controle mapeado, áudio.
