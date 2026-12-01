<#
.SYNOPSIS
Build and run the local Go simulator with its React dashboard.
.DESCRIPTION
Dashboard and controls use loopback. -TelemetryListen adds a report-only endpoint.
Uses the pinned dashboard lockfile on first install. Ctrl+C stops the process;
simulated state is in memory. -SkipBuild reuses the existing compiled dashboard.
-TapoCameraIP starts the local camera bridge with the dashboard and prompts
for the separate Camera Account. Ctrl+C stops both owned processes.
#>
param([ValidateRange(1024,65535)][int]$Port = 8080, [switch]$SkipBuild, [string]$CameraArchive, [switch]$CameraLive, [string]$TelemetryListen, [string]$TapoCameraIP)
$ErrorActionPreference = 'Stop'
$npmCommand = if (Get-Command npm.cmd -ErrorAction SilentlyContinue) { 'npm.cmd' } else { 'npm' }
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$dashboard = Join-Path $repositoryRoot 'dashboard'
$backend = Join-Path $repositoryRoot 'backend'
$dist = Join-Path $dashboard 'dist'
Get-Command go -ErrorAction Stop | Out-Null
if ($TapoCameraIP) {
    $cameraAddress = [System.Net.IPAddress]::None
    if (-not [System.Net.IPAddress]::TryParse($TapoCameraIP, [ref]$cameraAddress) -or
        $cameraAddress.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetwork) {
        throw 'Use the camera IPv4 address shown in the Tapo app.'
    }
    $cameraDirectory = Join-Path $repositoryRoot '.local/grow-camera'
    $bridgeExecutable = Join-Path $cameraDirectory 'go2rtc.exe'
    if (-not (Test-Path -LiteralPath $bridgeExecutable -PathType Leaf)) {
        throw "Place go2rtc.exe in $cameraDirectory. See documentation/GROW-CAMERA.md."
    }
    if ($Port -eq 1984) { throw 'Port 1984 is reserved for the local camera bridge.' }
    foreach ($requiredPort in @($Port, 1984)) {
        try {
            $listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, $requiredPort)
            $listener.Start()
        } catch {
            throw "Cannot listen on port $requiredPort. Close the previous dashboard or camera bridge first."
        } finally {
            if ($listener) { $listener.Stop() }
        }
    }
}
if (-not $SkipBuild) {
    Get-Command $npmCommand -ErrorAction Stop | Out-Null
    Push-Location $dashboard
    try {
        if (-not (Test-Path -LiteralPath (Join-Path $dashboard 'node_modules'))) {
            & $npmCommand ci
            if ($LASTEXITCODE -ne 0) { throw 'Dashboard dependency installation failed.' }
        }
        & $npmCommand run api:types
        if ($LASTEXITCODE -ne 0) { throw 'API type generation failed.' }
        & $npmCommand run build
        if ($LASTEXITCODE -ne 0) { throw 'Dashboard build failed.' }
    } finally { Pop-Location }
}
if (-not (Test-Path -LiteralPath (Join-Path $dist 'index.html'))) {
    throw 'Dashboard is not built. Run without -SkipBuild first.'
}
$simulatorArgs = @('-port', $Port, '-web', $dist)
if ($CameraArchive) {
    $simulatorArgs += @('-camera-archive', $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($CameraArchive))
}
if ($TelemetryListen) { $simulatorArgs += @('-telemetry-listen', $TelemetryListen) }
if ($CameraLive -or $TapoCameraIP) { $simulatorArgs += '-camera-live' }
if (-not $TapoCameraIP) {
    Write-Host "Dashboard. Open http://127.0.0.1:$Port - Ctrl+C stops the server."
    & go -C $backend run ./cmd/simulator @simulatorArgs
    if ($LASTEXITCODE -ne 0) { throw 'Simulator stopped with an error.' }
    return
}

