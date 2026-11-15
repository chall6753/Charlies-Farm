# Compile only: this script never uploads firmware or opens a serial port.
$ErrorActionPreference = 'Stop'
$projectRoot = $PSScriptRoot
$toolsRoot = Join-Path (Split-Path $projectRoot -Parent) '.tools'
$pythonPath = Join-Path $toolsRoot 'pio-venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $pythonPath)) {
    throw 'Project-local build tools are missing. See BUILDING.txt for setup.'
}
$env:PLATFORMIO_CORE_DIR = Join-Path $toolsRoot 'platformio'
& $pythonPath -m platformio run --project-dir $projectRoot --environment nodemcu-32s
if ($LASTEXITCODE -ne 0) { throw "Firmware build failed with exit code $LASTEXITCODE" }
