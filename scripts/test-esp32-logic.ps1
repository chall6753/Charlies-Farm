<#
.SYNOPSIS
Compile and run portable ESP32 logic tests on the host.
.DESCRIPTION
Compiler can be supplied explicitly. Outputs go to ignored .pio/host-tests.
Fake Wire is a test-only include path. No PlatformIO upload or network calls.
#>
# Host-only checks: no PlatformIO upload, serial port, network or hardware access.
param([string]$Compiler = '')
$ErrorActionPreference = 'Stop'
$repositoryRoot = Split-Path $PSScriptRoot -Parent
if (-not $Compiler) {
    $found = Get-Command g++ -ErrorAction SilentlyContinue
    if ($found) { $Compiler = $found.Source }
    elseif (Test-Path -LiteralPath 'C:\msys64\ucrt64\bin\g++.exe') {
        $Compiler = 'C:\msys64\ucrt64\bin\g++.exe'
    } else { throw 'Provide a host C++ compiler: -Compiler <path-to-g++>.' }
}
$project = Join-Path $repositoryRoot 'firmware/esp32'
$output = Join-Path $project '.pio/host-tests'
New-Item -ItemType Directory -Force -Path $output | Out-Null
foreach ($name in @('diagnostic_parse_test','scan_guard_test','pump_console_test','pump_preflight_test','live_dosing_reply_test','clock_holdover_test','climate_rules_test','dosing_decisions_test','dosing_simulation_test','dosing_executor_test','dose_journal_diagnostic_test','telemetry_report_test','water_sensor_io_test','controller_schedule_test')) {
    $exe = Join-Path $output ($name + '.exe')
    $include = Join-Path $project 'include'
    $mock = Join-Path $project 'test/host'
    $source = Join-Path $project ('test/' + $name + '.cpp')
    & $Compiler -std=c++17 -Wall -Wextra -Werror "-I$include" "-I$mock" $source -o $exe
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $name" }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $name" }
}
