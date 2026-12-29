; Sonidus installer (Inno Setup 6). Built by scripts\build-installer.ps1, which stages the files in
; installer\stage and passes the version: ISCC /DAppVersion=0.1.0 installer\Sonidus.iss
;
; What goes where:
;   VST3          {commoncf64}\VST3\Sonidus.vst3 (where every DAW looks; needs admin)
;   Standalone    {app}\Sonidus.exe
;   Engine code   {app}\engine (code + lock file, no Python). scripts\install-engine.ps1 installs it for the user who
;                 runs the setup into %LOCALAPPDATA%\Sonidus\engine: Python 3.12 + PyTorch (~5 GB) come from the
;                 internet then, so the installer stays small (GitHub Releases caps a file at 2 GB).
;   Remote Script Documents\Ableton\User Library\Remote Scripts\Sonidus (scripts\install-live-script.ps1)

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#define Stage "stage"

[Setup]
AppId={{6F1E2A4B-5C3D-4E8F-9A1B-2C3D4E5F6A7B}
AppName=Sonidus
AppVersion={#AppVersion}
AppPublisher=Sonidus
DefaultDirName={autopf}\Sonidus
DefaultGroupName=Sonidus
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=output
OutputBaseFilename=Sonidus-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\Sonidus.exe
#ifexist "stage\LICENSE"
LicenseFile={#Stage}\LICENSE
#endif

; English first = the default (also the fallback when the user's Windows language isn't offered).
[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[CustomMessages]
english.TaskEngine=Download and install the AI engine now (about 5 GB; needs internet)
brazilianportuguese.TaskEngine=Baixar e instalar a engine de IA agora (cerca de 5 GB; precisa de internet)
english.TaskLiveScript=Install the Ableton Live Remote Script
brazilianportuguese.TaskLiveScript=Instalar o Remote Script do Ableton Live
english.TaskDesktopIcon=Desktop shortcut
brazilianportuguese.TaskDesktopIcon=Atalho na área de trabalho
english.IconEngine=Sonidus - install or update the engine
brazilianportuguese.IconEngine=Sonidus - instalar ou atualizar a engine
english.StatusLiveScript=Installing the Live Remote Script...
brazilianportuguese.StatusLiveScript=Instalando o Remote Script do Live...
english.StatusEngine=Installing the AI engine (this can take several minutes)...
brazilianportuguese.StatusEngine=Instalando a engine de IA (pode levar vários minutos)...
english.RunSonidus=Open Sonidus
brazilianportuguese.RunSonidus=Abrir o Sonidus

[Tasks]
Name: "engine"; Description: "{cm:TaskEngine}"
Name: "livescript"; Description: "{cm:TaskLiveScript}"
Name: "desktopicon"; Description: "{cm:TaskDesktopIcon}"; Flags: unchecked

[Files]
Source: "{#Stage}\Sonidus.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Sonidus.vst3\*"; DestDir: "{commoncf64}\VST3\Sonidus.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\engine\*"; DestDir: "{app}\engine"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\scripts\*"; DestDir: "{app}\scripts"; Flags: ignoreversion
Source: "{#Stage}\ableton\Sonidus\*"; DestDir: "{app}\ableton\Sonidus"; Flags: ignoreversion
Source: "{#Stage}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
#ifexist "stage\LICENSE"
Source: "{#Stage}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
#endif

[Icons]
Name: "{autoprograms}\Sonidus"; Filename: "{app}\Sonidus.exe"
Name: "{autodesktop}\Sonidus"; Filename: "{app}\Sonidus.exe"; Tasks: desktopicon
Name: "{autoprograms}\{cm:IconEngine}"; Filename: "powershell.exe"; \
    Parameters: "-NoProfile -ExecutionPolicy Bypass -NoExit -File ""{app}\scripts\install-engine.ps1"""

[Run]
; As the user who started the setup, not the elevated admin: the engine and the Remote Script belong in that user's
; %LOCALAPPDATA% and Documents. The engine's window stays visible so the download progress shows.
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\scripts\install-live-script.ps1"""; \
    Flags: runasoriginaluser runhidden waituntilterminated; Tasks: livescript; StatusMsg: "{cm:StatusLiveScript}"
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\scripts\install-engine.ps1"""; \
    Flags: runasoriginaluser waituntilterminated; Tasks: engine; StatusMsg: "{cm:StatusEngine}"
Filename: "{app}\Sonidus.exe"; Description: "{cm:RunSonidus}"; Flags: postinstall nowait skipifsilent runasoriginaluser

[UninstallDelete]
; The engine's environment (code, Python, packages). Downloaded models and the Library stay in
; %LOCALAPPDATA%\Sonidus and %APPDATA%\Sonidus.
Type: filesandordirs; Name: "{localappdata}\Sonidus\engine"
