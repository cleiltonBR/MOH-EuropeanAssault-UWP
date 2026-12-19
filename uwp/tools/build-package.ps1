# Build do pacote UWP/Xbox (marco 1) no GitHub Actions (windows-2022).
#
# O que faz, sem Visual Studio aberto e sem projeto .vcxproj:
#   1. compila uwp/host/main.cpp como app UWP x64 (cl.exe + /APPCONTAINER,
#      CRT estatico /MT para nao depender do pacote VCLibs);
#   2. gera os logos PNG do manifesto;
#   3. monta o layout e empacota com makeappx (.appx x64);
#   4. assina com certificado de desenvolvimento autoassinado gerado na
#      hora (CN=CleiltonBR, igual ao Publisher do manifesto). A chave
#      privada (.pfx) nunca sai do runner; so o .cer publico e publicado.
#
# Saida em .\artifacts\: .appx, .cer, LEIA-ME-INSTALACAO.txt, build-info.txt
# Uso: powershell -File uwp\tools\build-package.ps1 [-Version 0.1.42.0]

param(
    [string]$Version = "0.1.0.0"
)

$ErrorActionPreference = "Stop"
trap {
    Write-Host "::error::build-package failed: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    exit 1
}
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$hostDir = Join-Path $root "uwp\host"
$work = Join-Path $root "uwp\build"
$layout = Join-Path $work "layout"
$artifacts = Join-Path $root "artifacts"

if (Test-Path $work) { Remove-Item $work -Recurse -Force }
New-Item -ItemType Directory -Force -Path $layout, $artifacts | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $layout "Assets") | Out-Null

# --- localizar Visual Studio (cl.exe) e Windows SDK (makeappx/signtool) ---
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe nao encontrado" }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "Visual Studio com ferramentas C++ nao encontrado" }
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
Write-Host "VS: $vsPath"

$sdkBin = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin" -Directory |
    Where-Object { Test-Path (Join-Path $_.FullName "x64\makeappx.exe") } |
    Sort-Object Name -Descending | Select-Object -First 1
if (-not $sdkBin) { throw "Windows SDK (makeappx.exe) nao encontrado" }
$makeappx = Join-Path $sdkBin.FullName "x64\makeappx.exe"
$signtool = Join-Path $sdkBin.FullName "x64\signtool.exe"
Write-Host "SDK: $($sdkBin.FullName)"

# --- compilar o host UWP ---
$exe = Join-Path $layout "MOHEuropeanAssaultUWP.exe"
$mainCpp = Join-Path $hostDir "main.cpp"
$clCmd = "call `"$vcvars`" >nul && cl.exe /nologo /std:c++20 /EHsc /O2 /MT /utf-8 " +
    "/DWIN32_LEAN_AND_MEAN /DNOMINMAX /DUNICODE /D_UNICODE " +
    "/Fe:`"$exe`" `"$mainCpp`" `"$hostDir\menu.cpp`" `"$hostDir\game_import.cpp`" " +
    "/link /APPCONTAINER /SUBSYSTEM:WINDOWS windowsapp.lib d3d11.lib dxgi.lib d2d1.lib dwrite.lib windowscodecs.lib"
Write-Host "Compilando host UWP x64..."
& cmd.exe /c $clCmd
if ($LASTEXITCODE -ne 0) { throw "cl.exe falhou com codigo $LASTEXITCODE" }
if (-not (Test-Path $exe)) { throw "executavel nao foi gerado" }

# --- prova de zero dependencias: imports do executavel ---
# CRT estatico (/MT) significa nenhuma DLL do Visual C++ na tabela de
# imports e nenhum pacote Microsoft.VCLibs na instalacao. Se alguma
# aparecer, o build falha aqui em vez de virar surpresa no Xbox.
$dumpCmd = "call `"$vcvars`" >nul && dumpbin.exe /nologo /dependents `"$exe`""
$imports = & cmd.exe /c $dumpCmd
if ($LASTEXITCODE -ne 0) { throw "dumpbin falhou com codigo $LASTEXITCODE" }
$importText = ($imports | Out-String)
Write-Host "Imports do executavel:`n$importText"
if ($importText -match "VCRUNTIME|MSVCP|api-ms-win-crt|CONCRT") {
    throw "CRT dinamico detectado nos imports: pacote passaria a exigir Microsoft.VCLibs"
}

