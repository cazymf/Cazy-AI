#ifndef AppVersion
  #error AppVersion must be supplied by the build pipeline
#endif
#define AppName "Cazy AI"
[Setup]
AppId={{7CDB6AD9-CB62-4D43-B301-FD7260A642A1}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Cazy
DefaultDirName={localappdata}\Programs\Cazy AI
DefaultGroupName=Cazy AI
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=CazyAI-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
UninstallDisplayIcon={app}\CazyAI.exe
SetupLogging=yes
[Tasks]
Name: desktopicon; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: checkedonce
[Files]
Source: "..\stage\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{group}\Cazy AI"; Filename: "{app}\CazyAI.exe"
Name: "{autodesktop}\Cazy AI"; Filename: "{app}\CazyAI.exe"; Tasks: desktopicon
[Run]
Filename: "{app}\CazyAI.exe"; Description: "Launch Cazy AI"; Flags: nowait postinstall skipifsilent
