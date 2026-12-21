# Local automation commissioning

The matched `automation-link` firmware starts disarmed and leaves automatic
dosing disabled. It uses the existing harness and Uno USB-bridge jumper. The
ESP32 sends sensor telemetry over Wi-Fi. With the existing signed outlet broker
configured, the private dashboard's Wi-Fi outlet page offers Enable automation,
Pause automation, and the Uno's acknowledged outlet commands. Wi-Fi and the
dashboard can go offline while local sensor and clock rules keep running.
The dashboard marks the controller offline when reports stop.

| Outlet | Rule after the operator arms the controller |
|---|---|
| 1 · Water heater | On at or below 18 °C water temperature. Off at or above 20 °C or when the water reading becomes unavailable. |
| 2 · Grow light | The default window is 6:00 AM to 9:00 PM Mountain time. Saved rules override it. The controller commands OFF outside the window or when the clock is invalid. The normally closed contact can supply power during reset or if the relay loses power. |
| 3 · Reserved empty | Excluded from automatic control. |
| 4 · Fan | On at 26 °C air temperature or 75% relative humidity. Once on, the respective requests clear at 24 °C and 65% RH. Stale or missing readings clear their own requests. |

The automatic outlet 2 mapping requires matching Uno and ESP32 firmware plus
the updated backend and private dashboard. Keep the existing normally closed
contact polarity. The Uno drives D8 HIGH for ON and LOW for OFF.

**Open hardware check, December 19, 2026.** The ESP32 applied a temporary
9:00 AM cutoff and the Uno acknowledged OFF for outlet 2. The operator
observed that the lamp stayed on. The cause remains unknown. Verify physical
switching independently before relying on the schedule. An acknowledgment
reports the command only.

The heater and fan thresholds come from the previously simulated settings.
Before arming with mains powered, verify the reservoir level, circulation,
heater thermostat and actual local clock time. The RTC stores local time and
does not adjust itself for daylight-saving changes.

## Build and test locally

```powershell
.\scripts\build-firmware.ps1 -Controller uno -Environment automation-link
.\scripts\build-firmware.ps1 -Controller esp32 -Environment automation-link
.\scripts\test-outlet-link.ps1
.\scripts\test-esp32-logic.ps1
```

Flash and commission with the outlet box unplugged and dosing motor power
disconnected. On the Uno, disconnect the external D0/D1 signals and remove
the bridge jumper for programming. Power down before restoring them.
Use ESP32 USB at 115200 baud for the following commands.

| Command | Result |
|---|---|
| `STATUS` | Show arm state, requested outlet mask, Uno acknowledgment and local clock. |
| `AUTO ARM` | Start a new all-off handshake and apply current demand after the Uno acknowledges. |
| `STOP` | Disarm and request all outlets off. |
| `CHECK PUMPS` | Read identity, startup volume and idle status for A at `0x04`, B at `0x03`, and pH Down at `0x01`. No pump motor commands are issued. |
| `CLOCK YYYYMMDDhhmmss` | While disarmed, set the DS3231 to local 24-hour time and verify its readback. |
| `TEST 1` / `TEST 4` | While disarmed, request one three-second heater or fan outlet pulse after an all-off handshake. |

The ESP32 refreshes the automatic demand every 700 ms when the link is healthy.
The Uno drops automatic demand when its 2.5-second lease expires, independently
of the 1.5-second UART watchdog. A duplicate, heartbeat, or expired session
cannot renew that lease. A reset or link fault requires a new operator arm.
The USB and Wi-Fi manual test builds retain their existing bounded behavior.

Configure the device listener, private loopback dashboard, and separate outlet
key as in [Manual Wi-Fi outlet test](WIFI-OUTLET-TEST.md). Use the
`automation-link` ESP32 build with those settings. The same dashboard link at
`/?view=wifi-outlets` switches to automation controls after a signed controller
report. A queued enable expires after two seconds and is dispatched once.
Pause is retried within the command window until the ESP32 confirms disarming.
Use USB `STOP` if Wi-Fi is unavailable. The spectator process has no control
route.

Before the remap, the November 29 logic-only Wi-Fi check confirmed Enable, the Uno's outlet 3
command during the lights-on window, and Pause. After disconnecting USB power,
the RTC returned an invalid time and had to be set again.

## Clock recovery

The farm PC includes signed Mountain wall time in its existing device poll
reply. The ESP32 verifies the signature and the poll's fresh nonce before using
the time. It checks for an update every 15 seconds and corrects the DS3231
when the chip lost time or differs by more than two seconds. The farm PC's
system clock is the time source, including daylight-saving changes.

After a network interruption, the ESP32 can keep time from its monotonic
clock for up to four hours and fall back to a valid DS3231. With both sources
unavailable, the controller commands the light off. The DS3231 stores local wall time and
needs a new update after a daylight-saving change if the farm is offline.
Clock recovery leaves automation disarmed after an ESP32 restart.