# --- artes do pacote (logo/capa aprovados pelo Cleilton) ---
# Os PNGs vivem no repo como texto base64 (uwp/host/assets/*.png.b64)
# porque o push pelo app do GitHub so aceita UTF-8; aqui decodificamos
# para o layout do pacote nos tamanhos/escalas do manifesto, para o jogo
# aparecer na biblioteca do Xbox com capa e icone como um jogo da loja.
$assets = Join-Path $layout "Assets"
$assetSource = Join-Path $hostDir "assets"
$assetFiles = Get-ChildItem $assetSource -Filter "*.b64"
if ($assetFiles.Count -lt 17) { throw "assets do pacote incompletos: $($assetFiles.Count) arquivos" }
foreach ($asset in $assetFiles) {
    $pngName = $asset.Name -replace '\.b64$', ''
    $bytes = [Convert]::FromBase64String((Get-Content $asset.FullName -Raw))
    [IO.File]::WriteAllBytes((Join-Path $assets $pngName), $bytes)
}
Write-Host "Assets decodificados: $($assetFiles.Count) imagens"

# --- manifesto com a versao deste build ---
$manifest = Get-Content (Join-Path $hostDir "AppxManifest.xml") -Raw
$manifest = $manifest -replace 'Version="0\.1\.0\.0"', "Version=`"$Version`""
Set-Content -Path (Join-Path $layout "AppxManifest.xml") -Value $manifest -Encoding UTF8

# --- empacotar ---
$appxName = "MOHEuropeanAssaultUWP_${Version}_x64.appx"
$appx = Join-Path $artifacts $appxName
Write-Host "Empacotando $appxName..."
& $makeappx pack /d $layout /p $appx /o
if ($LASTEXITCODE -ne 0) { throw "makeappx falhou com codigo $LASTEXITCODE" }

# --- certificado de desenvolvimento + assinatura ---
$cert = New-SelfSignedCertificate -Type Custom -Subject "CN=CleiltonBR" `
    -KeyUsage DigitalSignature -FriendlyName "MOH UWP dev (CI)" `
    -CertStoreLocation "Cert:\CurrentUser\My" `
    -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
$pfx = Join-Path $work "dev-cert.pfx"
$pfxPassword = ConvertTo-SecureString "moh-uwp-ci-dev" -AsPlainText -Force
Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $pfxPassword | Out-Null
Export-Certificate -Cert $cert -FilePath (Join-Path $artifacts "MOHEuropeanAssaultUWP.cer") | Out-Null

Write-Host "Assinando pacote..."
& $signtool sign /fd SHA256 /f $pfx /p "moh-uwp-ci-dev" $appx
if ($LASTEXITCODE -ne 0) { throw "signtool falhou com codigo $LASTEXITCODE" }
Remove-Item $pfx -Force

# --- informacoes do build + instrucoes ---
$hash = (Get-FileHash $appx -Algorithm SHA256).Hash
$size = (Get-Item $appx).Length
@"
Pacote: $appxName
Versao: $Version
Arquitetura: x64
Tamanho: $size bytes
SHA-256: $hash
Conteudo: host UWP de diagnostico (marco 1). Ainda nao contem o jogo.
Dependencias de instalacao: nenhuma (CRT estatico /MT; sem Microsoft.VCLibs, sem .NET).
Imports do executavel (dumpbin /dependents):
$importText
"@ | Set-Content (Join-Path $artifacts "build-info.txt") -Encoding UTF8

Copy-Item (Join-Path $hostDir "LEIA-ME-INSTALACAO.txt") $artifacts -Force

Write-Host "OK: $appx ($size bytes)"
Write-Host "SHA-256: $hash"

