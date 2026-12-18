# UWP/Xbox

Host UWP do port para Xbox em Developer Mode. Estado e marcos em
[`docs/UWP_AUDIT_E_MARCOS.md`](../docs/UWP_AUDIT_E_MARCOS.md).

- `host/main.cpp` — app UWP de diagnóstico (marco 1): ciclo de vida,
  Direct3D 11 na CoreWindow, controle via `Windows.Gaming.Input` e log
  na pasta de dados do app. Ainda não contém o jogo nem o runtime.
- `host/AppxManifest.xml` — manifesto do pacote x64 (Windows.Xbox +
  Windows.Universal), sem capabilities por enquanto.
- `host/LEIA-ME-INSTALACAO.txt` — instalação pelo Device Portal e o
  teste curto no console (vai junto no artefato).
- `tools/build-package.ps1` — compila, gera logos, empacota `.appx` e
  assina com certificado de desenvolvimento gerado no runner.
- `.github/workflows/uwp-package.yml` — CI no `windows-2022` que publica
  o artefato `moh-european-assault-uwp-x64` (`.appx` + `.cer` + roteiro).

Nenhum dado do jogo, XBE ou código gerado entra neste diretório ou no
pacote público.
