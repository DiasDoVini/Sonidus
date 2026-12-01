# Installs the Sonidus Remote Script into Ableton Live's User Library.
# Afterwards: restart Live, then Preferences > Link, Tempo & MIDI > Control Surface: "Sonidus".
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$src = Join-Path $root "ableton\Sonidus"

$userLibrary = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "Ableton\User Library"
if (-not (Test-Path $userLibrary)) { throw "User Library não encontrada em $userLibrary" }

$dest = Join-Path $userLibrary "Remote Scripts\Sonidus"
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item -Force (Join-Path $src "*.py") $dest
Remove-Item -Recurse -Force (Join-Path $dest "__pycache__") -ErrorAction SilentlyContinue
Write-Host "Remote Script instalado em $dest"
