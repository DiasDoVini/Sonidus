# Builds the Sonidus VST3 + Standalone (Release) and copies the VST3 to the per-user VST3 folder.
#   -SystemVst3   also copy it to C:\Program Files\Common Files\VST3 (asks for admin)
#   -Force        build even from a packaged app's terminal (the per-user VST3 copy would land in its private AppData)
param([switch]$SystemVst3, [string]$Config = "Release", [switch]$Force)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "_appdata-check.ps1")
Assert-RealAppData -Force:$Force
$root = Split-Path -Parent $PSScriptRoot
$plugin = Join-Path $root "plugin"
$build = Join-Path $plugin "build"

$env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [Environment]::GetEnvironmentVariable("Path", "User")

# The first cmake on PATH may be a MSYS2 build (e.g. devkitPro) without the Visual Studio generators:
# use the first one that has them, trying the one this build folder was configured with first.
$generator = "Visual Studio 17 2022"
$candidates = @()
$cache = Join-Path $build "CMakeCache.txt"
if (Test-Path $cache) {
    $line = Select-String -Path $cache -Pattern '^CMAKE_COMMAND:INTERNAL=(.+)$' | Select-Object -First 1
    if ($line) { $candidates += $line.Matches[0].Groups[1].Value }
}
$candidates += Get-Command cmake -All -CommandType Application -ErrorAction SilentlyContinue | ForEach-Object Source
$candidates += Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Kitware.CMake*\*\bin\cmake.exe" -ErrorAction SilentlyContinue | ForEach-Object FullName
$candidates += "$env:ProgramFiles\CMake\bin\cmake.exe"
$cmake = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique |
    Where-Object { (& $_ --help 2>$null) -match [regex]::Escape($generator) } | Select-Object -First 1
if (-not $cmake) { throw "Nenhum cmake com o gerador '$generator' encontrado. Instale com: winget install Kitware.CMake" }
Write-Host "cmake: $cmake"

& $cmake -S $plugin -B $build -G $generator -A x64
if ($LASTEXITCODE -ne 0) { throw "cmake configure falhou" }
& $cmake --build $build --config $Config --parallel
if ($LASTEXITCODE -ne 0) { throw "build falhou" }

$vst3 = Join-Path $build "Sonidus_artefacts\$Config\VST3\Sonidus.vst3"
$exe = Join-Path $build "Sonidus_artefacts\$Config\Standalone\Sonidus.exe"
Write-Host ""
Write-Host "VST3:       $vst3"
Write-Host "Standalone: $exe"
Write-Host "Copiado para: $env:LOCALAPPDATA\Programs\Common\VST3\Sonidus.vst3"

if ($SystemVst3) {
    $dest = "C:\Program Files\Common Files\VST3"
    Start-Process powershell -Verb RunAs -Wait -ArgumentList "-NoProfile", "-Command",
        "New-Item -ItemType Directory -Force '$dest' | Out-Null; Copy-Item -Recurse -Force '$vst3' '$dest'"
    Write-Host "Copiado para: $dest\Sonidus.vst3"
}
