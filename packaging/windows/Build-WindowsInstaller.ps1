<#
.SYNOPSIS
    Deploys an existing Audiocut Windows build and creates its Inno Setup installer.

.EXAMPLE
    powershell -File .\Build-WindowsInstaller.ps1 `
        -QtPath 'C:\Qt\6.8.3\msvc2022_64' `
        -FfmpegPath 'C:\Tools\ffmpeg' `
        -AppExePath 'C:\audiocut\build\bin\audiocut.exe'
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$QtPath,
    [Parameter(Mandatory = $true)][string]$FfmpegPath,
    # Empty selects the project root two levels above this script. These path
    # defaults are resolved in the body because $PSScriptRoot is not populated
    # yet while parameters bind (powershell.exe -File), only once it runs.
    [string]$ProjectRoot = '',
    [string]$BuildDir = '',
    [string]$AppExePath = '',
    [string]$AppVersion = '0.1.0',
    # Empty selects a new temporary directory; an explicit directory must be empty.
    [string]$StagingDir = '',
    [string]$OutputDir = '',
    [string]$InnoSetupPath = ''
)

$ErrorActionPreference = 'Stop'

function Resolve-ExistingFile {
    param(
        [string]$Path,
        [string]$Description
    )
    if ([string]::IsNullOrWhiteSpace($Path) -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "$Description was not found: $Path"
    }
    return (Resolve-Path -LiteralPath $Path).Path
}

function Resolve-ExistingDirectory {
    param(
        [string]$Path,
        [string]$Description
    )
    if ([string]::IsNullOrWhiteSpace($Path) -or -not (Test-Path -LiteralPath $Path -PathType Container)) {
        throw "$Description was not found: $Path"
    }
    return (Resolve-Path -LiteralPath $Path).Path
}

try {
    # Resolve the path defaults here, where $PSScriptRoot is populated.
    if ([string]::IsNullOrWhiteSpace($ProjectRoot)) {
        $ProjectRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    }
    if ([string]::IsNullOrWhiteSpace($BuildDir)) {
        $BuildDir = Join-Path $ProjectRoot 'build'
    }
    if ([string]::IsNullOrWhiteSpace($OutputDir)) {
        $OutputDir = Join-Path $PSScriptRoot 'dist'
    }

    if ($AppVersion -notmatch '^\d+(?:\.\d+){1,3}$') {
        throw 'AppVersion must contain one to four numeric components, for example 0.1.0.'
    }

    $projectRoot = Resolve-ExistingDirectory -Path $ProjectRoot -Description 'Project root'
    $qtRoot = Resolve-ExistingDirectory -Path $QtPath -Description 'Qt directory'
    $ffmpegRoot = Resolve-ExistingDirectory -Path $FfmpegPath -Description 'FFmpeg directory'

    if ([string]::IsNullOrWhiteSpace($AppExePath)) {
        $buildDir = Resolve-ExistingDirectory -Path $BuildDir -Description 'Build directory'
        $candidates = @(
            (Join-Path $buildDir 'bin\Release\audiocut.exe'),
            (Join-Path $buildDir 'bin\audiocut.exe'),
            (Join-Path $buildDir 'Release\audiocut.exe'),
            (Join-Path $buildDir 'audiocut.exe'),
            (Join-Path $buildDir 'RelWithDebInfo\audiocut.exe'),
            (Join-Path $buildDir 'Debug\audiocut.exe')
        )
        $AppExePath = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
        if ([string]::IsNullOrWhiteSpace($AppExePath)) {
            throw "Could not find audiocut.exe under $buildDir; pass -AppExePath explicitly."
        }
    }
    $appExe = Resolve-ExistingFile -Path $AppExePath -Description 'Audiocut executable'
    if ((Split-Path -Leaf $appExe) -ne 'audiocut.exe') {
        throw 'The application executable must be named audiocut.exe.'
    }

    # QtPath may be the Qt kit root or its bin directory.
    $qtBin = $null
    foreach ($candidate in @($qtRoot, (Join-Path $qtRoot 'bin'))) {
        if (Test-Path -LiteralPath (Join-Path $candidate 'windeployqt.exe') -PathType Leaf) {
            $qtBin = $candidate
            break
        }
    }
    if ($null -eq $qtBin) {
        throw "windeployqt.exe was not found under $qtRoot or $qtRoot\bin."
    }
    $windeployqt = Join-Path $qtBin 'windeployqt.exe'
    $qtInstallRoot = $qtRoot
    if ((Split-Path -Leaf $qtBin) -eq 'bin') {
        $qtInstallRoot = Split-Path -Parent $qtBin
    }
    $qmlDir = Join-Path $qtInstallRoot 'qml'

    # FFmpegPath may contain ffmpeg.exe/ffprobe.exe directly or in bin\.
    $ffmpegBin = $null
    foreach ($candidate in @($ffmpegRoot, (Join-Path $ffmpegRoot 'bin'))) {
        if ((Test-Path -LiteralPath (Join-Path $candidate 'ffmpeg.exe') -PathType Leaf) -and
            (Test-Path -LiteralPath (Join-Path $candidate 'ffprobe.exe') -PathType Leaf)) {
            $ffmpegBin = $candidate
            break
        }
    }
    if ($null -eq $ffmpegBin) {
        throw "Both ffmpeg.exe and ffprobe.exe were not found under $ffmpegRoot or $ffmpegRoot\bin."
    }

    if ([string]::IsNullOrWhiteSpace($StagingDir)) {
        $StagingDir = Join-Path ([System.IO.Path]::GetTempPath()) ("audiocut-stage-{0}" -f [guid]::NewGuid().ToString('N'))
    } else {
        $StagingDir = [System.IO.Path]::GetFullPath($StagingDir)
        if (Test-Path -LiteralPath $StagingDir -PathType Leaf) {
            throw "Staging path is a file, not a directory: $StagingDir"
        }
        if (Test-Path -LiteralPath $StagingDir -PathType Container) {
            $existingItems = @(Get-ChildItem -LiteralPath $StagingDir -Force)
            if ($existingItems.Count -ne 0) {
                throw "Staging directory must be empty to avoid packaging stale files: $StagingDir"
            }
        }
    }
    [void][System.IO.Directory]::CreateDirectory($StagingDir)
    $stagingFull = (Resolve-Path -LiteralPath $StagingDir).Path

    $outputFull = [System.IO.Path]::GetFullPath($OutputDir)
    if ($outputFull -eq $stagingFull) {
        throw 'OutputDir and StagingDir must be different directories.'
    }
    [void][System.IO.Directory]::CreateDirectory($outputFull)
    $outputFull = (Resolve-Path -LiteralPath $outputFull).Path

    # Start with a clean copy of the built executable. windeployqt then deploys
    # Qt libraries, plugins, and (when present) QML modules beside that copy.
    $stagedExe = Join-Path $stagingFull 'audiocut.exe'
    $appExeDirectory = Split-Path -Parent $appExe
    Copy-Item -LiteralPath $appExe -Destination $stagedExe -Force
    $oldPath = $env:PATH
    try {
        $env:PATH = "$qtBin;$appExeDirectory;$env:PATH"
        $deployArgs = @('--release', '--dir', $stagingFull)
        if (Test-Path -LiteralPath $qmlDir -PathType Container) {
            $deployArgs += @('--qmldir', $qmlDir)
        }
        $deployArgs += $stagedExe
        & $windeployqt @deployArgs
        if ($LASTEXITCODE -ne 0) {
            throw "windeployqt failed with exit code $LASTEXITCODE."
        }
    } finally {
        $env:PATH = $oldPath
    }

    $requiredFiles = @(
        (Join-Path $PSScriptRoot 'updater.ps1'),
        (Join-Path $projectRoot 'LICENSE'),
        (Join-Path $projectRoot 'NOTICE')
    )
    foreach ($file in $requiredFiles) {
        $source = Resolve-ExistingFile -Path $file -Description 'Required packaging file'
        Copy-Item -LiteralPath $source -Destination $stagingFull -Force
    }

    Copy-Item -LiteralPath (Join-Path $ffmpegBin 'ffmpeg.exe') -Destination $stagingFull -Force
    Copy-Item -LiteralPath (Join-Path $ffmpegBin 'ffprobe.exe') -Destination $stagingFull -Force
    # Shared FFmpeg builds need their codec DLLs beside the executables.
    foreach ($dll in @(Get-ChildItem -LiteralPath $ffmpegBin -Filter '*.dll' -File)) {
        Copy-Item -LiteralPath $dll.FullName -Destination $stagingFull -Force
    }

    if ([string]::IsNullOrWhiteSpace($InnoSetupPath)) {
        $isccCandidates = @()
        if (-not [string]::IsNullOrWhiteSpace(${env:ProgramFiles(x86)})) {
            $isccCandidates += Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'
        }
        if (-not [string]::IsNullOrWhiteSpace($env:ProgramFiles)) {
            $isccCandidates += Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'
        }
        if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
            $isccCandidates += Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'
        }
        $isccCommand = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        if ($null -ne $isccCommand) {
            $isccCandidates += $isccCommand.Source
        }
        $InnoSetupPath = $isccCandidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    }
    $iscc = Resolve-ExistingFile -Path $InnoSetupPath -Description 'ISCC.exe (Inno Setup)'
    $issPath = Resolve-ExistingFile -Path (Join-Path $PSScriptRoot 'audiocut.iss') -Description 'Inno Setup script'

    $isccArgs = @(
        "/DStagedFilesDir=$stagingFull",
        "/DOutputDir=$outputFull",
        "/DMyAppVersion=$AppVersion",
        $issPath
    )
    & $iscc @isccArgs
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC failed with exit code $LASTEXITCODE."
    }

    $setupPath = Join-Path $outputFull 'audiocut-windows-setup.exe'
    if (-not (Test-Path -LiteralPath $setupPath -PathType Leaf)) {
        throw "ISCC completed but did not create $setupPath."
    }
    $checksumPath = Join-Path $outputFull 'audiocut-windows-setup.exe.sha256'
    $setupHash = (Get-FileHash -LiteralPath $setupPath -Algorithm SHA256).Hash
    $setupHash | Set-Content -LiteralPath $checksumPath -Encoding ascii
    Write-Host "Staging directory: $stagingFull"
    Write-Host "Installer created: $setupPath"
    Write-Host "Checksum created: $checksumPath"
} catch {
    Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
