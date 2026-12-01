# Arduino Uno relay controller

Imported with executable behavior preserved from [arduino-four-relay-control](https://github.com/chall6753/arduino-four-relay-control).
Upstream commit: `4ca5c6859da372f6e95a5a05bd3f02d93a6191a5`.
Original path: `Practice_control_relays_from_arduino/Practice_control_relays_from_arduino.ino`.
SHA-256 of the original upstream sketch before explanatory comments were added: `086bcdc6d3b54a47220eb3f5000eb7ba74631c91876bc95c416edf92428cc4c1`.

Build diagnostics: `./scripts/build-firmware.ps1 -Controller uno`.
Build the preserved relay sketch: `./scripts/build-firmware.ps1 -Controller uno -Environment uno`.
The `diagnostic` environment is now the default. Explicit source filters keep
it separate from the original sketch. Diagnostics leave D4-D11 as plain inputs
and report D4-D7 at 9600 baud with sampled change counts. No pull-ups or relay
commands are enabled. See [instructions](../../documentation/DIAGNOSTICS.txt).

## Original relay sketch (normal build only)
This project targets Arduino Uno / ATmega328P using Atmel AVR 5.1.0 and the
Arduino framework. No third-party libraries are needed. PlatformIO converts
the preserved `.ino` sketch during compilation. Serial logging is 9600 baud.
Board configuration reference: https://docs.platformio.org/en/latest/boards/atmelavr/uno.html

| Input | Output |
|---|---|
| D4 | D8 |
| D5 | D9 |
| D6 | D10 |
| D7 | D11 |

Each output copies the input HIGH/LOW state, followed by a 3000 ms delay
after all four channels. This is the original actuator firmware, not a
diagnostic mode. Plain INPUT pins do not enable internal pull-ups. External
biasing and complete ESP32 board identification still need verification.
The confirmed outlet map below applies to the new manual-control build;
the preserved original sketch has no per-outlet semantics or timeout protection. This sketch has no communications watchdog or explicit
startup inactive level. The code has not been confirmed as the installed
Uno firmware. ESP32 diagnostics cannot disable this separate controller.
Keep switched loads and dosing motor power isolated before future testing.
No upload is authorized by a successful build.

Manual relay test (compile only): `.\scripts\build-firmware.ps1 -Controller uno -Environment relay-test`
This is a separate actuator-test image, not the default. See [manual test instructions](../../documentation/RELAY-TEST.txt).

## Per-outlet manual control v2 (built locally; not uploaded)

The explicit `relay-test` environment now uses the confirmed map:

| Outlet | Pin | Channel | ON | OFF |
|---|---|---|---|---|
| 1 | D11 | SSR CH2 | LOW | HIGH |
| 2 | D8 | Mechanical IN1, NC | HIGH | LOW |
| 3 | D10 | SSR CH1 | LOW | HIGH |
| 4 | D9 | Mechanical IN2, NO | LOW | HIGH |

At 115200 baud, `ARM` authorizes one `ON n` (30-second maximum) or `TEST n`
(three seconds). `OFF n`, `ALL OFF`, `STOP` and `STATUS` need no arming.
One outlet at a time; stop before arming another. Status describes commands,
not physical feedback. See [full protocol](../../documentation/RELAY-TEST.txt).

Startup commands D8 LOW and D9–D11 HIGH, after preloading all OFF latches.
This energizes the NC relay coil to turn outlet 2 off. Reset/bootloader or loss
of coil power can still energize outlet 2 if mains is present. Per-outlet OFF
is not mains isolation. The original `uno` build remains a historical input
mirror and should not be treated as the updated controller.

The last uploaded image still uses the old global-polarity commands. The local
v2 build is not deployed, and the old serial helper is incompatible with v2.

## UART outlet receiver (local, not uploaded)

The explicit `outlet-link` environment accepts the new ESP32 machine protocol
on D0/D1 at 9600 baud. It shares the confirmed map with `relay-test`, enforces
one timed outlet and communication expiry, and does not mirror D4–D7.
Default diagnostics and the historical sketch remain separate.
See [protocol and commissioning limits](../../documentation/OUTLET-LINK.txt).
Run `./scripts/test-outlet-link.ps1` from the repository root for host simulations.
