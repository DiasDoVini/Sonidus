# Creates the engine's Python environment (Python 3.12 + PyTorch CUDA 12.8 + models' libraries)
# and tells the plugin where the engine lives.
#   -Force   run even from a packaged app's terminal (its AppData writes are not visible to Ableton)
param([switch]$Force)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "_appdata-check.ps1")
Assert-RealAppData -Force:$Force

$root = Split-Path -Parent $PSScriptRoot
$engine = Join-Path $root "engine"

if (-not (Get-Command uv -ErrorAction SilentlyContinue)) {
    Write-Host "Instalando uv..."
    winget install --id astral-sh.uv -e --silent --accept-package-agreements --accept-source-agreements
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [Environment]::GetEnvironmentVariable("Path", "User")
}

# Keep the base interpreter inside the project: the venv's python.exe is only a launcher for it, and the
# engine must not depend on what lives in (possibly virtualized) %APPDATA%\uv.
$env:UV_PYTHON_INSTALL_DIR = Join-Path $engine ".python"

Push-Location $engine
try {
    uv python install 3.12
    uv sync --python-preference only-managed
} finally {
    Pop-Location
}

# The plugin reads engineDir from here, so a VST3 built elsewhere still finds this engine.
$settingsDir = Join-Path $env:APPDATA "Sonidus"
New-Item -ItemType Directory -Force $settingsDir | Out-Null
@{ engineDir = $engine } | ConvertTo-Json | Out-File -Encoding utf8 (Join-Path $settingsDir "settings.json")

Write-Host "Engine pronta em $engine"
