# Build COMPLETO do European Assault 1943 (Marco M3) — roda SOMENTE no
# repositório privado (cleiltonBR/MOH-EuropeanAssault-Private), onde o
# código gerado do jogo vive. Este script é público; o gen nunca é.
#
# Uso (windows-2022, a partir da raiz do checkout público):
#   powershell -File uwp\tools\build-game.ps1 -GenDir <pasta gen> -Version 0.2.1.0
# GenDir = pasta com recomp_*.c / recomp_funcs.h / recomp_stubs_unresolved.c
# gerada pelo pipeline privado (xboxrecomp 0.16.0, compativel com o runtime).
# Antes de compilar, reaplica source/gen_hand_edits.txt via
# tools/replay_gen_hand_edits.py (falha alto se algo nao aplicar).
#
# Saida em .\artifacts\: .appx (host+menu+runtime+jogo), .cer, build-info.

param(
    [Parameter(Mandatory = $true)][string]$GenDir,
    [string]$Version = "0.2.0.0",
    # Primeira prova com gen fresco: compila SEM os hand edits do port PC
    # (76 edits, maioria diagnosticos/experimentos; replay por linha
    # absoluta nao casa com gen de outra geracao). Comportamento original
    # do jogo; edits funcionais voltam depois, um a um.
    [switch]$SkipHandEdits
)

$ErrorActionPreference = "Stop"
trap {
    Write-Host "::error::build-game failed: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    exit 1
}
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$hostDir = Join-Path $root "uwp\host"
$work = Join-Path $root "uwp\build-game"
$layout = Join-Path $work "layout"
$artifacts = Join-Path $root "artifacts"
# Layout do gen privado pode diferir do esperado: localizar de verdade.
# Procura recomp_funcs.h em GenDir, subpastas e pasta pai; lista a arvore
# (so nomes/tamanhos) no log/anotacao para diagnostico sem expor codigo.
$genListing = Get-ChildItem $GenDir -Recurse -File -ErrorAction SilentlyContinue |
    Select-Object -First 80 |
    ForEach-Object { "$($_.FullName.Substring($GenDir.Length)) ($($_.Length))" }
Write-Host "M3: arvore do gen em ${GenDir}:`n$($genListing -join "`n")"
if (-not (Test-Path (Join-Path $GenDir "recomp_funcs.h"))) {
    $found = Get-ChildItem $GenDir -Recurse -Filter "recomp_funcs.h" -File -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if (-not $found) {
        $parent = Split-Path $GenDir -Parent
        if ($parent) {
            $found = Get-ChildItem $parent -Recurse -Filter "recomp_funcs.h" -File -ErrorAction SilentlyContinue |
                Select-Object -First 1
        }
    }
    if ($found) {
        $GenDir = $found.DirectoryName
        Write-Host "M3: GenDir real localizado: $GenDir"
    } else {
        Write-Host "::error::M3 gen sem recomp_funcs.h; arvore: $($genListing -join ' | ')"
        throw "GenDir sem recomp_funcs.h: $GenDir"
    }
}

# --- reaplicar hand edits no gen (idempotente, falha alto) ---
if ($SkipHandEdits) {
    Write-Host "M3: -SkipHandEdits: hand edits do port PC PULADOS nesta prova."
    Write-Host "M3: motivo: gen fresco completo gerado no workflow privado;"
    Write-Host "M3: replay por linha absoluta nao casa com esta geracao de gen."
    Write-Host "M3: comportamento original do jogo; edits funcionais voltam depois."
} else {
    Write-Host "M3: reaplicando gen_hand_edits.txt..."
    & python (Join-Path $root "tools\replay_gen_hand_edits.py") $GenDir `
        --edits (Join-Path $root "source\gen_hand_edits.txt")
    if ($LASTEXITCODE -ne 0) { throw "replay de hand edits falhou" }
}

if (Test-Path $work) { Remove-Item $work -Recurse -Force }
New-Item -ItemType Directory -Force -Path $layout, $artifacts | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $layout "Assets") | Out-Null

$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "Visual Studio nao encontrado" }
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
$sdkBin = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin" -Directory |
    Where-Object { Test-Path (Join-Path $_.FullName "x64\makeappx.exe") } |
    Sort-Object Name -Descending | Select-Object -First 1
