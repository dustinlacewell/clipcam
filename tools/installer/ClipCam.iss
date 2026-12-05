[Setup]
AppId={{26C4413D-56B2-4438-904E-E69DA74A911C}
AppName=ClipCam
AppVersion={#ClipCamVersion}
AppPublisherURL=https://clipcam.ldlework.com/
DefaultDirName={localappdata}\Programs\ClipCam
DisableProgramGroupPage=yes
UsePreviousTasks=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
AppMutex=Local\ClipCam.Resident.1
SetupIconFile={#AddBackslash(SourcePath)}..\..\assets\clipcam.ico
UninstallDisplayIcon={app}\ClipCam.exe
OutputBaseFilename=ClipCam-windows-x64-setup
SourceDir={#PackageDir}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "ClipCam.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "README.md"; DestDir: "{app}"
Source: "LICENSE"; DestDir: "{app}"
Source: "Lucide-LICENSE.txt"; DestDir: "{app}"
Source: "FFmpeg-Licenses\*.txt"; DestDir: "{app}\FFmpeg-Licenses"

[Icons]
Name: "{userprograms}\ClipCam"; Filename: "{app}\ClipCam.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ClipCam.exe"

[Tasks]
Name: "startonsignin"; Description: "Start ClipCam when I sign in to Windows"

[Registry]
Root: HKCU; Subkey: "Software\ClipCam"; ValueType: dword; ValueName: "Initialized"; ValueData: "1"; Flags: createvalueifdoesntexist
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "ClipCam"; ValueData: """{app}\ClipCam.exe"""; Tasks: startonsignin
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "ClipCam"; Flags: deletevalue; Tasks: not startonsignin

[Run]
Filename: "{app}\ClipCam.exe"; Description: "Run ClipCam"; Flags: nowait postinstall skipifsilent

[Code]
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

var
  StartupTaskSet: Boolean;

procedure CurPageChanged(CurPageID: Integer);
var
  I: Integer;
  Arg: String;
begin
  if (CurPageID <> wpSelectTasks) or StartupTaskSet then
    Exit;
  StartupTaskSet := True;
  for I := 1 to ParamCount do
  begin
    Arg := Uppercase(ParamStr(I));
    if (Pos('/TASKS=', Arg) = 1) or (Pos('/MERGETASKS=', Arg) = 1) or (Pos('/LOADINF=', Arg) = 1) then
      Exit;
  end;
  if RegValueExists(HKCU, 'Software\ClipCam', 'Initialized') and
     not RegValueExists(HKCU, RunKey, 'ClipCam') then
    WizardSelectTasks('!startonsignin');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  StartupCommand: String;
begin
  if CurUninstallStep = usPostUninstall then
    if RegQueryStringValue(HKCU, RunKey, 'ClipCam', StartupCommand) then
      if CompareText(StartupCommand, '"' + ExpandConstant('{app}\ClipCam.exe') + '"') = 0 then
        RegDeleteValue(HKCU, RunKey, 'ClipCam');
end;
