<#
.SYNOPSIS
Compile and run the ESP32-to-Uno link acceptance tests without hardware.
.DESCRIPTION
Uses the portable ESP32 client and real Uno adapter with fake UART/GPIO/time.
Also runs the existing manual-relay regression after sharing its outlet map.
No serial port, network, upload or device commands. Compiler may be overridden.
#>
param([string]$Compiler = '')
$ErrorActionPreference = 'Stop'
$repositoryRoot = Split-Path $PSScriptRoot -Parent
if (-not $Compiler) {
    $found = Get-Command g++ -ErrorAction SilentlyContinue
    if ($found) { $Compiler = $found.Source }
    elseif (Test-Path -LiteralPath 'C:\msys64\ucrt64\bin\g++.exe') { $Compiler = 'C:\msys64\ucrt64\bin\g++.exe' }
    else { throw 'Provide a host C++ compiler with -Compiler <path-to-g++>.' }
}
$project = Join-Path $repositoryRoot 'firmware/arduino-uno'
$output = Join-Path $project '.pio/link-host-tests'
New-Item -ItemType Directory -Force -Path $output | Out-Null
foreach ($test in @(@{Name='outlet_link_test'; Mock='link-host'}, @{Name='relay_test_test'; Mock='relay-host'})) {
    $exe = Join-Path $output ($test.Name + '.exe')
    $source = Join-Path $project ('test/' + $test.Name + '.cpp')
    $mock = Join-Path $project ('test/' + $test.Mock)
    $shared = Join-Path $repositoryRoot 'firmware/shared/include'
    $sensors = Join-Path $repositoryRoot 'firmware/esp32/include'
    & $Compiler -std=c++17 -Wall -Wextra -Werror "-I$mock" "-I$shared" "-I$sensors" $source -o $exe
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $($test.Name)" }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $($test.Name)" }
}
# Exercise the real ESP32 UART/console adapter both with and without opt-in.
foreach ($enabled in @(0, 1)) {
    $source = Join-Path $repositoryRoot 'firmware/esp32/test/outlet_link_io_test.cpp'
    $mock = Join-Path $repositoryRoot 'firmware/esp32/test/link-host'
    $exe = Join-Path $output ("esp32-link-adapter-$enabled.exe")
    & $Compiler -std=c++17 -Wall -Wextra -Werror "-DFARM_LINK_ENABLE=$enabled" "-I$mock" "-I$shared" "-I$sensors" $source -o $exe
    if ($LASTEXITCODE -ne 0) { throw "ESP32 adapter compile failed: enabled=$enabled" }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "ESP32 adapter test failed: enabled=$enabled" }
}
# Link both real adapters through in-memory serial ports in one host executable.
$source = Join-Path $project 'test/outlet_link_e2e_test.cpp'
$exe = Join-Path $output 'outlet-link-e2e.exe'
& $Compiler -std=c++17 -Wall -Wextra -Werror -DFARM_LINK_ENABLE=1 "-I$mock" "-I$shared" "-I$sensors" $source -o $exe
if ($LASTEXITCODE -ne 0) { throw 'End-to-end outlet link compile failed.' }
& $exe
if ($LASTEXITCODE -ne 0) { throw 'End-to-end outlet link test failed.' }

$source = Join-Path $repositoryRoot 'firmware/esp32/test/wifi_outlet_run_test.cpp'
$exe = Join-Path $output 'wifi-outlet-run.exe'
& $Compiler -std=c++17 -Wall -Wextra -Werror "-I$shared" "-I$sensors" $source -o $exe
if ($LASTEXITCODE -ne 0) { throw 'Wi-Fi outlet run test compile failed.' }
& $exe
if ($LASTEXITCODE -ne 0) { throw 'Wi-Fi outlet run test failed.' }
Write-Host 'Wi-Fi outlet run PASS: expiry, Wi-Fi loss, UART loss, cancellation, and no replay.'