$makeappx = Join-Path $sdkBin.FullName "x64\makeappx.exe"
$signtool = Join-Path $sdkBin.FullName "x64\signtool.exe"

function Invoke-Logged([string]$label, [string]$command, [string]$logFile) {
    & cmd.exe /c "$command > `"$logFile`" 2>&1"
    $exit = $LASTEXITCODE
    if (Test-Path $logFile) {
        $log = Get-Content $logFile -Raw -ErrorAction SilentlyContinue
        if ($log) { Write-Host $log }
    } else {
        $log = ""
        Write-Host "::error::M3 ${label}: log nao foi criado ($logFile); causa original e o codigo de saida $exit do comando, nao a leitura do log."
    }
    if ($exit -ne 0) {
        $errs = (($log -split "`n" | Where-Object {
            $_ -match "error C[0-9]+|error LNK[0-9]+|error MSB[0-9]+|unresolved external|fatal error|CMake Error" } |
            Select-Object -First 8) -join " ;; ")
        if (-not $errs) { $errs = "sem linha de erro no log; codigo $exit" }
        if ($errs.Length -gt 6000) { $errs = $errs.Substring(0, 6000) }
        Write-Host "::error::M3 $label falhou (codigo $exit): $errs"
        throw "$label falhou com codigo $exit"
    }
}

# --- runtime UWP (mesmo gate do M2) ---
$runtimeSrc = Join-Path $root "source\xboxrecomp-0.16.0"
$runtimeBuild = Join-Path $work "runtime-uwp"
Invoke-Logged "cmake-runtime" "cmake -S `"$runtimeSrc`" -B `"$runtimeBuild`" -G `"Visual Studio 17 2022`" -A x64 -DXBOXRECOMP_UWP=ON" `
    (Join-Path $work "cmake_runtime.log")
Invoke-Logged "build-runtime" "cmake --build `"$runtimeBuild`" --config Release --parallel" `
    (Join-Path $work "build_runtime.log")
$libs = Get-ChildItem $runtimeBuild -Recurse -Filter "*.lib" |
    Where-Object { $_.Name -notmatch "^(d3d8_smoke)" }

# --- compilar host + jogo + gen num executavel UWP unico ---
# Linha de comando do Windows tem limite (~32k): com centenas de fontes do
# gen, tudo vai em arquivos de resposta (@rsp) — cl e link leem as listas
# do arquivo, nao da linha de comando. Compila em objetos, depois linka.
$exe = Join-Path $layout "MOHEuropeanAssaultUWP.exe"
$objCpp = Join-Path $work "obj-cpp"
$objC = Join-Path $work "obj-c"
# Pastas separadas: host main.cpp e jogo main.c gerariam o mesmo main.obj.
New-Item -ItemType Directory -Force -Path $objCpp, $objC | Out-Null
$genSources = @(Get-ChildItem $GenDir -Recurse -Filter "*.c" |
    ForEach-Object { $_.FullName })
$gameSrc = Join-Path $root "source\mygame\src"
$cppSources = @("$hostDir\main.cpp", "$hostDir\menu.cpp", "$hostDir\game_import.cpp")
$cSources = @("$gameSrc\main.c", "$gameSrc\recomp_manual.c",
              "$gameSrc\game_patches.c", "$gameSrc\recomp_settings.c") + $genSources
