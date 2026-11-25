<#
.SYNOPSIS
Build and run the local Go simulator with its React dashboard.
.DESCRIPTION
Dashboard and controls use loopback. -TelemetryListen adds a report-only endpoint.
Uses the pinned dashboard lockfile on first install. Ctrl+C stops the process;
simulated state is in memory. -SkipBuild reuses the existing compiled dashboard.
#>
param([ValidateRange(1024,65535)][int]$Port = 8080, [switch]$SkipBuild, [string]$CameraArchive, [switch]$CameraLive, [string]$TelemetryListen)
$ErrorActionPreference = 'Stop'
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$dashboard = Join-Path $repositoryRoot 'dashboard'
$backend = Join-Path $repositoryRoot 'backend'
$dist = Join-Path $dashboard 'dist'
Get-Command go -ErrorAction Stop | Out-Null
if (-not $SkipBuild) {
    Get-Command npm.cmd -ErrorAction Stop | Out-Null
    Push-Location $dashboard
    try {
        if (-not (Test-Path -LiteralPath (Join-Path $dashboard 'node_modules'))) {
            & npm.cmd ci
            if ($LASTEXITCODE -ne 0) { throw 'Dashboard dependency installation failed.' }
        }
        & npm.cmd run api:types
        if ($LASTEXITCODE -ne 0) { throw 'API type generation failed.' }
        & npm.cmd run build
        if ($LASTEXITCODE -ne 0) { throw 'Dashboard build failed.' }
    } finally { Pop-Location }
}
if (-not (Test-Path -LiteralPath (Join-Path $dist 'index.html'))) {
    throw 'Dashboard is not built. Run without -SkipBuild first.'
}
Write-Host "Dashboard. Open http://127.0.0.1:$Port - Ctrl+C stops the server."
$simulatorArgs = @('-port', $Port, '-web', $dist)
if ($CameraArchive) {
    $simulatorArgs += @('-camera-archive', $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($CameraArchive))
}
if ($TelemetryListen) { $simulatorArgs += @('-telemetry-listen', $TelemetryListen) }
if ($CameraLive) { $simulatorArgs += '-camera-live' }
& go -C $backend run ./cmd/simulator @simulatorArgs
if ($LASTEXITCODE -ne 0) { throw 'Simulator stopped with an error.' }
