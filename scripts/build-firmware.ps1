# Compile only: this script never uploads firmware or opens a serial port.
param(
    [ValidateSet('diagnostic', 'nodemcu-32s')]
    [string]$Environment = 'diagnostic'
)
$ErrorActionPreference = 'Stop'
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$projectRoot = Join-Path $repositoryRoot 'firmware'
$toolsRoot = Join-Path (Split-Path $repositoryRoot -Parent) '.tools'
$pythonPath = Join-Path $toolsRoot 'pio-venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $pythonPath)) {
    throw 'Project-local build tools are missing. See documentation/BUILDING.txt for setup.'
}
$env:PLATFORMIO_CORE_DIR = Join-Path $toolsRoot 'platformio'
& $pythonPath -m platformio run --project-dir $projectRoot --environment $Environment
if ($LASTEXITCODE -ne 0) { throw "Firmware build failed with exit code $LASTEXITCODE" }
