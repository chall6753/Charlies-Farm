# Architecture and operating boundaries

The monorepo keeps protocol, firmware, API schema, UI, and boundary tests together
so compatible changes can be reviewed and delivered as one unit.

```mermaid
flowchart LR
  sensors[Water and environmental sensors] --> esp[ESP32]
  esp <-->|UART protocol| uno[Arduino Uno outlet controller]
  esp -->|Authenticated telemetry| api[Local Go backend]
  api -->|Bounded requests polled by device| esp
  gateway[Authenticated operator gateway] <-->|Allowed routes| api
  ui[Operator dashboard] <-->|HTTPS| gateway
  camera[Local camera and archive] --> publisher[Spectator publisher]
  api -->|Selected readings| publisher
  publisher -->|HTTPS publication| public[Public Worker and storage]
  public --> visitors[Public spectator page]
```

## Components and contracts

- `backend/internal/sim` owns simulation models and simulated commands.
- `backend/internal/httpapi` owns API validation, telemetry state/history, and
  bounded device requests. `backend/api/openapi.json` is the dashboard contract.
- `backend/cmd/farm-access` limits operator routes and provides private/hosted
  authentication. Changes need authenticated and unauthenticated tests.
- `backend/cmd/spectator` projects telemetry and selected photos for publication.
  Public publication does not grant a path to operator commands.
- `firmware/shared` owns outlet framing, acknowledgments, and receiver/client rules.
  ESP32 and Uno adapters are tested together with simulated serial/time/GPIO.
- ESP32 build flags select diagnostics, telemetry, outlet tests, automation, or
  explicitly enabled dosing. Default diagnostics are distinct from operational firmware.
- `legacy-web` is historical reference, outside the new deployment path.

## Reliability requirements

Telemetry freshness, command expiration, duplicate handling, restart behavior,
partial pump delivery, and independent receiver run limits are explicit contracts.
Host tests cover software transitions. Wiring, relay polarity, pump/sensor
calibration, power loss, and watchdog behavior require evidence from the assembled
hardware before an operating release.

Internet loss must not become a new command. Automation/dosing changes need review
of time sources, stale data, arming, restart inhibition, and acknowledgments.
Software-reported state is not proof of physical output.

## Delivery boundary

CI tests source without farm credentials or physical access. Hosting deployment
and firmware upload remain separate operator actions. Future automated deployment
must use environment-scoped credentials and approval, record the deployed revision,
and define rollback. A Git revert does not roll back installed firmware or state.
