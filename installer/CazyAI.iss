#ifndef AppVersion
  #error AppVersion must be supplied by the build pipeline
#endif
#ifndef AppName
  #define AppName "Cazy AI"
#endif
#ifndef AppSetupId
  #define AppSetupId "{{7CDB6AD9-CB62-4D43-B301-FD7260A642A1}"
#endif
#define FFmpegPackage "ffmpeg-n8.1.3-1018-g945159fc5b-win64-lgpl-shared-8.1"
#define FFmpegTag "autobuild-2026-11-30-12-45"
#define FFmpegSha256 "ee25bbe9f737686b2184ff119cada3f3db3371e73d9a5839c63feaee84537d4e"
#define FFmpegUrl "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/" + FFmpegTag + "/" + FFmpegPackage + ".zip"
[Setup]
AppId={#AppSetupId}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Cazy
DefaultDirName={localappdata}\Programs\Cazy AI
UsePreviousAppDir=yes
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=CazyAI-Setup
Compression=lzma2
SolidCompression=yes
ArchiveExtraction=full
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
UninstallDisplayIcon={app}\CazyAI.exe
SetupLogging=yes
[Tasks]
Name: desktopicon; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: checkedonce
[Files]
#ifdef BundleMedia
Source: "..\stage\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#else
Source: "..\stage\*"; DestDir: "{app}"; Excludes: "\tools\ffmpeg\*"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{tmp}\upstream-media\{#FFmpegPackage}\bin\*.dll"; DestDir: "{app}\tools\ffmpeg"; Flags: external ignoreversion; Check: InstallPreparedMedia
Source: "{tmp}\upstream-media\{#FFmpegPackage}\bin\ffmpeg.exe"; DestDir: "{app}\tools\ffmpeg"; Flags: external ignoreversion; Check: InstallPreparedMedia
Source: "{tmp}\upstream-media\{#FFmpegPackage}\bin\ffprobe.exe"; DestDir: "{app}\tools\ffmpeg"; Flags: external ignoreversion; Check: InstallPreparedMedia
Source: "{tmp}\upstream-media\{#FFmpegPackage}\LICENSE.txt"; DestDir: "{app}\tools\ffmpeg"; Flags: external ignoreversion; Check: InstallPreparedMedia
#endif
[Icons]
Name: "{group}\Cazy AI"; Filename: "{app}\CazyAI.exe"
Name: "{autodesktop}\Cazy AI"; Filename: "{app}\CazyAI.exe"; Tasks: desktopicon
[Run]
Filename: "{app}\CazyAI.exe"; Description: "Launch Cazy AI"; Flags: nowait postinstall skipifsilent

#ifndef BundleMedia
[Code]
var
  MediaStaged: Boolean;
  MediaDownload: TDownloadWizardPage;

procedure InitializeWizard;
begin
  MediaDownload := CreateDownloadPage('Preparing media tools',
    'Downloading the verified FFmpeg tools for timeline preview and export.', nil);
  MediaDownload.ShowBaseNameInsteadOfUrl := True;
end;

function FileMatches(const Folder, Name, Digest: String): Boolean;
var
  FileName: String;
begin
  FileName := AddBackslash(Folder) + Name;
  Result := False;
  if FileExists(FileName) then
    try
      Result := CompareText(GetSHA256OfFile(FileName), Digest) = 0;
    except
      Log('Could not verify ' + FileName + ': ' + GetExceptionMessage);
    end;
end;

function InstalledMediaMatches: Boolean;
var
  Folder: String;
begin
  Folder := ExpandConstant('{app}\tools\ffmpeg');
  { These hashes are from the pinned, SHA-256-verified upstream archive. }
  Result :=
    FileMatches(Folder, 'ffmpeg.exe', 'fba2d2584579a961c879d58491d572fc805ceb60c67c959c4c0d8405d1a65cb9') and
    FileMatches(Folder, 'ffprobe.exe', '1fe13b4565ae136e4f37bc9d6e1f9bf1ffd8986655e95e6b7ae50283f36d9342') and
    FileMatches(Folder, 'avcodec-62.dll', '20c9273f71fd94bb9b55b6f57493101c1bf211a02a4b987e77e4707d9eef0da0') and
    FileMatches(Folder, 'avdevice-62.dll', '8cf5d055fd305a9a201246463c7659a3619813b0faa2619d5e536a4cef1e3051') and
    FileMatches(Folder, 'avfilter-11.dll', 'a9af0928a3b91d8d53f1ec230e3772bc2ba76a742da70af6d5ea2df974c99339') and
    FileMatches(Folder, 'avformat-62.dll', 'b8cd8fb5ed6cd12825b1c4bd2b5f62f04120a8214ee6a969b861f0f40cd56c04') and
    FileMatches(Folder, 'avutil-60.dll', '0b1870622b21d574c1a3a47e4d3f8cd60a01f699c2eefb8ed6a1798e641e107d') and
    FileMatches(Folder, 'swresample-6.dll', 'a2678653b0111da64b1514a995265ce0f7b055c7b71aade6d293d1c8fd38fa16') and
    FileMatches(Folder, 'swscale-9.dll', '97587940fa9003e2b245b8b5fea040c57c0dd1561cfa05b0cd0e93b29a4aad28') and
    FileMatches(Folder, 'LICENSE.txt', 'da7eabb7bafdf7d3ae5e9f223aa5bdc1eece45ac569dc21b3b037520b4464768');
end;

function InstallPreparedMedia: Boolean;
begin
  Result := MediaStaged;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Archive, Destination: String;
begin
  Result := '';
  MediaStaged := False;
  if InstalledMediaMatches then
  begin
    Log('Reusing verified FFmpeg tools in the existing installation.');
    Exit;
  end;

  Archive := ExpandConstant('{tmp}\{#FFmpegPackage}.zip');
  Destination := ExpandConstant('{tmp}\upstream-media');
  try
    MediaDownload.Clear;
    MediaDownload.Add('{#FFmpegUrl}', '{#FFmpegPackage}.zip', '{#FFmpegSha256}');
    MediaDownload.Show;
    try
      MediaDownload.Download;
      ForceDirectories(Destination);
      ExtractArchive(Archive, Destination, '', True, nil);
    finally
      MediaDownload.Hide;
    end;
    MediaStaged := True;
  except
    Result := 'The FFmpeg media tools could not be prepared. ' + GetExceptionMessage;
  end;
end;

#endif
