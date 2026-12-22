# Manual Wi-Fi outlet test

The private dashboard has a Wi-Fi outlet test page at `/?view=wifi-outlets`.
The manual bench build offers a three-second pulse for the water heater on
outlet 1, reserved outlet 3, or the fan on 4. Keep outlet 2 empty during
bench tests. Manual Wi-Fi pulses exclude it. The separate
[automation build](LOCAL-AUTOMATION.md) assigns the grow light to outlet 2.
Use the same Uno `outlet-link` build already verified at the bench.
Automatic schedules and dosing remain disabled.

## Enable the local bench setup

- On the farm PC, choose a dedicated random shared key of at least 32
  characters. Give the Go process that key as `FARM_OUTLET_KEY`. Keep it
  separate from the existing telemetry token.
- For ESP32, copy `firmware/esp32/include/wifi_outlet_config.example.h` to
  `wifi_outlet_config.h` in the same directory. Set `FARM_OUTLET_KEY` to
  the same key and `FARM_OUTLET_URL` to
  `http://<farm-PC-LAN-IP>:<device-port>/api/v1/outlet-link`. Retain the
  ESP32's existing Wi-Fi and telemetry settings. The local header is Git-ignored.
- Build the dashboard and start the Go process with its usual telemetry
  configuration plus `-wifi-outlet-test`. The operator server stays on
  loopback. The device receiver should listen on the farm LAN interface.
- Build the ESP32 with the opt-in environment. This command only compiles.

  ```powershell
  .\scripts\build-firmware.ps1 -Controller esp32 -Environment wifi-outlet-link
  ```

Commission this build with mains and dosing pump motor power disconnected
first. Confirm the originally tested shared level converter and Uno USB
bridge jumper are still in place. Use the local operator page to watch the
device come online and confirm a single relay LED responds. Verify Stop and
loss of the command path with the relay box still unplugged.

## November 29 bench results

The Uno acknowledged pulses on outlets 1, 3, and 4, and the operator saw
the corresponding LEDs respond after reseating the modular relay connector.
One outlet 1 attempt was marked interrupted after its ON acknowledgment.
The monitored repeat finished with no link fault.

During a separate outlet 4 pulse, the private command service was stopped
after the Uno acknowledged ON. The ESP32 reported that the link stopped
before the normal three-second deadline, and the operator saw IN2 go out.
The pulse stayed off when the service returned. Sensor telemetry resumed.

The relay LEDs were used for the command-service loss check. The operator
also reported moving a grow light between outlets 1, 3, and 4 and confirming
that each switched it. The three assigned appliances passed earlier powered
USB tests. Dosing pump motor power stayed disconnected.

## Command and acknowledgment behavior

The authenticated ESP32 polls the Go broker over the farm LAN. Polls and
replies use distinct HMAC-SHA256 domains and each reply includes the poll's
fresh nonce. Keep the device listener and operator listener off any public
tunnel. The public spectator process has no outlet command route.

The broker holds one in-memory job. A queued pulse expires after two seconds
and its start is issued once. A lost reply, disconnected Uno, or process
restart requires a new operator request. The ESP32 stops a pulse when it has
gone 1.5 seconds without fresh permission. The Uno also enforces its own UART
timeout and the three-second run limit. Stop on the dashboard revokes
permission. The ESP32 USB console still accepts STOP and STATUS in this build.
Use the standard `outlet-link` build for USB-only test commands.

The page separates queued, sent, and Uno-acknowledged status. Acknowledgment
indicates commanded state. Confirm the relay or appliance response separately.
Stop requested indicates revocation, while Pulse ended means the ESP32
reported that the bounded run reached its end following an ON acknowledgment.

The Go broker tests use simulated device polls. The host firmware tests
exercise the ESP32 and Uno policies with fake time and an in-memory UART.

```powershell
go -C backend test ./...
.\scripts\test-outlet-link.ps1
```
