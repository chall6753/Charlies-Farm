# Charlie's Farm

ESP32 and Uno C++ controllers, a local Go simulator, and a React/TypeScript
dashboard. The new application runs entirely in simulation with dosing disabled;
hardware commissioning remains a separate milestone. The original PHP dashboard
is preserved for reference.

## Repository layout

- `firmware/esp32/` — ESP32 controller and sensor-only diagnostic builds.
- `firmware/arduino-uno/` — Uno input diagnostics (default) and preserved upstream relay sketch.
- `backend/` — Go simulation engine, versioned HTTP API, OpenAPI contract and tests.
- `dashboard/` — React/TypeScript UI, generated API types and browser tests.
- `legacy-web/` — original PHP, CSS and JavaScript application, preserved as a reference.
- `documentation/` — system guide, modernization roadmap, historical source snapshot and build records.
- `scripts/` — firmware compile/test helpers and local simulator startup/checks.

## Run the simulation dashboard

From the repository root in PowerShell:

```powershell
.\scripts\start-simulator.ps1
```

Open http://127.0.0.1:8080. Ctrl+C stops it. Go and Node.js are required;
the helper installs locked dashboard dependencies when absent. No hardware is
needed. Dosing is disabled, and all readings, commands and acknowledgments are
simulated. Use `.\scripts\test-simulator.ps1 -Browser` for API, type/build and
browser checks. See the [simulator/API guide](documentation/SIMULATOR.txt) for
scenarios, setup, contract semantics and limitations.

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
The refactored controller is available via `-Environment nodemcu-32s`;
dosing is disabled and pump commands are removed. See [diagnostic instructions](documentation/DIAGNOSTICS.txt)
before any future hardware test: relay inputs do not guarantee physical shutdown.

## Documentation

- [Wiring diagrams and confirmed outlet map](documentation/wiring-map.html)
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
ESP32 diagnostic environment. Uno D8–D11 isolated voltage pulses were
subsequently checked with a multimeter; the four outlet mappings and ON/OFF levels are now confirmed by lamp tests. Full power distribution and sensor wiring
remain unverified. See the provisional wiring map for the latest bench status. Current firmware improvements and remaining limitations are documented in the
code guide and chronological build record. Do not infer operating readiness from compilation.

The legacy web application's document root is `legacy-web/`, with `index.php`
and its existing `src/` directory together. Historical server URLs remain in the
source; this cleanup does not deploy or restore that service.

## Separate controller builds

```powershell
.\scripts\build-firmware.ps1 -Controller uno
.\scripts\build-firmware.ps1 -Controller all
```

`all` compiles seven images: both diagnostics, both controllers, Uno manual relay-test, and both explicit outlet-link images.
`-Controller uno` selects Uno diagnostics; add `-Environment uno` for the original relay sketch. No upload targets or serial connections are used. The Uno sketch
is imported unchanged; see [provenance and pin mapping](firmware/arduino-uno/README.md).
Neither successful compilation nor this import verifies the installed firmware,
actual wiring, external input biasing, or relay active polarity.

Manual relay test (compile only): `.\scripts\build-firmware.ps1 -Controller uno -Environment relay-test`
This is a separate actuator-test image, not the default. See [manual test instructions](documentation/RELAY-TEST.txt).

The local `relay-test` build now provides per-outlet manual control (`ARM`,
`ON n`, `OFF n`, `TEST n`, `ALL OFF`, `STOP`, `STATUS`) with the confirmed map.
It is built/tested but not uploaded. ON is limited to 30 seconds, TEST to three;
only one outlet runs at a time. See the command reference for NC startup limits.

## ESP32 logic without hardware

Run `./scripts/test-esp32-logic.ps1` for simulated sensor validation and dosing
preview tests (optional `-Compiler <g++ path>`). See
[sensor logic and limitations](documentation/SENSOR-LOGIC.txt).
The explicit `nodemcu-32s` controller now uses pure decision modules and has no
pump command path. Dosing stays disabled; default diagnostics remain unchanged.
The controller uses five-second sensor cycles, one-second RTC health service
and five-minute telemetry scheduling. HTTP runs in an isolated task; short
sensor-driver calls remain synchronous. Old relay GPIO writes and PHP/clock
outlet actions have been retired; UART control requires explicit opt-in.
See [control-loop timing and failure behavior](documentation/CONTROL-LOOP.txt)
for simulated-time checks and deployment limits. No upload.

## ESP32-to-Uno outlet link

The new `outlet-link` environment exists for both controllers. It sends physical
outlet requests over UART with checksummed frames, acknowledgments, heartbeat
expiry and independent Uno run limits. Only one outlet runs at a time: TEST is
three seconds, ON at most 30. Dosing remains disabled and appliances unassigned.

Run `./scripts/test-outlet-link.ps1` for host-only protocol, adapter and mapped
GPIO tests. [Protocol, build commands and deployment limits](documentation/OUTLET-LINK.txt)
explain the proposed wiring, voltage-interface check and Uno USB/UART ownership.
Both diagnostic defaults are unchanged; `nodemcu-32s` has UART control disabled.
This is a coordinated replacement for old GPIO mirroring, not a drop-in upgrade
for either installed image. Nothing has been uploaded.

## Understanding and documenting the code

Start with the [code reading guide](documentation/CODE-GUIDE.txt) and follow
[commenting conventions](CONTRIBUTING.md) when editing project-owned code.

The private dashboard also has an opt-in
[manual Wi-Fi outlet test](documentation/WIFI-OUTLET-TEST.md) for the bench.

## Spectator preview

```powershell
go -C backend run ./cmd/spectator
```

Open [the spectator dashboard](http://127.0.0.1:8082/) for simulated
grow-room readings and 24-hour trends. To show real ESP32 reports, start the
private dashboard with telemetry enabled, then give the spectator command
the private dashboard's loopback port. This example uses port 8083.

```powershell
go -C backend run ./cmd/spectator -telemetry-port 8083
```

The spectator server binds to loopback and serves the page, its embedded
assets, and `GET /api/spectator`. In live mode it reads the private receiver's
latest ESP32 report over loopback and publishes only its status, receipt time,
and five readings. EC is displayed in circuit units. Missing values are shown
as unavailable, and values are cleared when a report reaches the receiver's
20-second stale threshold. The live preview shows the latest report only.
Operator actions, camera images, and the live Tapo feed stay on their own
local services.

## Grow Camera

The dashboard includes an optional local Reolink live view, a daily photo
archive, and a side-by-side comparison by date. The normal simulator command
also runs without a camera. Follow the
[Grow Camera setup guide](documentation/GROW-CAMERA.md) when the camera arrives.
