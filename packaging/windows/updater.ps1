<#
.SYNOPSIS
    Checks for and installs Audiocut updates without blocking the application.

.DESCRIPTION
    The release must contain exactly one audiocut-windows-setup.exe asset and
    one audiocut-windows-setup.exe.sha256 asset. The downloaded installer is
    never run unless its SHA256 and Authenticode signature both verify.
#>
[CmdletBinding()]
param(
    # The current app version is passed by audiocut.exe at startup.
    [string]$CurrentVersion = '',
    [string]$LogFile = ''
)

$ErrorActionPreference = 'Stop'

$localAppData = $env:LOCALAPPDATA
if ([string]::IsNullOrWhiteSpace($localAppData)) {
    $localAppData = $env:USERPROFILE
    if ([string]::IsNullOrWhiteSpace($localAppData)) {
        $localAppData = [System.IO.Path]::GetTempPath()
    } else {
        $localAppData = Join-Path $localAppData 'AppData\Local'
    }
}
if ([string]::IsNullOrWhiteSpace($LogFile)) {
    $LogFile = Join-Path $localAppData 'Audiocut\updater.log'
}

function Write-UpdaterLog {
    param([Parameter(Mandatory = $true)][string]$Message)

    $line = '{0} {1}' -f (Get-Date -Format 'o'), $Message
    try {
        $parent = Split-Path -Parent $LogFile
        if (-not [string]::IsNullOrWhiteSpace($parent)) {
            [void][System.IO.Directory]::CreateDirectory($parent)
        }
        Add-Content -LiteralPath $LogFile -Value $line -Encoding UTF8 -ErrorAction Stop
    } catch {
        # A read-only profile or a full disk must not stop Audiocut.
    }
    Write-Verbose $line
}

function ConvertTo-AudiocutVersion {
    param([string]$Value)

    if ([string]::IsNullOrWhiteSpace($Value)) {
        return $null
    }
    $match = [regex]::Match($Value.Trim(), '(?i)^v?(\d+(?:\.\d+){1,3})(?:[-+].*)?$')
    if (-not $match.Success) {
        return $null
    }

    $parts = @($match.Groups[1].Value.Split('.'))
    while ($parts.Count -lt 3) {
        $parts += '0'
    }
    try {
        return [version]::Parse($parts -join '.')
    } catch {
        return $null
    }
}

function Get-InstalledAudiocutVersion {
    param(
        [string]$ExplicitVersion,
        [string]$LocalAppDataPath
    )

    if (-not [string]::IsNullOrWhiteSpace($ExplicitVersion)) {
        return (ConvertTo-AudiocutVersion $ExplicitVersion)
    }

    $candidates = @(
        (Join-Path $PSScriptRoot 'audiocut.exe'),
        (Join-Path $LocalAppDataPath 'Audiocut\audiocut.exe')
    )
    foreach ($candidate in ($candidates | Select-Object -Unique)) {
        if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            continue
        }
        try {
            $output = (& $candidate --version 2>&1 | Out-String)
            $match = [regex]::Match($output, '(?i)\baudiocut\s+v?(\d+(?:\.\d+){1,3})\b')
            if ($match.Success) {
                return (ConvertTo-AudiocutVersion $match.Groups[1].Value)
            }

            # File version is a fallback for builds that do not print --version.
            $productVersion = (Get-Item -LiteralPath $candidate).VersionInfo.ProductVersion
            $fallbackVersion = ConvertTo-AudiocutVersion $productVersion
            if ($null -ne $fallbackVersion) {
                return $fallbackVersion
            }
        } catch {
            Write-UpdaterLog ("Could not read the installed version from {0}: {1}" -f $candidate, $_.Exception.Message)
        }
    }
    return $null
}

