<# Capture one test photo without setting up a schedule or starting live view. #>
param(
    [Parameter(Mandatory)][string]$CameraIP,
    [string]$CameraArchive,
    [string]$TimeZone = 'America/Denver'
)
$ErrorActionPreference = 'Stop'
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$cameraDirectory = Join-Path $repositoryRoot '.local/grow-camera'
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
$capture = Join-Path $cameraDirectory 'grow-capture.exe'
Write-Host 'Building the one-photo capture tool...'
& go -C (Join-Path $repositoryRoot 'backend') build -o $capture ./cmd/grow-capture
if ($LASTEXITCODE -ne 0) { throw 'Capture tool build failed.' }

$username = Read-Host 'Tapo Camera Account username'
if (-not $username) { throw 'A Camera Account username is required.' }
$password = Read-Host 'Tapo Camera Account password (hidden)' -AsSecureString
if (-not $password -or $password.Length -eq 0) { throw 'A Camera Account password is required.' }
try {
    $credential = [System.Management.Automation.PSCredential]::new($username, $password)
    # The manual runner bypasses the capture window. Feed credentials to Go
    # over stdin so this test does not create a saved password file.
    $settings = @{
        Source = 'tapo'
        CameraURL = "rtsp://${cameraAddress}:554/stream1"
        FFmpegPath = $ffmpeg
        Username = $username
        Password = $credential.GetNetworkCredential().Password
        Directory = $archivePath
        TimeZone = $TimeZone
        WindowStart = '10:00'
        WindowEnd = '11:00'
    }
    $OutputEncoding = [System.Text.UTF8Encoding]::new($false)
    $settings | ConvertTo-Json -Compress | & $capture -config - -now
    if ($LASTEXITCODE -ne 0) { throw 'Tapo photo capture failed.' }
    Write-Host "Photo archive: $archivePath"
} finally {
    if ($settings) { $settings.Clear() }
    $credential = $null
    $password.Dispose()
}
