# Port UWP/Xbox — dependências exatas (2026-12-18)

Decisão: **rota sem dependências**. O pacote instala sozinho pelo Device
Portal; Cleilton não precisa de PC, Visual Studio nem caçar pacote nenhum.

## O que acompanha a instalação

| Item | Precisa? | Por quê |
|---|---|---|
| `MOHEuropeanAssaultUWP_<versão>_x64.appx` | **Sim** | É o pacote do app (x64, Windows.Xbox + Windows.Universal). |
| `MOHEuropeanAssaultUWP.cer` | Só se o portal pedir | Certificado público de desenvolvimento que assinou o pacote; gerado no CI a cada build. A chave privada nunca sai do runner. |
| `Microsoft.VCLibs.140.00.UWPDesktop` (x64) | **Não** | Só é exigido quando o CRT do Visual C++ é ligado dinamicamente (`/MD`). Ligamos estático (`/MT`) em tudo. |
| `Microsoft.VCLibs.140.00` | **Não** | Idem; era o pacote do C++/CX antigo, que não usamos. |
| .NET Native / `Microsoft.NET.CoreRuntime` | **Não** | Nenhum código .NET/C# no caminho. |
| Pacote do C++/WinRT | **Não** | C++/WinRT é só cabeçalho (headers do Windows SDK); compila para dentro do executável, sem DLL nem pacote framework. |
| Visual Studio no PC do usuário | **Não** | Quem compila é o GitHub Actions (`windows-2022`). Instalação é pelo Device Portal no navegador do celular. |
| Conta/ativação Developer Mode | Já é dele | Pré-requisito do console, uma vez só; não é dependência do pacote. |

## Por que dá para dispensar (prova a partir da ligação escolhida)

- Host do marco 1 (`uwp/host/main.cpp`) compila com `cl.exe /MT
  /APPCONTAINER` e linka só bibliotecas do sistema presentes no Xbox:
  `windowsapp.lib` (WinRT), `d3d11.lib`, `dxgi.lib`. Nenhuma DLL do Visual
  C++ (`VCRUNTIME140.dll`, `MSVCP140.dll`, `api-ms-win-crt-*`) entra na
  tabela de imports — o script de build roda `dumpbin /dependents` e
  **falha o build** se alguma aparecer, registrando a lista em
  `build-info.txt` do artefato.
- O manifesto não declara nenhum `<PackageDependency>` de framework.
- A mesma regra vale para os próximos marcos: runtime e código gerado
  compilam `/MT`, sem C++/CX e sem .NET. Componentes do sistema que o
  runtime usa (XAudio2, Media Foundation, BCrypt, Direct3D 11) já vivem
  no Xbox e não são pacotes instaláveis à parte.
- Exceção conhecida que **não** vira dependência: `d3dcompiler` (compilar
  shader em runtime) não é permitido em app UWP; a solução é pré-compilar
  os shaders no CI e embutir o bytecode, não instalar pacote nenhum.

## O que ele precisa ter no Xbox

1. Developer Mode ativado e Dev Home instalado (já tem).
2. Device Portal ligado (Remote Access) com usuário/senha, na mesma rede
   do celular.
3. Recomendado para o jogo completo: `DefaultUWPContentTypeToGame = true`
   no Device Portal (Settings) + reiniciar, para o app receber orçamento
   de memória de jogo em vez de app.
4. Espaço livre para o pacote e, nos marcos seguintes, para os dados do
   jogo importados e saves em app data.

Nada além disso. Se um dia uma dependência real aparecer, ela entra nesta
lista com nome, versão e arquitetura exatos **antes** de ir para o pacote —
nunca como surpresa na instalação.
