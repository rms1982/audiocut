# Audiocut Windows 11 packaging

These files package the existing Qt6/C++ application as a **per-user** installer.
They do not change the application source.

## Files

- `Build-WindowsInstaller.ps1` — deploys an existing build and runs Inno Setup.
- `audiocut.iss` — per-user Inno Setup definition.
- `updater.ps1` — per-launch update check and verified installer launcher.

## Prerequisites

Use Windows 11 x64, a C++17/MSVC build of Audiocut, a matching Qt6 MSVC kit,
FFmpeg with `ffmpeg.exe` and `ffprobe.exe`, and Inno Setup 6 (`ISCC.exe`).
The app currently reports version `0.1.0`; pass `-AppVersion` when that version
changes, and update the default in `audiocut.iss` if desired.

Build the app first, for example:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH 'C:\Qt\6.8.3\msvc2022_64'
cmake --build build --config Release
powershell -NoProfile -File packaging/windows/Build-WindowsInstaller.ps1 `
  -QtPath 'C:\Qt\6.8.3\msvc2022_64' `
  -FfmpegPath 'C:\Tools\ffmpeg' `
  -AppExePath 'C:\audiocut\build\bin\audiocut.exe' `
  -AppVersion '0.1.0'
```

`QtPath` can be the kit root or its `bin` directory. `FfmpegPath` can contain
the executables directly or in `bin`. The script runs `windeployqt --release`,
copies `updater.ps1`, `LICENSE`, `NOTICE`, FFmpeg executables, and any FFmpeg
DLLs into a fresh staging directory, then invokes `ISCC`. The default output is
`packaging/windows/dist/audiocut-windows-setup.exe`. The script also generates
`packaging/windows/dist/audiocut-windows-setup.exe.sha256` next to the finished
setup using `Get-FileHash`. Use `-StagingDir` for an empty custom staging
directory, `-OutputDir` for another output directory, or `-InnoSetupPath` for a
non-standard ISCC location. The staging directory is printed and is retained for
inspection.

The installer installs under `%LOCALAPPDATA%\Audiocut`, creates Start Menu and
Desktop shortcuts, and closes running app instances. No administrator account is
required.

It also registers the per-user classic verb **Recortar con Audiocut** under
`HKCU\Software\Classes\SystemFileAssociations\audio\shell\Audiocut`. The command
is `audiocut.exe open "%1"`, so the selected file opens directly and paths with
spaces are preserved. The verb applies to file types Windows classifies as audio,
may appear under **Show more options** in Windows 11, and is removed on uninstall.
The Windows CI installs the generated setup, checks the label and command, then
uninstalls it and verifies that the registry key is removed.

## Unsigned development and signing

**An unsigned development installer is not distributable through the updater.**
The updater deliberately rejects an installer without a valid Authenticode
signature. Obtain a code-signing certificate and sign
`audiocut-windows-setup.exe` before publishing a release; sign the other
distributed executables and `updater.ps1` as appropriate for your release
process. For production, also pin the expected publisher or certificate
thumbprint in the updater so a different valid certificate is not accepted.

Do not use `-ExecutionPolicy Bypass` to work around script policy. Use an
approved local policy or sign the script instead.

## Release assets and update flow

Publish the latest release to `rms1982/audiocut` with a version tag such as
`v0.2.0` and exactly these assets:

```text
audiocut-windows-setup.exe
audiocut-windows-setup.exe.sha256
```

The build script generates the `.sha256` file with `Get-FileHash`; upload both
generated files. The checksum file contains one 64-character SHA256 hash,
optionally followed by the executable name.

Each time Audiocut starts, it runs `updater.ps1` with the current app version.
The script can also read that version from `audiocut.exe --version` as a fallback,
and queries GitHub's latest release,
and does nothing when no newer version exists. For a newer version it downloads
the two assets to a temporary directory, verifies SHA256 and Authenticode, and
only then shows a Spanish/English Yes/No prompt (No/Reject is the default).
Accept starts the installer with `/VERYSILENT /NORESTART /SP-1`; Reject does not
start it. An unsigned or corrupt download is never executed.

Errors are logged to `%LOCALAPPDATA%\Audiocut\updater.log` without preventing
normal app use. A named mutex prevents duplicate updater instances. After an
accepted install, the temporary directory is retained because the installer may
still be reading it.
