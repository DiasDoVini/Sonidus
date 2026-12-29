# Installs the engine for this user in a fixed place, %LOCALAPPDATA%\Sonidus\engine, apart from the source folder:
# copies the engine code there, creates its Python environment there (Python 3.12 + PyTorch CUDA 12.8, ~5 GB) and
# points the plugin at it. Run it again to update. The Windows installer runs this same script.
# (While developing, scripts\setup-engine.ps1 uses the engine in the source folder instead.)
#   -Dest <folder>     install somewhere else
#   -Source <folder>   the engine to install (default: the engine folder next to this script's folder)
#   -Force             run even from a packaged app's terminal (its AppData writes are not visible to Ableton)
param([string]$Dest = "", [string]$Source = "", [switch]$Force)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "_appdata-check.ps1")
Assert-RealAppData -Force:$Force

$root = Split-Path -Parent $PSScriptRoot
if (-not $Source) { $Source = Join-Path $root "engine" }
if (-not $Dest) { $Dest = Join-Path $env:LOCALAPPDATA "Sonidus\engine" }
if (-not (Test-Path (Join-Path $Source "sonidus_engine"))) { throw "Engine not found in $Source" }

if (-not (Get-Command uv -ErrorAction SilentlyContinue)) {
    Write-Host "Installing uv..."
    winget install --id astral-sh.uv -e --silent --accept-package-agreements --accept-source-agreements
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [Environment]::GetEnvironmentVariable("Path", "User")
}

# The code: replaced as a whole, so a module removed in an update doesn't linger. The environment (.venv, .python)
# stays and uv only changes what the lock file changed.
New-Item -ItemType Directory -Force $Dest | Out-Null
$code = Join-Path $Dest "sonidus_engine"
if (Test-Path $code) { Remove-Item -Recurse -Force $code }
Copy-Item -Recurse (Join-Path $Source "sonidus_engine") $code
Get-ChildItem $code -Recurse -Directory -Filter "__pycache__" | Remove-Item -Recurse -Force
foreach ($f in "pyproject.toml", "uv.lock") { Copy-Item -Force (Join-Path $Source $f) (Join-Path $Dest $f) }

# The General MIDI bank, if this source folder has it (scripts\get-soundfont.ps1).
$bank = Join-Path $Source "data\soundfonts"
if (Test-Path $bank) {
    New-Item -ItemType Directory -Force (Join-Path $Dest "data") | Out-Null
    Copy-Item -Recurse -Force $bank (Join-Path $Dest "data")
}

# The interpreter lives inside the install too: the venv's python.exe is only a launcher for it.
$env:UV_PYTHON_INSTALL_DIR = Join-Path $Dest ".python"
Push-Location $Dest
try {
    uv python install 3.12
    if ($LASTEXITCODE -ne 0) { throw "uv python install failed" }
    uv sync --frozen --no-dev --python-preference only-managed
    if ($LASTEXITCODE -ne 0) { throw "uv sync failed" }
} finally {
    Pop-Location
}

$python = Join-Path $Dest ".venv\Scripts\python.exe"
& $python -E -c "import sonidus_engine.server"
if ($LASTEXITCODE -ne 0) { throw "The installed engine does not start: $python -E -c 'import sonidus_engine.server'" }

# Point the plugin here; other settings (e.g. "soundFont") are kept.
$settingsDir = Join-Path $env:APPDATA "Sonidus"
$settingsFile = Join-Path $settingsDir "settings.json"
New-Item -ItemType Directory -Force $settingsDir | Out-Null
$settings = if (Test-Path $settingsFile) { Get-Content -Raw $settingsFile | ConvertFrom-Json } else { [pscustomobject]@{} }
$settings | Add-Member -Force -NotePropertyName engineDir -NotePropertyValue $Dest
$settings | ConvertTo-Json | Out-File -Encoding utf8 $settingsFile

Write-Host "Engine installed in $Dest"