Write-Host "M3: fontes: $($cppSources.Count) C++ + $($cSources.Count) C (gen: $($genSources.Count))"
# Includes: replicar os PUBLIC do CMake do runtime/mygame. xboxrecomp.h
# inclui kernel.h/d3d8_xbox.h/dsound_xbox.h/xinput_xbox.h/apu.h/
# nv2a_*.h/qemu_shim.h, que moram em src/<modulo>/ (PUBLIC de cada lib);
# platform/xbox_winnt.h resolve via src/. game_patches.c inclui
# "recomp/gen/recomp_funcs.h": shim com copia do header do gen.
$genShim = Join-Path $work "gen-include"
New-Item -ItemType Directory -Force -Path (Join-Path $genShim "recomp\gen") | Out-Null
Copy-Item (Join-Path $GenDir "recomp_funcs.h") (Join-Path $genShim "recomp\gen\recomp_funcs.h") -Force
# /utf-8: fontes sao UTF-8; sem ele o MSVC le os bytes como
# Windows-1252 e todo acento vira mojibake no Xbox.
$commonOpts = @("/nologo", "/EHsc", "/O2", "/MT", "/bigobj", "/volatile:iso", "/MP", "/utf-8",
    "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DUNICODE", "/D_UNICODE",
    "/DEA1943_UWP", "/DEA1943_FULL_GAME", "/DWINAPI_FAMILY=WINAPI_FAMILY_APP",
    "/I`"$gameSrc`"", "/I`"$gameSrc\recomp`"", "/I`"$GenDir`"",
    "/I`"$genShim`"",
    "/I`"$runtimeSrc\include`"", "/I`"$runtimeSrc\src`"",
    "/I`"$runtimeSrc\src\kernel`"", "/I`"$runtimeSrc\src\d3d`"",
    "/I`"$runtimeSrc\src\audio`"", "/I`"$runtimeSrc\src\input`"",
    "/I`"$runtimeSrc\src\apu`"", "/I`"$runtimeSrc\src\nv2a`"",
    "/I`"$runtimeSrc\src\platform`"", "/I`"$runtimeSrc\src\usb`"",
    "/I`"$runtimeSrc\src\video`"", "/c")
function Write-Rsp([string]$path, [string[]]$lines) {
    # ASCII: caminhos do runner sao ASCII; cl/link leem rsp sem BOM.
    [IO.File]::WriteAllLines($path, $lines, [Text.Encoding]::ASCII)
}
$cppRsp = Join-Path $work "compile-cpp.rsp"
Write-Rsp $cppRsp (@("/std:c++20", "/Fo`"$objCpp\\`"") + $commonOpts +
    ($cppSources | ForEach-Object { "`"$_`"" }))
$cRsp = Join-Path $work "compile-c.rsp"
Write-Rsp $cRsp (@("/Fo`"$objC\\`"") + $commonOpts + ($cSources | ForEach-Object { "`"$_`"" }))

Write-Host "M3: compilando host C++..."
Invoke-Logged "compile-cpp" "call `"$vcvars`" >nul && cl.exe @`"$cppRsp`"" `
    (Join-Path $work "compile_cpp.log")
Write-Host "M3: compilando jogo + gen C..."
Invoke-Logged "compile-c" "call `"$vcvars`" >nul && cl.exe @`"$cRsp`"" `
    (Join-Path $work "compile_c.log")