# Run the compiled server directly so the launcher owns the server PID.
$simulatorExecutable = Join-Path $cameraDirectory 'simulator.exe'
Write-Host 'Building the local dashboard server...'
& go -C $backend build -o $simulatorExecutable ./cmd/simulator
if ($LASTEXITCODE -ne 0) { throw 'Simulator build failed.' }

$username = Read-Host 'Tapo Camera Account username'
if (-not $username) { throw 'A Camera Account username is required.' }
$password = Read-Host 'Tapo Camera Account password (hidden)' -AsSecureString
if (-not $password -or $password.Length -eq 0) { throw 'A Camera Account password is required.' }

function New-LocalProcessInfo($Executable, $Arguments) {
    $info = [System.Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $Executable
    # Windows paths may have spaces or end in a backslash. The arguments here
    # are flags, numbers and validated Windows paths, which cannot contain quotes.
    $info.Arguments = ($Arguments | ForEach-Object { '"' + ($_ -replace '(\\+)$', '$1$1') + '"' }) -join ' '
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    return $info
}

$bridgeProcess = $null
$dashboardProcess = $null
try {
    $bridgeInfo = New-LocalProcessInfo $bridgeExecutable @('-config', (Join-Path $PSScriptRoot 'tapo-go2rtc.yaml'))
    $credentials = [System.Management.Automation.PSCredential]::new($username, $password)
    $cameraUser = [uri]::EscapeDataString($credentials.UserName)
    $cameraPassword = [uri]::EscapeDataString($credentials.GetNetworkCredential().Password)
    # Only the bridge child gets the source URL. It stays out of config, logs
    # produced by this script, and the dashboard process.
    $bridgeInfo.EnvironmentVariables['FARM_TAPO_RTSP'] = "rtsp://${cameraUser}:${cameraPassword}@${cameraAddress}:554/stream2"
    try {
        $bridgeProcess = [System.Diagnostics.Process]::Start($bridgeInfo)
    } finally {
        $bridgeInfo.EnvironmentVariables.Remove('FARM_TAPO_RTSP')
        $cameraPassword = $null
        $credentials = $null
        $password.Dispose()
    }

    $dashboardInfo = New-LocalProcessInfo $simulatorExecutable $simulatorArgs
    $dashboardProcess = [System.Diagnostics.Process]::Start($dashboardInfo)
    $deadline = [DateTime]::UtcNow.AddSeconds(12)
    do {
        if ($bridgeProcess.HasExited -or $dashboardProcess.HasExited) { throw 'The dashboard or camera bridge exited during startup.' }
        try {
            $null = Invoke-WebRequest -UseBasicParsing -Uri "http://127.0.0.1:$Port/api/v1/health" -TimeoutSec 1
            $null = Invoke-WebRequest -UseBasicParsing -Uri 'http://127.0.0.1:1984/stream.html?src=grow&mode=mse' -TimeoutSec 1
            $ready = $true
        } catch {
            $ready = $false
            Start-Sleep -Milliseconds 200
        }
    } until ($ready -or [DateTime]::UtcNow -ge $deadline)
    if (-not $ready) { throw 'The dashboard or camera player did not become ready.' }

    Write-Host "Open http://127.0.0.1:$Port/#grow-camera and select Open live view. Ctrl+C stops both."
    while (-not $bridgeProcess.HasExited -and -not $dashboardProcess.HasExited) {
        Start-Sleep -Milliseconds 250
    }
    throw 'The dashboard or camera bridge exited. Stopping this session.'
} finally {
    # Keep cleanup in finally for Ctrl+C, startup failures, and child exits.
    foreach ($ownedProcess in @($dashboardProcess, $bridgeProcess)) {
        if ($null -eq $ownedProcess) { continue }
        try {
            if (-not $ownedProcess.HasExited) {
                $ownedProcess.Kill()
                $null = $ownedProcess.WaitForExit(3000)
            }
        } catch {
            if (-not $ownedProcess.HasExited) { Write-Warning 'An owned process could not be stopped.' }
        } finally {
            $ownedProcess.Dispose()
        }
    }
}
