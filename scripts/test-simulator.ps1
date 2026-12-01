<#
.SYNOPSIS
Run the simulator/API checks, type generation and dashboard build.
.DESCRIPTION
-Race enables Go race detection (requires a working C compiler).
-Browser runs isolated Edge/Playwright tests on loopback port 18080.
No firmware tools, serial ports or physical devices are accessed.
#>
param([switch]$Race, [switch]$Browser)
$ErrorActionPreference = 'Stop'
$npmCommand = if (Get-Command npm.cmd -ErrorAction SilentlyContinue) { 'npm.cmd' } else { 'npm' }
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$backend = Join-Path $repositoryRoot 'backend'
$dashboard = Join-Path $repositoryRoot 'dashboard'
if ($Race) { & go -C $backend test -race ./... }
else { & go -C $backend test ./... }
if ($LASTEXITCODE -ne 0) { throw 'Go simulator/API tests failed.' }
& go -C $backend vet ./...
if ($LASTEXITCODE -ne 0) { throw 'Go static checks failed.' }
Push-Location $dashboard
try {
    if (-not (Test-Path -LiteralPath 'node_modules')) {
        & $npmCommand ci
        if ($LASTEXITCODE -ne 0) { throw 'Dashboard dependency installation failed.' }
    }
    & $npmCommand run api:types
    if ($LASTEXITCODE -ne 0) { throw 'API type generation failed.' }
    & $npmCommand run build
    if ($LASTEXITCODE -ne 0) { throw 'Dashboard build failed.' }
    if ($Browser) {
        & $npmCommand test
        if ($LASTEXITCODE -ne 0) { throw 'Dashboard browser tests failed.' }
    }
} finally { Pop-Location }
