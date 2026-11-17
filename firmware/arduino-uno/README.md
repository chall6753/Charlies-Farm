# Arduino Uno relay controller

Imported without source changes from [arduino-four-relay-control](https://github.com/chall6753/arduino-four-relay-control).
Upstream commit: `4ca5c6859da372f6e95a5a05bd3f02d93a6191a5`.
Original path: `Practice_control_relays_from_arduino/Practice_control_relays_from_arduino.ino`.
SHA-256 of the imported sketch: `086bcdc6d3b54a47220eb3f5000eb7ba74631c91876bc95c416edf92428cc4c1`.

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
biasing, ESP32-to-Uno connections, relay polarity and appliance assignments
are unverified. This sketch has no communications watchdog or explicit
startup inactive level. The code has not been confirmed as the installed
Uno firmware. ESP32 diagnostics cannot disable this separate controller.
Keep switched loads and dosing motor power isolated before future testing.
No upload is authorized by a successful build.

Manual relay test (compile only): `.\scripts\build-firmware.ps1 -Controller uno -Environment relay-test`
This is a separate actuator-test image, not the default. See [manual test instructions](../../documentation/RELAY-TEST.txt).
