# Dot-sourced by the setup/build scripts.
# Processes started by a packaged (MSIX) app — e.g. the terminal inside the Claude desktop app — can see a private
# copy of %APPDATA% / %LOCALAPPDATA% (it lives in %LOCALAPPDATA%\Packages\<app>\LocalCache). Anything written there
# is invisible to Ableton and the plugin. That redirection doesn't always come with a package identity, so probe it:
# write a marker and see where it lands.
function Assert-RealAppData([switch]$Force) {
    $marker = "sonidus-appdata-probe-" + [guid]::NewGuid().ToString("N")
    $probe = Join-Path $env:LOCALAPPDATA $marker
    New-Item -ItemType File -Path $probe | Out-Null
    try {
        $redirected = Get-ChildItem (Join-Path $env:LOCALAPPDATA "Packages") -Directory -ErrorAction SilentlyContinue |
            Where-Object { Test-Path (Join-Path $_.FullName "LocalCache\Local\$marker") } |
            Select-Object -First 1
    } finally {
        Remove-Item $probe -Force -ErrorAction SilentlyContinue
    }
    if (-not $redirected) { return }

    $msg = "Este terminal roda dentro do app empacotado '$($redirected.Name)': o que ele grava em AppData fica " +
           "numa copia privada que o Ableton nao ve. Rode este script num PowerShell/Windows Terminal normal."
    if ($Force) { Write-Warning $msg } else { throw $msg }
}
