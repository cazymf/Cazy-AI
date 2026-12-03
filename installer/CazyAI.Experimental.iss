#ifndef AppVersion
  #error AppVersion must be supplied by the build pipeline
#endif

#define AppName "Cazy AI Experimental"
[Setup]
AppId=CazyAI.Experimental.2026
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Cazy
DefaultDirName=G:\CazyAI\Experimental
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=CazyAI-Experimental-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=no
RestartApplications=no
UninstallDisplayIcon={app}\CazyAI.exe
SetupLogging=yes

[Files]
Source: "..\stage\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\CazyAI.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\CazyAI.exe"; WorkingDir: "{app}"

[Run]
Filename: "{app}\CazyAI.exe"; Description: "Launch Cazy AI Experimental"; Flags: nowait postinstall skipifsilent

[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Target: String;
begin
  Result := '';
  Target := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if CompareText(Target, 'G:\CazyAI\Experimental') <> 0 then
    Result := 'Install this personal testing build in G:\CazyAI\Experimental to keep it separate from the registered stable app.';
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
begin
  if CurStep = ssPostInstall then
    if not Exec(ExpandConstant('{app}\CazyAI.exe'),
      '--configure-storage "G:/CazyAI" "F:/CazyAI_Storage"', ExpandConstant('{app}'),
      SW_HIDE, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then
      SuppressibleMsgBox('Open Settings > Storage and Resources to configure the two drives.',
        mbInformation, MB_OK, IDOK);
end;