function Invoke-AudiocutUpdate {
    $mutex = $null
    $mutexAcquired = $false
    $tempDir = $null
    $installerStarted = $false

    try {
        # Local means per Windows session; the startup shortcut normally uses
        # one session, and this also prevents overlapping manual invocations.
        $mutex = [System.Threading.Mutex]::new($false, 'Local\AudiocutUpdater')
        $mutexAcquired = $mutex.WaitOne(0)
        if (-not $mutexAcquired) {
            Write-UpdaterLog 'Another Audiocut updater instance is already running.'
            return
        }

        Write-UpdaterLog 'Checking the latest Audiocut GitHub release.'
        $headers = @{
            Accept               = 'application/vnd.github+json'
            'User-Agent'         = 'Audiocut-Updater'
            'X-GitHub-Api-Version' = '2022-11-28'
        }
        $release = Invoke-RestMethod `
            -Uri 'https://api.github.com/repos/rms1982/audiocut/releases/latest' `
            -Method Get `
            -Headers $headers `
            -UseBasicParsing `
            -TimeoutSec 30

        if ($null -eq $release -or [string]::IsNullOrWhiteSpace([string]$release.tag_name)) {
            throw 'The latest release response did not contain a tag_name.'
        }
        $latestVersion = ConvertTo-AudiocutVersion ([string]$release.tag_name)
        if ($null -eq $latestVersion) {
            throw ("Could not parse release tag '{0}'." -f $release.tag_name)
        }

        $installedVersion = Get-InstalledAudiocutVersion -ExplicitVersion $CurrentVersion -LocalAppDataPath $localAppData
        if ($null -eq $installedVersion) {
            Write-UpdaterLog 'The installed Audiocut version is unknown; no update prompt was shown.'
            return
        }
        if ($latestVersion -le $installedVersion) {
            Write-UpdaterLog ("No update is available (installed {0}, latest {1})." -f $installedVersion, $latestVersion)
            return
        }

        $setupAssets = @($release.assets | Where-Object { $_.name -eq 'audiocut-windows-setup.exe' })
        $checksumAssets = @($release.assets | Where-Object { $_.name -eq 'audiocut-windows-setup.exe.sha256' })
        if ($setupAssets.Count -ne 1 -or $checksumAssets.Count -ne 1) {
            throw 'The release must contain exactly one setup executable and one matching .sha256 asset.'
        }

        $tempDir = Join-Path ([System.IO.Path]::GetTempPath()) ("AudiocutUpdater-{0}" -f [guid]::NewGuid().ToString('N'))
        [void][System.IO.Directory]::CreateDirectory($tempDir)
        $setupPath = Join-Path $tempDir 'audiocut-windows-setup.exe'
        $checksumPath = Join-Path $tempDir 'audiocut-windows-setup.exe.sha256'
        $downloadHeaders = @{ 'User-Agent' = 'Audiocut-Updater' }

        Invoke-WebRequest `
            -Uri ([string]$setupAssets[0].browser_download_url) `
            -OutFile $setupPath `
            -Headers $downloadHeaders `
            -UseBasicParsing `
            -TimeoutSec 120
        Invoke-WebRequest `
            -Uri ([string]$checksumAssets[0].browser_download_url) `
            -OutFile $checksumPath `
            -Headers $downloadHeaders `
            -UseBasicParsing `
            -TimeoutSec 30

        $checksumText = [System.IO.File]::ReadAllText($checksumPath)
        $hashMatches = [regex]::Matches($checksumText, '(?i)\b[0-9a-f]{64}\b')
        if ($hashMatches.Count -ne 1) {
            throw 'The .sha256 asset must contain exactly one SHA256 hash.'
        }
        $expectedHash = $hashMatches[0].Value.ToLowerInvariant()
        $actualHash = (Get-FileHash -LiteralPath $setupPath -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actualHash -ne $expectedHash) {
            throw 'The downloaded installer SHA256 does not match the release .sha256 asset.'
        }

        # Get-AuthenticodeSignature is a Windows PowerShell cmdlet. Both a
        # valid status and a signer certificate are required; Never bypass this.
        $signature = Get-AuthenticodeSignature -FilePath $setupPath -ErrorAction Stop
        if ($null -eq $signature -or $signature.Status -ne 'Valid' -or $null -eq $signature.SignerCertificate) {
            throw ("The downloaded installer does not have a valid Authenticode signature ({0})." -f $signature.Status)
        }
        Write-UpdaterLog 'Installer SHA256 and Authenticode signature verified.'

        # Reject is the default button. No prompt is shown for network, version,
        # checksum, or signature failures.
        $spanish = ([System.Globalization.CultureInfo]::CurrentUICulture.Name -like 'es*')
        if ($spanish) {
            $caption = 'Actualizacion de Audiocut'
            $message = "audiocut $latestVersion esta disponible (version instalada: $installedVersion).`n`nDeseas instalar la actualizacion?"
        } else {
            $caption = 'Audiocut update'
            $message = "audiocut $latestVersion is available (installed version: $installedVersion).`n`nAccept the update?"
        }
        [void][System.Reflection.Assembly]::LoadWithPartialName('System.Windows.Forms')
        $answer = [System.Windows.Forms.MessageBox]::Show(
            $message,
            $caption,
            [System.Windows.Forms.MessageBoxButtons]::YesNo,
            [System.Windows.Forms.MessageBoxIcon]::Question,
            [System.Windows.Forms.MessageBoxDefaultButton]::Button2
        )
        if ($answer -ne [System.Windows.Forms.DialogResult]::Yes) {
            Write-UpdaterLog 'The user rejected the update.'
            return
        }

        # This is the only process-start operation in the script, and it is
        # reachable only after both integrity checks and explicit acceptance.
        Start-Process `
            -FilePath $setupPath `
            -ArgumentList @('/VERYSILENT', '/NORESTART', '/SP-1') `
            -WorkingDirectory $tempDir `
            -ErrorAction Stop
        $installerStarted = $true
        Write-UpdaterLog ("Started the verified installer; temporary files remain in {0}." -f $tempDir)
    } catch {
        # Updating is optional: log and return so the normal app can continue.
        Write-UpdaterLog ("Update check failed: {0}" -f $_.Exception.Message)
    } finally {
        if ($mutexAcquired -and $null -ne $mutex) {
            try { $mutex.ReleaseMutex() } catch { }
        }
        if ($null -ne $mutex) {
            try { $mutex.Dispose() } catch { }
        }
        # Do not delete a directory while its installer may still be reading it.
        if ($null -ne $tempDir -and -not $installerStarted) {
            try { Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction Stop } catch { }
        }
    }
}

try {
    Invoke-AudiocutUpdate
} catch {
    # Keep even unexpected initialization failures non-blocking.
    Write-UpdaterLog ("Updater stopped: {0}" -f $_.Exception.Message)
}
