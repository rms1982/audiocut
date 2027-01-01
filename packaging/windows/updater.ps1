<#
.SYNOPSIS
    Checks for Audiocut updates and offers a download link.

.DESCRIPTION
    The release must contain exactly one audiocut-windows-setup.exe asset and
    one audiocut-windows-setup.exe.sha256 asset. The updater never downloads or
    installs the installer. After explicit acceptance, it opens the release's
    HTTPS download URL in the default browser.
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

        $downloadUrl = [string]$setupAssets[0].browser_download_url
        $downloadUri = $null
        if (-not [uri]::TryCreate($downloadUrl, [System.UriKind]::Absolute, [ref]$downloadUri)) {
            throw 'The release did not provide a valid download URL.'
        }
        if ($downloadUri.Scheme -ne 'https' -or $downloadUri.Host -ne 'github.com') {
            throw 'The release download URL must use HTTPS on github.com.'
        }

        # This prompt only offers a link. Reject is the default button, and no
        # file is downloaded or executed by the updater.
        $spanish = ([System.Globalization.CultureInfo]::CurrentUICulture.Name -like 'es*')
        if ($spanish) {
            $caption = 'Nueva version de Audiocut'
            $message = "Audiocut $latestVersion esta disponible (version instalada: $installedVersion).`n`nDescarga: $downloadUrl`n`nAbrir el enlace de descarga?"
        } else {
            $caption = 'New Audiocut version'
            $message = "Audiocut $latestVersion is available (installed version: $installedVersion).`n`nDownload: $downloadUrl`n`nOpen the download link?"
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
            Write-UpdaterLog 'The user dismissed the update notification.'
            return
        }

        Start-Process -FilePath $downloadUrl -ErrorAction Stop
        Write-UpdaterLog 'The user opened the download link; no installer was started.'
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
    }
}

try {
    Invoke-AudiocutUpdate
} catch {
    # Keep even unexpected initialization failures non-blocking.
    Write-UpdaterLog ("Updater stopped: {0}" -f $_.Exception.Message)
}