With relay mains and dosing motor power disconnected, boot the ESP32 and
look for `Schedule clock source=authenticated Wi-Fi` on USB. With both
boards still on logic power, verify the dashboard changes from an invalid
clock to paused. Disconnect ESP32 power completely and repeat to confirm
recovery. To check the RTC backup separately, temporarily make the time
broker unavailable, power-cycle the board, and look for RTC time on USB.
A lost Wi-Fi connection does not cancel an already running local session,
but the dashboard cannot send Pause while the device is offline.

On November 29, authenticated Wi-Fi recovered the clock on the actual ESP32
and the dashboard returned to Paused. A separate logic-only restart with the
broker offline reported no valid RTC time after a replacement battery was
installed. The broker was restored and live telemetry resumed.
After the RTC connection was corrected, the same broker-offline restart
reported valid Mountain time from the RTC. A separate cold-start test after
both boards lost USB power also returned the correct Mountain time from the
RTC with the broker offline, verifying the coin-cell backup.

## Before dosing can run

The ESP32 application leaves dosing disabled and reports recommendations every
five minutes. The NFT lettuce profile uses 1,300 µS/cm for EC, flags pH at or
below 5.5 for attention, and recommends pH Down at 6.2 or higher.

The dosing model and journal support a paired correction of 1 mL each of A
and B, or a separate 1 mL correction from pH Down. After the correction
finishes, the model waits five minutes and requires a new reading before
either type of correction can start. An uncertain outcome requires review.
The opt-in `production-dosing` image has no daily volume cap. It keeps the
most recent 64 journal records and stops on an uncertain delivery. The
regular `automation-link` image remains preview-only.

If flow and reservoir-level switches are available, the production build
can use two dry contacts that close to logic ground only in the safe state.
Set `FARM_DOSING_FLOW_OK_GPIO` and `FARM_DOSING_LEVEL_OK_GPIO` in the
ignored `firmware/esp32/include/dosing_config.h`. Supported inputs are
unused GPIO 23, 25, 32, or 33. The internal pull-ups read a disconnected
wire as unsafe. Without switches, check circulation and probe submersion
before arming and keep them in operation.

Use `DOSE INIT` over USB while paused to initialize a missing operational
journal. `DOSE ARM` requires established outlet automation and safe states
from both inputs when configured. It checks the first fresh correction after five minutes. If pH is
low, report attention and hold dosing. If both EC and pH call for correction,
do the nutrient pair first and re-read after mixing.
After a confirmed nutrient pair, wait five minutes for mixing and fresh readings.
If EC is still below the configured threshold and the other dosing conditions pass, dispense
1 mL each of A and B again, even if EC was flat or fell. After a pH Down dose,
wait five minutes and evaluate fresh readings against the configured thresholds.
The controller can repeat a 1 mL pH Down dose if pH is still high and nutrients are not due. Flow and level still depend on the
operator's verification when switches are absent.

An isolated EC dropout holds new dispense commands and lets the ESP32 check
pumps it already commanded. When all commanded doses in the correction
are confirmed complete, **Waiting for EC** holds dosing until the five-minute
mixing interval has elapsed and fresh readings are available for the next threshold check.
If EC drops before the second nutrient pump starts, the ESP32 skips that
pump and requires review of the incomplete pair. Missing pump confirmation
also requires review.

The farm backend and admin dashboard should be updated before flashing firmware
that reports **Waiting for EC**. Older backend builds reject that status.

`DOSE STATUS` shows dosing and journal state. `DOSE STOP` disarms locally.
The signed-in dashboard can arm dosing after outlet automation is running,
the controller reports fresh readings and a ready journal, and the operator
confirms circulation, submerged probes and tubing. The command expires if
the controller is unavailable and is dispatched once. The admin Pause
button also disarms dosing. A flow or level interruption,
lost outlet link, or uncertain pump response disarms dosing. Only USB
`DOSE REVIEW` while paused can clear an uncertain delivery after all
pumps report idle. A reboot always requires a new dosing arm.

## Wi-Fi rule editing

Open Rules in the signed-in admin dashboard to set the heater and fan thresholds,
low EC and pH thresholds, and the Mountain-time light window. The light window
may cross midnight. Save stores the complete configuration in
`controller-settings/rules-v1.json` under the telemetry history directory.
Concurrent edits from an older form require reloading.

An ESP32 running the Wi-Fi rules firmware checks for settings in its signed
outlet polls. It validates and saves changes to NVS between dose operations
and reports the applied values back to the farm PC. The dashboard distinguishes
a pending save from a recent matching report. Older firmware continues using
its installed rules until the USB update. A settings save never arms dosing.

## Saved ESP32 sensor trends

Pass `-telemetry-history <directory>` alongside `-telemetry-listen` when
starting the farm dashboard server. The server saves the first valid ESP32
report in each UTC minute to a daily JSON Lines file in that directory.
Missing sensor values stay null. Fixture readings are excluded.

The signed-in admin chart loads the last 24 hours from these files, including
after a server restart. The receiver accepts new reports while the chart is
closed. The files remain on the farm PC and can be copied to a replacement
server. Start the replacement with the same flag pointing to the copied
directory. The public dashboard does not expose the archive.
