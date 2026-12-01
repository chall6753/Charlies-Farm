<# Capture a manual Tapo photo or register a daily Windows capture task. #>
[CmdletBinding(DefaultParameterSetName = 'Manual')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Manual')]
    [Parameter(Mandatory, ParameterSetName = 'Schedule')]
    [string]$CameraIP,
    [Parameter(ParameterSetName = 'Manual')]
    [Parameter(ParameterSetName = 'Schedule')]
    [string]$CameraArchive,
    [Parameter(ParameterSetName = 'Manual')][string]$TimeZone = 'America/Denver',
    [Parameter(Mandatory, ParameterSetName = 'Schedule')]
    [ValidatePattern('^(?:[01][0-9]|2[0-3]):[0-5][0-9]$')][string]$DailyAt,
    [Parameter(Mandatory, ParameterSetName = 'Schedule')]
    [ValidatePattern('^(?:[01][0-9]|2[0-3]):[0-5][0-9]$')][string]$LightsOn,
    [Parameter(Mandatory, ParameterSetName = 'Schedule')]
    [ValidatePattern('^(?:[01][0-9]|2[0-3]):[0-5][0-9]$')][string]$LightsOff,
    [Parameter(Mandatory, ParameterSetName = 'ScheduledRun')][switch]$RunScheduled
)
$ErrorActionPreference = 'Stop'
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$cameraDirectory = Join-Path $repositoryRoot '.local/grow-camera'
$schedulePath = Join-Path $cameraDirectory 'daily-photo.clixml'
$capture = Join-Path $cameraDirectory 'grow-capture.exe'
$taskName = "Charlie's Farm Tapo Grow Photo"

function Save-Photo($Settings, [pscredential]$Credential, [switch]$Now) {
    $captureConfig = $Settings.Clone()
    $captureConfig.Username = $Credential.UserName
    $captureConfig.Password = $Credential.GetNetworkCredential().Password
    try {
        $captureArgs = @('-config', '-')
        if ($Now) { $captureArgs += '-now' }
        $OutputEncoding = [System.Text.UTF8Encoding]::new($false)
        $captureConfig | ConvertTo-Json -Compress | & $capture @captureArgs
        if ($LASTEXITCODE -ne 0) { throw 'Tapo photo capture failed.' }
    } finally {
        $captureConfig.Clear()
    }
}

if ($RunScheduled) {
    $job = Import-Clixml -LiteralPath $schedulePath
    if ($job.Credential -isnot [pscredential] -or $job.Settings -isnot [hashtable]) {
        throw 'Invalid saved Tapo task configuration.'
    }
    # Daily tasks are registered in Mountain time. A missed start or a second
    # invocation should only move the camera if today's photo is still due.
    $localTime = [TimeZoneInfo]::ConvertTimeBySystemTimeZoneId([datetime]::UtcNow, 'Mountain Standard Time')
    $clock = $localTime.ToString('HH:mm', [cultureinfo]::InvariantCulture)
    $photo = Join-Path $job.Settings.Directory ($localTime.ToString('yyyy-MM-dd') + '.jpg')
    if ($clock -lt $job.Settings.WindowStart -or $clock -ge $job.Settings.WindowEnd -or
        (Test-Path -LiteralPath $photo -PathType Leaf)) { return }
    . (Join-Path $PSScriptRoot 'tapo-position-lock.ps1')
    Invoke-WithTapoPositionLock {
        & (Join-Path $PSScriptRoot 'tapo-pan-tilt.ps1') -Direction recall -WaitForPosition
        Save-Photo $job.Settings $job.Credential
    }
    return
}

if ($DailyAt) {
    if ([TimeZoneInfo]::Local.Id -ne 'Mountain Standard Time') {
        throw 'The daily task requires Windows to use Mountain Time (US & Canada).'
    }
    if ($DailyAt -lt $LightsOn -or $DailyAt -ge $LightsOff) {
        throw 'The capture time must be inside the same-day lights-on window.'
    }
    if ((Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue) -or
        (Test-Path -LiteralPath $schedulePath)) {
        throw 'A daily Tapo photo task or its saved configuration already exists.'
    }
}

