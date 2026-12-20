; Inno Setup 6. Build: iscc /DAppVersion=0.1.0 installer\windows-music.iss
; Expects the staged plugin tree in ..\release\RelWithDebInfo\windows-music (cmake --install output).
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif

[Setup]
AppId={{6C1B7E5A-3D52-4B0E-9C0B-5A7E2D4F1A90}
AppName=Windows Music Overlay for OBS
AppVersion={#AppVersion}
AppPublisher=MusicHub
DefaultDirName={commonappdata}\obs-studio\plugins\windows-music
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\release
OutputBaseFilename=windows-music-{#AppVersion}-setup
Compression=lzma2
SolidCompression=yes
; Restart Manager notices OBS holding the plugin DLL and offers to close it
CloseApplications=yes
RestartApplications=no
UninstallDisplayName=Windows Music Overlay for OBS

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "..\release\RelWithDebInfo\windows-music\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{userappdata}\obs-studio\plugin_config\windows-music"

[Code]
function InitializeSetup(): Boolean;
begin
  if not RegKeyExists(HKLM, 'SOFTWARE\OBS Studio') and not RegKeyExists(HKLM32, 'SOFTWARE\OBS Studio') then
    Result := MsgBox('OBS Studio was not found. Install the plugin anyway?', mbConfirmation, MB_YESNO) = IDYES
  else
    Result := True;
end;