$objs = @(Get-ChildItem $objCpp, $objC -Filter "*.obj" | ForEach-Object { "`"$($_.FullName)`"" })
if ($objs.Count -lt ($cppSources.Count + $cSources.Count)) {
    throw "objetos gerados ($($objs.Count)) menos que fontes ($($cppSources.Count + $cSources.Count))"
}
$linkRsp = Join-Path $work "link.rsp"
# /MAP: mapa de simbolos publicado no artefato (privado) para mapear
# RIP/pilha do resumo do erro (exe+0x...) ate a funcao -- log
# 0.2.24.0 caiu em exe+0x9C9E9A sem mapa para nomear.
$mapFile = Join-Path $artifacts "MOHEuropeanAssaultUWP.map"
Write-Rsp $linkRsp (@("/nologo", "/APPCONTAINER", "/SUBSYSTEM:WINDOWS",
    "/LARGEADDRESSAWARE", "/MAP:`"$mapFile`"", "/OUT:`"$exe`"") + $objs +
    @($libs | ForEach-Object { "`"$($_.FullName)`"" }) +
    @("windowsapp.lib", "d3d11.lib", "dxgi.lib", "dxguid.lib", "d2d1.lib",
      "dwrite.lib", "windowscodecs.lib", "xaudio2_8.lib", "mfplat.lib",
      "mfreadwrite.lib", "mfuuid.lib", "mf.lib", "bcrypt.lib", "xinput.lib"))
Write-Host "M3: linkando executavel completo ($($objs.Count) objetos)..."
Invoke-Logged "link" "call `"$vcvars`" >nul && link.exe @`"$linkRsp`"" `
    (Join-Path $work "link.log")

# --- gate anti-mojibake: textos PT-BR em UTF-16LE corretos no exe ---
# Sem /utf-8 o MSVC grava os acentos quebrados; o build falha se o texto
# correto nao estiver no binario ou se a forma quebrada estiver.
$exeBytes = [IO.File]::ReadAllBytes($exe)
$exeText = [Text.Encoding]::Unicode.GetString($exeBytes)
$esperados = @(("Gr" + [char]0xE1 + "ficos"), ("OP" + [char]0xC7 + [char]0xD5 + "ES"),
    ([char]0xC1 + "udio"), ("Resolu" + [char]0xE7 + [char]0xE3 + "o"),
    ("Padr" + [char]0xF5 + "es"))
foreach ($esperado in $esperados) {
    if (-not $exeText.Contains($esperado)) {
        throw "gate mojibake: texto esperado ausente no exe: $esperado"
    }
}
if ($exeText.Contains("Gr" + [char]0xC3 + [char]0xA1 + "ficos")) {
    throw "gate mojibake: forma quebrada (dupla codificacao) presente no exe"
}
Write-Host "M3: gate anti-mojibake OK (textos PT-BR corretos no exe)"

# --- gate de imports (zero dependencia, sem desktop) ---
$imports = & cmd.exe /c "call `"$vcvars`" >nul && dumpbin.exe /nologo /dependents `"$exe`""
$importText = ($imports | Out-String)
Write-Host "Imports:`n$importText"
if ($importText -match "GDI32|WINMM|DBGHELP|VCRUNTIME|MSVCP|api-ms-win-crt") {
    throw "import proibido no executavel completo"
}

# --- assets + manifesto + pacote (igual ao build-package.ps1) ---
$assets = Join-Path $layout "Assets"
foreach ($asset in (Get-ChildItem (Join-Path $hostDir "assets") -Filter "*.b64")) {
    $name = $asset.Name -replace '\.b64$', ''
    [IO.File]::WriteAllBytes((Join-Path $assets $name),
        [Convert]::FromBase64String((Get-Content $asset.FullName -Raw)))
}
$manifest = Get-Content (Join-Path $hostDir "AppxManifest.xml") -Raw
$manifest = $manifest -replace 'Version="0\.1\.0\.0"', "Version=`"$Version`""
Set-Content -Path (Join-Path $layout "AppxManifest.xml") -Value $manifest -Encoding UTF8

$appxName = "EuropeanAssault1943_${Version}_x64.appx"
$appx = Join-Path $artifacts $appxName
& $makeappx pack /d $layout /p $appx /o
if ($LASTEXITCODE -ne 0) { throw "makeappx falhou" }
$cert = New-SelfSignedCertificate -Type Custom -Subject "CN=CleiltonBR" `
    -KeyUsage DigitalSignature -FriendlyName "MOH UWP dev (CI)" `
    -CertStoreLocation "Cert:\CurrentUser\My" `
    -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
$pfx = Join-Path $work "dev-cert.pfx"
$pfxPassword = ConvertTo-SecureString "moh-uwp-ci-dev" -AsPlainText -Force
Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $pfxPassword | Out-Null
Export-Certificate -Cert $cert -FilePath (Join-Path $artifacts "MOHEuropeanAssaultUWP.cer") | Out-Null
& $signtool sign /fd SHA256 /f $pfx /p "moh-uwp-ci-dev" $appx
if ($LASTEXITCODE -ne 0) { throw "signtool falhou" }
Remove-Item $pfx -Force

$hash = (Get-FileHash $appx -Algorithm SHA256).Hash
$size = (Get-Item $appx).Length
@"
Pacote: $appxName
Versao: $Version
Arquitetura: x64
Tamanho: $size bytes
SHA-256: $hash
Mapa de simbolos: MOHEuropeanAssaultUWP.map (mapeia exe+0x... do log)
Conteudo: European Assault 1943 COMPLETO (menu + runtime + jogo recompilado).
Hand edits: $(if ($SkipHandEdits) { "pulados nesta prova (gen fresco, comportamento original)" } else { "reaplicados" })
Dados do jogo: importados pelo usuario no app (pasta default.xbe+DATA ou ISO).
Dependencias: nenhuma (CRT estatico /MT).
Imports:
$importText
"@ | Set-Content (Join-Path $artifacts "build-info.txt") -Encoding UTF8
Copy-Item (Join-Path $hostDir "LEIA-ME-INSTALACAO.txt") $artifacts -Force
Write-Host "M3 OK: $appx ($size bytes) SHA-256 $hash"
