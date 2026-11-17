# Charlie's Farm

ESP32 hydroponics controller and its original PHP dashboard. The current work
focuses on restoring and testing the C++ firmware before building a Go backend
and React/TypeScript application.

## Repository layout

- `firmware/esp32/` — ESP32 controller and sensor-only diagnostic builds.
- `firmware/arduino-uno/` — Uno input diagnostics (default) and preserved upstream relay sketch.
- `legacy-web/` — original PHP, CSS and JavaScript application, preserved as a reference.
- `documentation/` — system guide, modernization roadmap, historical source snapshot and build records.
- `scripts/` — compile-only build helper.

## Build the firmware

From the repository root in PowerShell:

```powershell
.\scripts\build-firmware.ps1
```

The helper uses the existing Python/PlatformIO environment in `../.tools` and
defaults to the sensor-only `diagnostic` build. It does not upload firmware or open a serial port. See
[build instructions](documentation/BUILDING.txt) for setup or a standard
PlatformIO command. To use the PlatformIO IDE, open `firmware/esp32/` or `firmware/arduino-uno/` as the project.
Generated diagnostic output is in `firmware/esp32/.pio/build/diagnostic/` and is ignored by Git.
The original controller remains available via `-Environment nodemcu-32s`;
its automatic dosing logic is unchanged. See [diagnostic instructions](documentation/DIAGNOSTICS.txt)
before any future hardware test: relay inputs do not guarantee physical shutdown.

## Documentation

- [System field guide](documentation/hydroponics-guide.html)
- [Firmware-first modernization plan](documentation/modernization-plan.html)
- [Documentation notes and current path mapping](documentation/README.txt)
- [Build result](documentation/BUILD-RESULT.txt)

The guide begins with current build status; its historical sections and the
numbered source snapshot describe the original layout and behavior.
Current firmware is in `firmware/esp32/src/main.cpp`; original web paths now live under
`legacy-web/`. Historical source-line references intentionally remain unchanged.

## Current status

The build record lists verification of both firmware projects and the
ESP32 diagnostic environment. Hardware wiring and operation remain
unverified. Existing control defects are documented and have not been repaired by
this structure-only change. Do not infer operating readiness from compilation.

The legacy web application's document root is `legacy-web/`, with `index.php`
and its existing `src/` directory together. Historical server URLs remain in the
source; this cleanup does not deploy or restore that service.

## Separate controller builds

```powershell
.\scripts\build-firmware.ps1 -Controller uno
.\scripts\build-firmware.ps1 -Controller all
```

`all` compiles diagnostics and original controller firmware for both boards (five builds including the explicit manual relay test).
`-Controller uno` selects Uno diagnostics; add `-Environment uno` for the original relay sketch. No upload targets or serial connections are used. The Uno sketch
is imported unchanged; see [provenance and pin mapping](firmware/arduino-uno/README.md).
Neither successful compilation nor this import verifies the installed firmware,
actual wiring, external input biasing, or relay active polarity.

Manual relay test (compile only): `.\scripts\build-firmware.ps1 -Controller uno -Environment relay-test`
This is a separate actuator-test image, not the default. See [manual test instructions](documentation/RELAY-TEST.txt).
