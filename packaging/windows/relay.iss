; Windows installer. Installs for the current user, no administrator needed.
#define Dolphin Trim(FileRead(FileOpen(SourcePath + "..\..\DOLPHIN_TAG")))

[Setup]
AppId={{6F2B7C1E-9A54-4D0B-9E0C-7C3F2B1D5A88}
AppName=Dolphin-Relay
AppVersion={#Version}
AppVerName=Dolphin-Relay {#Version} (for Dolphin {#Dolphin})
VersionInfoVersion={#Version}.0
VersionInfoProductName=Dolphin-Relay
VersionInfoProductVersion={#Version}
DefaultDirName={autopf}\Dolphin-Relay
DefaultGroupName=Dolphin-Relay
UsePreviousAppDir=yes
UsePreviousGroup=yes
UsePreviousTasks=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile=..\..\LICENSE
OutputBaseFilename=Dolphin-Relay-{#Version}-dolphin-{#Dolphin}-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=force
RestartApplications=yes

[Tasks]
Name: "desktopicon"; Description: "Desktop icon"
Name: "autostart"; Description: "Start Dolphin-Relay when Windows starts"; Flags: unchecked

[InstallDelete]
; Remove obsolete files from previous installations while keeping user data in %USERPROFILE%\Dolphin-Relay
Type: filesandordirs; Name: "{app}\Sys"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion overwritereadonly

[Icons]
Name: "{group}\Dolphin-Relay"; Filename: "{app}\Dolphin-Relay.exe"
Name: "{autodesktop}\Dolphin-Relay"; Filename: "{app}\Dolphin-Relay.exe"; Tasks: desktopicon
Name: "{userstartup}\Dolphin-Relay"; Filename: "{app}\Dolphin-Relay.exe"; Tasks: autostart

[Run]
Filename: "{app}\Dolphin-Relay.exe"; Description: "Start Dolphin-Relay now"; Flags: postinstall nowait skipifsilent

[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  // Ensure any running Dolphin-Relay instance is closed cleanly before replacing binaries.
  Exec('taskkill.exe', '/F /IM Dolphin-Relay.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Result := '';
end;
