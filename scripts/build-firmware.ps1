<#
.SYNOPSIS
Compile the selected controller/environment without uploading.
.DESCRIPTION
Defaults to ESP32 diagnostics. -Controller all builds all supported images.
Uses project-local PlatformIO; errors stop the script. Never opens serial.
#>
# Compile only: never uploads firmware or opens a serial port.
param(
    [ValidateSet('esp32', 'uno', 'all')]
    [string]$Controller = 'esp32',
    [ValidateSet('diagnostic', 'nodemcu-32s', 'uno', 'relay-test', 'outlet-link', 'wifi-outlet-link', 'pump-test', 'dose-journal-diagnostic')]
    [string]$Environment = 'diagnostic'
)
$ErrorActionPreference = 'Stop'
if ($Controller -eq 'all' -and $PSBoundParameters.ContainsKey('Environment')) {
    throw '-Controller all selects all builds. Omit -Environment.'
}
if (($Controller -eq 'esp32' -and $Environment -in @('uno', 'relay-test')) -or
    ($Controller -eq 'uno' -and $Environment -in @('nodemcu-32s', 'wifi-outlet-link', 'pump-test', 'dose-journal-diagnostic'))) {
    throw "Environment $Environment is not valid for controller $Controller."
}
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$toolsRoot = Join-Path (Split-Path $repositoryRoot -Parent) '.tools'
$pythonPath = Join-Path $toolsRoot 'pio-venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $pythonPath)) {
    throw 'Project-local build tools are missing. See documentation/BUILDING.txt for setup.'
}
$env:PLATFORMIO_CORE_DIR = Join-Path $toolsRoot 'platformio'
$builds = switch ($Controller) {
    'esp32' { @{ Project = 'esp32'; Environment = $Environment } }
    'uno' { @{ Project = 'arduino-uno'; Environment = $Environment } }
    'all' {
        @{ Project = 'esp32'; Environment = 'diagnostic' }
        @{ Project = 'esp32'; Environment = 'nodemcu-32s' }
        @{ Project = 'arduino-uno'; Environment = 'diagnostic' }
        @{ Project = 'arduino-uno'; Environment = 'uno' }
        @{ Project = 'arduino-uno'; Environment = 'relay-test' }
        @{ Project = 'esp32'; Environment = 'outlet-link' }
        @{ Project = 'esp32'; Environment = 'wifi-outlet-link' }
        @{ Project = 'esp32'; Environment = 'pump-test' }
        @{ Project = 'esp32'; Environment = 'dose-journal-diagnostic' }
        @{ Project = 'arduino-uno'; Environment = 'outlet-link' }
    }
}
foreach ($build in $builds) {
    $projectRoot = Join-Path $repositoryRoot ('firmware/' + $build.Project)
    & $pythonPath -m platformio run --project-dir $projectRoot --environment $build.Environment
    if ($LASTEXITCODE -ne 0) {
        throw "Firmware build failed: $($build.Project)/$($build.Environment), exit $LASTEXITCODE"
    }
}
