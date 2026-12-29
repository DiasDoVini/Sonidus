# Downloads the General MIDI SoundFont the Studio's MIDI lanes play with (GeneralUser GS v2.0.3 by
# S. Christian Collins, ~31 MB). Without it the lanes use the plugin's simple built-in synth.
#
# It goes to engine\data\soundfonts (inside the project, so no %APPDATA% virtualization issue, and gitignored).
# The plugin also looks in %APPDATA%\Sonidus\soundfonts, or at "soundFont" in %APPDATA%\Sonidus\settings.json.
#
# License (documentation/LICENSE.txt in the bank's repo): free for any music creation, commercial included,
# and may be used in software projects. The author asks websites not to hotlink his downloads: a public
# installer should ship or host its own copy rather than point users at this URL.
#   -Dest <folder>   download somewhere else
#   -Force           download again even if the file is there
param([string]$Dest = "", [switch]$Force)
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
if (-not $Dest) { $Dest = Join-Path $root "engine\data\soundfonts" }
$commit = "684543d5e5efaef08d02be50dcda8d552478fa60" # pinned: GeneralUser GS v2.0.3
$base = "https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/$commit"
$sha256 = "9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe"

New-Item -ItemType Directory -Force $Dest | Out-Null
$target = Join-Path $Dest "GeneralUser-GS.sf2"
if ((Test-Path $target) -and -not $Force) {
    Write-Host "Already there: $target"
    exit 0
}

$tmp = "$target.part"
Write-Host "Downloading GeneralUser GS v2.0.3 (~31 MB)..."
Invoke-WebRequest -Uri "$base/GeneralUser-GS.sf2" -OutFile $tmp -UseBasicParsing
$hash = (Get-FileHash $tmp -Algorithm SHA256).Hash.ToLowerInvariant()
if ($hash -ne $sha256) {
    Remove-Item $tmp
    throw "Unexpected SHA-256 ($hash); download discarded."
}
Move-Item -Force $tmp $target
Invoke-WebRequest -Uri "$base/documentation/LICENSE.txt" -OutFile (Join-Path $Dest "GeneralUser-GS-LICENSE.txt") -UseBasicParsing
Write-Host "Done: $target"
Write-Host "Reopen the song in the Studio so the MIDI lanes use the bank."
