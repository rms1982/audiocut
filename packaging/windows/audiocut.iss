; Audiocut per-user Windows installer.
; Override StagedFilesDir, OutputDir, or MyAppVersion with ISCC /DName=value.

#ifndef MyAppVersion
  #define MyAppVersion "0.2.1"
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

[Registry]
; Classic per-user verb for files Windows classifies as audio. Windows 11 may
; place it under "Show more options". The app already accepts `open FILE`.
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\audio\shell\Audiocut"; ValueType: string; ValueName: ""; ValueData: "Recortar con Audiocut"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\audio\shell\Audiocut\command"; ValueType: string; ValueName: ""; ValueData: """{app}\audiocut.exe"" open ""%1"""
