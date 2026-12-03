# Builds the Windows installer: a distribution build of the plugin (no path of this machine inside), the files
# staged in installer\stage, then Inno Setup 6 (installer\Sonidus.iss) -> installer\output\Sonidus-<version>-Setup.exe.
#   -SkipBuild   reuse plugin\build-release as it is
#   -StageOnly   stop after staging (no Inno Setup needed)
param([switch]$SkipBuild, [switch]$StageOnly)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$plugin = Join-Path $root "plugin"
$build = Join-Path $plugin "build-release"
$installer = Join-Path $root "installer"
$stage = Join-Path $installer "stage"

$version = (Select-String -Path (Join-Path $plugin "CMakeLists.txt") -Pattern 'project\(Sonidus VERSION ([0-9.]+)').Matches[0].Groups[1].Value
Write-Host "Sonidus $version"

if (-not $SkipBuild) {
    # Same cmake search as build-plugin.ps1: the first one on PATH may lack the Visual Studio generators.
    $generator = "Visual Studio 17 2022"
    $candidates = @()
    $candidates += Get-Command cmake -All -CommandType Application -ErrorAction SilentlyContinue | ForEach-Object Source
    $candidates += Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Kitware.CMake*\*\bin\cmake.exe" -ErrorAction SilentlyContinue | ForEach-Object FullName
    $candidates += "$env:ProgramFiles\CMake\bin\cmake.exe"
    $cmake = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique |
        Where-Object { (& $_ --help 2>$null) -match [regex]::Escape($generator) } | Select-Object -First 1
    if (-not $cmake) { throw "Nenhum cmake com o gerador '$generator' encontrado. Instale com: winget install Kitware.CMake" }

    & $cmake -S $plugin -B $build -G $generator -A x64 -DSONIDUS_DEV_ENGINE=OFF -DSONIDUS_BUILD_TOOLS=OFF
    if ($LASTEXITCODE -ne 0) { throw "cmake configure falhou" }
    & $cmake --build $build --config Release --parallel --target Sonidus_VST3 Sonidus_Standalone
    if ($LASTEXITCODE -ne 0) { throw "build falhou" }
}

$vst3 = Join-Path $build "Sonidus_artefacts\Release\VST3\Sonidus.vst3"
$exe = Join-Path $build "Sonidus_artefacts\Release\Standalone\Sonidus.exe"
foreach ($f in $vst3, $exe) { if (-not (Test-Path $f)) { throw "Não encontrei $f (rode sem -SkipBuild)" } }
# CMake writes paths with forward slashes: a development build would carry ".../engine" of this folder.
if (Select-String -Path $exe -Pattern ($root.Replace('\', '/') + '/engine') -SimpleMatch -Quiet) {
    throw "O binário ainda guarda o caminho ${root}: confira -DSONIDUS_DEV_ENGINE=OFF"
}

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $exe $stage
Copy-Item -Recurse $vst3 $stage

# Engine code and lock file only: the environment is created on the user's machine (scripts\install-engine.ps1).
$engine = Join-Path $stage "engine"
New-Item -ItemType Directory -Force $engine | Out-Null
Copy-Item -Recurse (Join-Path $root "engine\sonidus_engine") $engine
Get-ChildItem $engine -Recurse -Directory -Filter "__pycache__" | Remove-Item -Recurse -Force
foreach ($f in "pyproject.toml", "uv.lock") { Copy-Item (Join-Path $root "engine\$f") $engine }

New-Item -ItemType Directory -Force (Join-Path $stage "scripts"), (Join-Path $stage "ableton\Sonidus") | Out-Null
foreach ($f in "install-engine.ps1", "_appdata-check.ps1", "install-live-script.ps1") {
    Copy-Item (Join-Path $PSScriptRoot $f) (Join-Path $stage "scripts")
}
Copy-Item (Join-Path $root "ableton\Sonidus\*.py") (Join-Path $stage "ableton\Sonidus")
Copy-Item (Join-Path $root "THIRD_PARTY_NOTICES.md") $stage
if (Test-Path (Join-Path $root "LICENSE")) { Copy-Item (Join-Path $root "LICENSE") $stage }
Write-Host "Arquivos prontos em $stage"
if ($StageOnly) { return }

$iscc = @(
    (Get-Command iscc -ErrorAction SilentlyContinue | ForEach-Object Source),
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $iscc) { throw "Inno Setup 6 não encontrado. Instale com: winget install JRSoftware.InnoSetup" }

& $iscc "/DAppVersion=$version" (Join-Path $installer "Sonidus.iss")
if ($LASTEXITCODE -ne 0) { throw "Inno Setup falhou" }
Write-Host "Instalador: $(Join-Path $installer "output\Sonidus-$version-Setup.exe")"
