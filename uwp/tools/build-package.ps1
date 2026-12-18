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
$clCmd = "call `"$vcvars`" >nul && cl.exe /nologo /std:c++17 /EHsc /O2 /MT " +
    "/DWIN32_LEAN_AND_MEAN /DNOMINMAX /DUNICODE /D_UNICODE " +
    "/Fo:`"$work\main.obj`" /Fe:`"$exe`" `"$mainCpp`" " +
    "/link /APPCONTAINER /SUBSYSTEM:WINDOWS windowsapp.lib d3d11.lib dxgi.lib"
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

# --- logos do manifesto (gerados; nenhum binario no repo) ---
Add-Type -AssemblyName System.Drawing
function New-Logo([string]$Path, [int]$W, [int]$H) {
    $bmp = New-Object System.Drawing.Bitmap($W, $H)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::FromArgb(11, 61, 30))
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(245, 220, 60),
        [Math]::Max(4, [Math]::Min($W, $H) / 9))
    $m = [Math]::Min($W, $H) / 5
    $cx = $W / 2; $cy = $H / 2; $s = [Math]::Min($W, $H) / 2 - $m
    $g.DrawLine($pen, $cx - $s, $cy - $s, $cx + $s, $cy + $s)
    $g.DrawLine($pen, $cx - $s, $cy + $s, $cx + $s, $cy - $s)
    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose(); $pen.Dispose()
}
$assets = Join-Path $layout "Assets"
New-Logo (Join-Path $assets "StoreLogo.png") 50 50
New-Logo (Join-Path $assets "Square44x44Logo.png") 44 44
New-Logo (Join-Path $assets "Square71x71Logo.png") 71 71
New-Logo (Join-Path $assets "Square150x150Logo.png") 150 150
New-Logo (Join-Path $assets "Square310x310Logo.png") 310 310
New-Logo (Join-Path $assets "Wide310x150Logo.png") 310 150
New-Logo (Join-Path $assets "SplashScreen.png") 620 300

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
