; Audiocut per-user Windows installer.
; Override StagedFilesDir, OutputDir, or MyAppVersion with ISCC /DName=value.

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif
#ifndef StagedFilesDir
  #define StagedFilesDir "stage"
#endif
#ifndef OutputDir
  #define OutputDir "dist"
#endif

[Setup]
AppId=Audiocut-7C4E6A21-5D38-4F0B-9E72-6A4D8C2F19B0
AppName=Audiocut
AppVersion={#MyAppVersion}
AppVerName=Audiocut {#MyAppVersion}
AppPublisher=rms1982
DefaultDirName={localappdata}\Audiocut
DefaultGroupName=Audiocut
AppendDefaultDirName=no
PrivilegesRequired=lowest
CloseApplications=yes
OutputDir="{#OutputDir}"
OutputBaseFilename=audiocut-windows-setup
SetupMutex=AudiocutSetup
UninstallDisplayName=Audiocut
LicenseFile="{#StagedFilesDir}\LICENSE"
WizardStyle=modern
Compression=lzma
SolidCompression=yes
DisableProgramGroupPage=yes

[Files]
; The build script stages audiocut.exe, windeployqt output, updater.ps1,
; LICENSE, NOTICE, ffmpeg.exe, ffprobe.exe, and any required FFmpeg DLLs.
Source: "{#StagedFilesDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\Audiocut"; Filename: "{app}\audiocut.exe"; WorkingDir: "{app}"; IconFilename: "{app}\audiocut.exe"
Name: "{userdesktop}\Audiocut"; Filename: "{app}\audiocut.exe"; WorkingDir: "{app}"; IconFilename: "{app}\audiocut.exe"
