param(
    [switch]$Test,
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

# Blood's ui package asks clang for -std=c23. Local LLVM 17 only knows -std=c2x,
# so build a tiny launcher that rewrites that flag and use it via BLOOD_CC.
$wrapperSrc = Join-Path $root 'tools\blood-cc.c'
$wrapperExe = Join-Path $root 'tools\blood-cc.exe'
$clang = Get-Command clang.exe -ErrorAction SilentlyContinue
if (-not $clang) {
    throw 'clang.exe not found. Install LLVM and add it to PATH.'
}
if (-not (Test-Path $wrapperExe) -or (Get-Item $wrapperSrc).LastWriteTimeUtc -gt (Get-Item $wrapperExe).LastWriteTimeUtc) {
    & $clang.Source $wrapperSrc -o $wrapperExe
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the Clang compatibility wrapper.' }
}
$env:BLOOD_CC = $wrapperExe

# Build the post-link resource tool that embeds assets\app.ico into the exe.
$embedSrc = Join-Path $root 'tools\embed_icon.c'
$embedExe = Join-Path $root 'tools\embed_icon.exe'
$iconPath = Join-Path $root 'assets\app.ico'
if (-not (Test-Path $iconPath)) {
    throw 'assets\app.ico not found.'
}
if (-not (Test-Path $embedExe) -or (Get-Item $embedSrc).LastWriteTimeUtc -gt (Get-Item $embedExe).LastWriteTimeUtc) {
    & $clang.Source $embedSrc -o $embedExe
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the icon embedding tool.' }
}

function Invoke-Blood {
    param([string[]]$BloodArgs)
    & blood @BloodArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if ($Check) {
    Invoke-Blood @('check')
    Invoke-Blood @('lint')
}
if ($Test) {
    Invoke-Blood @('test')
}

Invoke-Blood @('build')
$out = Join-Path $root 'countdown_timer.exe'
$final = Join-Path $root 'countdown-timer.exe'
if (-not (Test-Path $out)) {
    throw 'blood build succeeded but countdown_timer.exe was not found.'
}
& $embedExe $out $iconPath
if ($LASTEXITCODE -ne 0) { throw 'Failed to embed the application icon.' }
Copy-Item -Force $out $final
Write-Host "Built: $final"
