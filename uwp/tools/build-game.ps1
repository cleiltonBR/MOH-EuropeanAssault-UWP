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

# --- runtime UWP (mesmo gate do M2) ---
$runtimeSrc = Join-Path $root "source\xboxrecomp-0.16.0"
$runtimeBuild = Join-Path $work "runtime-uwp"
& cmake -S $runtimeSrc -B $runtimeBuild -G "Visual Studio 17 2022" -A x64 -DXBOXRECOMP_UWP=ON
if ($LASTEXITCODE -ne 0) { throw "cmake runtime falhou" }
& cmake --build $runtimeBuild --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "build runtime falhou" }
$libs = Get-ChildItem $runtimeBuild -Recurse -Filter "*.lib" |
    Where-Object { $_.Name -notmatch "^(d3d8_smoke)" }
$libArgs = ($libs | ForEach-Object { "`"$($_.FullName)`"" }) -join " "

# --- compilar host + jogo + gen num executavel UWP unico ---
$exe = Join-Path $layout "MOHEuropeanAssaultUWP.exe"
$genSources = Get-ChildItem $GenDir -Recurse -Filter "*.c" |
    ForEach-Object { "`"$($_.FullName)`"" }
$gameSrc = Join-Path $root "source\mygame\src"
$sources = @(
    "`"$hostDir\main.cpp`"", "`"$hostDir\menu.cpp`"", "`"$hostDir\game_import.cpp`"",
    "`"$gameSrc\main.c`"", "`"$gameSrc\recomp_manual.c`"",
    "`"$gameSrc\game_patches.c`"", "`"$gameSrc\recomp_settings.c`""
) + $genSources
$includes = "/I`"$gameSrc`" /I`"$gameSrc\recomp`" /I`"$GenDir`" /I`"$runtimeSrc\include`""
# /bigobj + /volatile:iso: mesmos motivos do CMake do port de PC.
$clCmd = "call `"$vcvars`" >nul && cl.exe /nologo /std:c++20 /EHsc /O2 /MT /bigobj /volatile:iso " +
    "/DWIN32_LEAN_AND_MEAN /DNOMINMAX /DUNICODE /D_UNICODE " +
    "/DEA1943_UWP /DEA1943_FULL_GAME /DWINAPI_FAMILY=WINAPI_FAMILY_APP " +
    "$includes /Fe:`"$exe`" $($sources -join ' ') " +
    "/link /APPCONTAINER /SUBSYSTEM:WINDOWS /LARGEADDRESSAWARE $libArgs " +
    "windowsapp.lib d3d11.lib dxgi.lib dxguid.lib d2d1.lib dwrite.lib windowscodecs.lib " +
    "xaudio2_8.lib mfplat.lib mfreadwrite.lib mfuuid.lib mf.lib bcrypt.lib xinput.lib"
Write-Host "M3: compilando executavel completo (host+runtime+jogo+gen)..."
$logFile = Join-Path $work "game_build.log"
& cmd.exe /c "$clCmd > `"$logFile`" 2>&1"
$buildExit = $LASTEXITCODE
$log = Get-Content $logFile -Raw
Write-Host $log
if ($buildExit -ne 0) {
    $errs = (($log -split "`n" | Where-Object { $_ -match "error C[0-9]+|unresolved external" } |
        Select-Object -First 5) -join " ;; ")
    if ($errs.Length -gt 6000) { $errs = $errs.Substring(0, 6000) }
    Write-Host "::error::M3 build errors: $errs"
    throw "build completo falhou com codigo $buildExit"
}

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
Conteudo: European Assault 1943 COMPLETO (menu + runtime + jogo recompilado).
Hand edits: $(if ($SkipHandEdits) { "pulados nesta prova (gen fresco, comportamento original)" } else { "reaplicados" })
Dados do jogo: importados pelo usuario no app (pasta default.xbe+DATA ou ISO).
Dependencias: nenhuma (CRT estatico /MT).
Imports:
$importText
"@ | Set-Content (Join-Path $artifacts "build-info.txt") -Encoding UTF8
Copy-Item (Join-Path $hostDir "LEIA-ME-INSTALACAO.txt") $artifacts -Force
Write-Host "M3 OK: $appx ($size bytes) SHA-256 $hash"