# --- Marco M2: runtime compilando como UWP + gate de imports ---
# (docs/UWP_RUNTIME.md registra APIs condicionadas e substitutos.)
# Compila as bibliotecas do runtime (source/xboxrecomp-0.16.0) com
# WINAPI_FAMILY=WINAPI_FAMILY_APP e /APPCONTAINER, depois linka TODAS
# numa DLL de teste (whole-archive) so com libs permitidas. Se alguma
# API de desktop (gdi32/winmm/user32 classico etc.) for
# (D3DCOMPILER_47 e inbox no UWP: D3DCompile consta da lista oficial
# de DLLs UWP, entao nao e import proibido.)
# usada, o link ou o dumpbin acusam aqui, nao no Xbox do Cleilton.
$runtimeSrc = Join-Path $root "source\xboxrecomp-0.16.0"
$runtimeBuild = Join-Path $work "runtime-uwp"
Write-Host "M2: configurando runtime UWP..."
& cmake -S $runtimeSrc -B $runtimeBuild -G "Visual Studio 17 2022" -A x64 -DXBOXRECOMP_UWP=ON
if ($LASTEXITCODE -ne 0) { throw "cmake (runtime UWP) falhou com codigo $LASTEXITCODE" }
Write-Host "M2: compilando bibliotecas do runtime UWP..."
$buildLogFile = Join-Path $work "runtime_build.log"
& cmd.exe /c "cmake --build `"$runtimeBuild`" --config Release --parallel > `"$buildLogFile`" 2>&1"
$buildExit = $LASTEXITCODE
$buildLog = Get-Content $buildLogFile -Raw
Write-Host $buildLog
if ($buildExit -ne 0) {
    $errs = (($buildLog -split "`n" | Where-Object { $_ -match "error C[0-9]+|fatal error" } |
        Select-Object -First 3) -join " ;; ")
    if ($errs.Length -gt 6000) { $errs = $errs.Substring(0, 6000) }
    Write-Host "::error::M2 compile errors: $errs"
    throw "build do runtime UWP falhou com codigo $buildExit"
}

$libs = Get-ChildItem $runtimeBuild -Recurse -Filter "*.lib" |
    Where-Object { $_.Name -notmatch "^(d3d8_smoke)" }
Write-Host "M2: bibliotecas geradas: $($libs.Name -join ', ')"
$whole = ($libs | ForEach-Object { "/WHOLEARCHIVE:`"$($_.FullName)`"" }) -join " "
$linkTest = Join-Path $work "runtime_link_test.dll"
$gateStub = Join-Path $root "uwp\tools\runtime_gate_stubs.c"
$linkCmd = "call `"$vcvars`" >nul && cl.exe /nologo /c /MT /Fo:`"$work\runtime_gate_stubs.obj`" `"$gateStub`" && link.exe /nologo /DLL /NOENTRY /APPCONTAINER /MACHINE:X64 " +
    "`"$work\runtime_gate_stubs.obj`" " +
    "/OUT:`"$linkTest`" $whole windowsapp.lib d3d11.lib dxgi.lib dxguid.lib xaudio2_8.lib " +
    "mfplat.lib mfreadwrite.lib mfuuid.lib mf.lib bcrypt.lib xinput.lib " +
    "libcmt.lib libvcruntime.lib libucrt.lib"
Write-Host "M2: linkando gate whole-archive..."
$linkLogFile = Join-Path $work "runtime_link.log"
& cmd.exe /c "$linkCmd > `"$linkLogFile`" 2>&1"
$linkExit = $LASTEXITCODE
$linkLog = Get-Content $linkLogFile -Raw
Write-Host $linkLog
if ($linkExit -ne 0) {
    $errs = ([regex]::Matches($linkLog, "unresolved external symbol (\S+)") |
        ForEach-Object { $_.Groups[1].Value } | Select-Object -Unique) -join ","
    if ($errs.Length -gt 6000) { $errs = $errs.Substring(0, 6000) }
    Write-Host "::error::M2 link errors: $errs"
    throw "gate de link do runtime UWP falhou com codigo $linkExit"
}

$rtImports = & cmd.exe /c "call `"$vcvars`" >nul && dumpbin.exe /nologo /dependents `"$linkTest`""
$rtImportText = ($rtImports | Out-String)
Write-Host "M2: imports do runtime:`n$rtImportText"
if ($rtImportText -match "GDI32|WINMM|DBGHELP|VCRUNTIME|MSVCP|api-ms-win-crt") {
    $dlls = ($rtImportText -split "`n" | ForEach-Object { $_.Trim() } |
        Where-Object { $_ -match "\.dll$" }) -join ", "
    Write-Host "::error::M2 forbidden import in runtime gate DLL: $dlls"
    throw "import proibido no runtime UWP (desktop/CRT dinamico)"
}
Write-Host "::notice::M2 runtime imports OK: $(($rtImportText -split "`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ -match "\.dll$" }) -join ', ')"
Add-Content (Join-Path $artifacts "build-info.txt") "`nRuntime UWP (M2): bibliotecas compiladas e gate de link/imports OK.`n$rtImportText"
Write-Host "M2 OK: runtime UWP compilou e passou no gate de imports"
