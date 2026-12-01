<#
.SYNOPSIS
Compile the selected controller/environment without uploading.
.DESCRIPTION
Defaults to ESP32 diagnostics. -Controller all builds all supported images.
Uses PlatformIO from PATH, an explicit Python, or a local virtual environment.
Errors stop the script. Never opens serial.
#>
# Compile only: never uploads firmware or opens a serial port.
param(
    [ValidateSet('esp32', 'uno', 'all')]
    [string]$Controller = 'esp32',
    [ValidateSet('diagnostic', 'nodemcu-32s', 'uno', 'relay-test', 'outlet-link', 'wifi-outlet-link', 'automation-link', 'production-dosing', 'pump-test', 'dose-journal-diagnostic')]
    [string]$Environment = 'diagnostic',
    [string]$PythonExecutable = ''
)
$ErrorActionPreference = 'Stop'
if ($Controller -eq 'all' -and $PSBoundParameters.ContainsKey('Environment')) {
    throw '-Controller all selects all builds. Omit -Environment.'
}
if (($Controller -eq 'esp32' -and $Environment -in @('uno', 'relay-test')) -or
    ($Controller -eq 'uno' -and $Environment -in @('nodemcu-32s', 'wifi-outlet-link', 'production-dosing', 'pump-test', 'dose-journal-diagnostic'))) {
    throw "Environment $Environment is not valid for controller $Controller."
}
$repositoryRoot = Split-Path $PSScriptRoot -Parent
$toolsRoot = Join-Path (Split-Path $repositoryRoot -Parent) '.tools'
$platformioCommand = ''
if (-not $PythonExecutable) {
    $installed = Get-Command pio -ErrorAction SilentlyContinue
    if ($installed) { $platformioCommand = $installed.Source }
    else {
        foreach ($candidate in @(
            (Join-Path $repositoryRoot '.venv/Scripts/python.exe'),
            (Join-Path $repositoryRoot '.venv/bin/python'),
            (Join-Path $toolsRoot 'pio-venv/Scripts/python.exe')
        )) {
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $PythonExecutable = $candidate
                if ($candidate -eq (Join-Path $toolsRoot 'pio-venv/Scripts/python.exe')) {
                    $env:PLATFORMIO_CORE_DIR = Join-Path $toolsRoot 'platformio'
                }
                break
            }
        }
    }
}
if (-not $PythonExecutable -and -not $platformioCommand) {
    throw 'Install PlatformIO Core 6.1.18 or pass -PythonExecutable. See documentation/DEVELOPMENT.md.'
}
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
        @{ Project = 'esp32'; Environment = 'automation-link' }
        @{ Project = 'esp32'; Environment = 'production-dosing' }
        @{ Project = 'esp32'; Environment = 'pump-test' }
        @{ Project = 'esp32'; Environment = 'dose-journal-diagnostic' }
        @{ Project = 'arduino-uno'; Environment = 'outlet-link' }
        @{ Project = 'arduino-uno'; Environment = 'automation-link' }
    }
}
foreach ($build in $builds) {
    $projectRoot = Join-Path $repositoryRoot ('firmware/' + $build.Project)
    if ($platformioCommand) {
        & $platformioCommand run --project-dir $projectRoot --environment $build.Environment
    } else {
        & $PythonExecutable -m platformio run --project-dir $projectRoot --environment $build.Environment
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Firmware build failed: $($build.Project)/$($build.Environment), exit $LASTEXITCODE"
    }
}
