# Compile only: never uploads firmware or opens a serial port.
param(
    [ValidateSet('esp32', 'uno', 'all')]
    [string]$Controller = 'esp32',
    [ValidateSet('diagnostic', 'nodemcu-32s')]
    [string]$Environment = 'diagnostic'
)
$ErrorActionPreference = 'Stop'
if ($Controller -ne 'esp32' -and $PSBoundParameters.ContainsKey('Environment')) {
    throw '-Environment applies only to -Controller esp32. Use -Controller all for every build.'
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
    'uno' { @{ Project = 'arduino-uno'; Environment = 'uno' } }
    'all' {
        @{ Project = 'esp32'; Environment = 'diagnostic' }
        @{ Project = 'esp32'; Environment = 'nodemcu-32s' }
        @{ Project = 'arduino-uno'; Environment = 'uno' }
    }
}
foreach ($build in $builds) {
    $projectRoot = Join-Path $repositoryRoot ('firmware/' + $build.Project)
    & $pythonPath -m platformio run --project-dir $projectRoot --environment $build.Environment
    if ($LASTEXITCODE -ne 0) {
        throw "Firmware build failed: $($build.Project)/$($build.Environment), exit $LASTEXITCODE"
    }
}
