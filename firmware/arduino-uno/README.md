# Arduino Uno relay controller

Imported without source changes from [arduino-four-relay-control](https://github.com/chall6753/arduino-four-relay-control).
Upstream commit: `4ca5c6859da372f6e95a5a05bd3f02d93a6191a5`.
Original path: `Practice_control_relays_from_arduino/Practice_control_relays_from_arduino.ino`.
SHA-256 of the imported sketch: `086bcdc6d3b54a47220eb3f5000eb7ba74631c91876bc95c416edf92428cc4c1`.

Build from the repository root: `./scripts/build-firmware.ps1 -Controller uno`.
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
