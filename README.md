# Charlie's Farm

A hydroponics monitoring and control project with ESP32 and Arduino Uno
firmware, a Go backend, a React/TypeScript operator dashboard, and a separate
public spectator dashboard.

**Status: development and hardware commissioning.** The simulator runs without
equipment. Live telemetry, outlet automation, camera capture, and an opt-in dosing
build also exist; configuration and commissioning requirements are separate.
A successful build or simulated test does not establish physical operating readiness.

## Try the simulator

Install Go 1.26.4 and Node.js 24.14.0, then from a fresh checkout:

```sh
git clone https://github.com/chall6753/Charlies-Farm.git
cd Charlies-Farm/dashboard
npm ci
npm run build
cd ..
go -C backend run ./cmd/simulator -port 8080 -web ../dashboard/dist
```

Open [localhost:8080](http://127.0.0.1:8080). Ctrl+C stops the process.
This command uses simulated readings and commands; no device or camera setup is
required. On Windows, `./scripts/start-simulator.ps1` provides the same starting
point. See [development setup](documentation/DEVELOPMENT.md) for tests and firmware.

## Capabilities

| Component | Purpose | Boundary |
| --- | --- | --- |
| Simulator and operator UI | Sensor displays, dosing previews, pump calibration, history | Quick start uses simulated state |
| ESP32 | Sensors, telemetry, optional automation and dosing | Build selection, private configuration, and arming determine behavior |
| Arduino Uno | Outlet protocol, bounded commands, communication expiry | Wiring/polarity and reset behavior require commissioning |
| Spectator | Public readings and selected grow photos | Separate projection; no operator command API |
| Operator gateway | Authenticated private/hosted access | Separate credentials and deployment configuration |
| Camera capture | Optional local live view and photo archive | Requires a configured camera and local bridge |

See [architecture](documentation/ARCHITECTURE.md),
[local automation](documentation/LOCAL-AUTOMATION.md), and
[hosting instructions](documentation/PUBLIC-DASHBOARD.md).

## Repository map

- `backend/`: Go services, simulator, HTTP API, and tests.
- `dashboard/`: React UI, generated OpenAPI types, and Playwright tests.
- `firmware/esp32/`, `firmware/arduino-uno/`, `firmware/shared/`: controller builds and host tests.
- `hosting/cloudflare/`: public/admin Workers, tests, and placeholder deployment configuration.
- `scripts/`: build, test, camera, and service helpers.
- `documentation/`: setup, operating procedures, wiring, and historical bench records.
- `legacy-web/`: historical PHP application; outside the supported quick start.

## Build and validation

The [CI workflow](.github/workflows/ci.yml) checks backend race tests/static
analysis, hosting boundaries, dashboard/API consistency, browser behavior,
firmware host logic, all declared firmware builds, and secrets. It never deploys
hosting resources or uploads firmware. See [development setup](documentation/DEVELOPMENT.md)
for local commands and [delivery plan](documentation/DELIVERY-PLAN.md) for release criteria.

With PlatformIO installed, firmware defaults to diagnostics:

```powershell
./scripts/build-firmware.ps1
./scripts/build-firmware.ps1 -Controller all
```

These commands compile only. Select the correct board, configuration, and
commissioning procedure before any separately authorized hardware operation.

## Documentation and contribution

- [Development and configuration](documentation/DEVELOPMENT.md)
- [Architecture](documentation/ARCHITECTURE.md)
- [Wiring and confirmed outlet map](documentation/wiring-map.html)
- [Camera guide](documentation/GROW-CAMERA.md)
- [Firmware diagnostic procedure](documentation/DIAGNOSTICS.txt)
- [Contribution and review guidance](CONTRIBUTING.md)
- [Security reporting](SECURITY.md)

Historical documents and bench records describe observations at their recorded
dates, not the currently installed firmware. Source and build configuration define
the available software; hardware evidence must identify the exact revision tested.

## Licensing

No project-wide license has been selected yet. Public GitHub availability does
not grant an open-source license. Imported code retains its provenance and any
upstream terms; see the [Uno provenance record](firmware/arduino-uno/README.md).
License selection and third-party attribution review are tracked in the delivery plan.