$cameraAddress = [System.Net.IPAddress]::None
if (-not [System.Net.IPAddress]::TryParse($CameraIP, [ref]$cameraAddress) -or
    $cameraAddress.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetwork) {
    throw 'Use the camera IPv4 address shown in the Tapo app.'
}
if (-not $CameraArchive) { $CameraArchive = Join-Path $cameraDirectory 'photos' }
$archivePath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($CameraArchive)
$ffmpeg = Join-Path $cameraDirectory 'ffmpeg/ffmpeg.exe'
if (-not (Test-Path -LiteralPath $ffmpeg -PathType Leaf)) {
    $ffmpeg = (Get-Command ffmpeg.exe -CommandType Application).Source
}

New-Item -ItemType Directory -Force -Path $cameraDirectory | Out-Null
Write-Host 'Building the Tapo photo capture tool...'
& go -C (Join-Path $repositoryRoot 'backend') build -o $capture ./cmd/grow-capture
if ($LASTEXITCODE -ne 0) { throw 'Capture tool build failed.' }

$username = Read-Host 'Tapo Camera Account username'
if (-not $username) { throw 'A Camera Account username is required.' }
$password = Read-Host 'Tapo Camera Account password (hidden)' -AsSecureString
if (-not $password -or $password.Length -eq 0) { throw 'A Camera Account password is required.' }
try {
    $credential = [System.Management.Automation.PSCredential]::new($username, $password)
    $settings = @{
        Source = 'tapo'
        CameraURL = "rtsp://${cameraAddress}:554/stream1"
        FFmpegPath = $ffmpeg
        Directory = $archivePath
        TimeZone = $TimeZone
        WindowStart = '10:00'
        WindowEnd = '11:00'
    }
    if ($DailyAt) {
        $settings.WindowStart = $LightsOn
        $settings.WindowEnd = $LightsOff
        $windowsUser = [System.Security.Principal.WindowsIdentity]::GetCurrent().Name
        $powershell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
        $action = New-ScheduledTaskAction -Execute $powershell -Argument ('-NoProfile -NonInteractive -WindowStyle Hidden -File "{0}" -RunScheduled' -f $PSCommandPath)
        $time = [TimeSpan]::ParseExact($DailyAt, 'hh\:mm', [Globalization.CultureInfo]::InvariantCulture)
        $now = Get-Date
        $firstRun = $now.Date.Add($time)
        if ($firstRun -le $now) { $firstRun = $firstRun.AddDays(1) }
        $trigger = New-ScheduledTaskTrigger -Daily -At $firstRun
        # A boundary without a UTC offset follows local wall time through DST.
        $trigger.StartBoundary = $firstRun.ToString("yyyy-MM-dd'T'HH:mm:ss", [Globalization.CultureInfo]::InvariantCulture)
        $principal = New-ScheduledTaskPrincipal -UserId $windowsUser -LogonType Interactive -RunLevel Limited
        $taskSettings = New-ScheduledTaskSettingsSet -StartWhenAvailable -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Minutes 2)
        # Windows encrypts this PSCredential for this user and PC. The task
        # runs under that same account and never needs the dashboard.
        @{ Settings = $settings; Credential = $credential } | Export-Clixml -LiteralPath $schedulePath -Depth 4 -NoClobber
        try {
            $task = @{
                TaskName = $taskName; Action = $action; Trigger = $trigger
                Principal = $principal; Settings = $taskSettings
                Description = 'Save one Tapo grow photo during the lights-on window.'
            }
            Register-ScheduledTask @task | Out-Null
        } catch {
            Remove-Item -LiteralPath $schedulePath
            throw
        }
        Write-Host "Scheduled daily at $DailyAt Mountain time. Lights-on window: $LightsOn-$LightsOff."
    } else {
        Save-Photo $settings $credential -Now
    }
    Write-Host "Photo archive: $archivePath"
} finally {
    if ($settings) { $settings.Clear() }
    $credential = $null
    $password.Dispose()
}
