# Hosted spectator dashboard and admin sign-in

The public Worker serves the five approved ESP32 readings, the report time,
a read-only map of active plantings, two comparison photos when available,
and a time-lapse on demand. The farm PC sends copies over HTTPS after
re-encoding the images to remove metadata. The default comparison uses the latest
capture and the most recent one at least seven days older, or the oldest
available capture for a shorter archive. The public host clears stale
readings and keeps the photos available. The public service has no
connection to the command interface.

The Grow journal shows dated photos side by side, stacked on small screens.
Flip alternates the two photos in place. Select either one to enlarge it.
The 7-day and 14-day choices use the nearest earlier capture to the target
date, measured from the latest photo. Since planting starts with the first
available photo on or after the oldest active planting. Custom date lists
available earlier captures. The journal shows the actual gap between photos.
Historical choices reuse the same 640 × 360 frames as Watch time-lapse.

Admin sign-in opens a separate HTTPS hostname where the farm gateway checks
the admin password and a six-digit authenticator code.
The Overview shows live readings, saved trends, outlet commands, and dosing
status together. Outlet controls handles Enable, Pause, and Arm dosing. Arming dosing
requires the operator to confirm circulation and submerged probes. Commands
expire under the existing local broker rules. The ESP32 runs its rules
locally during an internet outage. The signed-in Grow Camera page can open
the live Tapo feed when the local camera bridge is running. See
[GROW-CAMERA.md](GROW-CAMERA.md) for the bridge launcher.

## Hosted admin request budget

The HTTPS dashboard polls only while visible. It refreshes on return and
stops when the session expires. Reload tabs after updating the dashboard
so they use the new timers. The local HTTP dashboard keeps its faster
foreground intervals. Device polling and alert delivery run independently.

| Hosted page | Idle read intervals | Approximate requests per visible tab per day |
|---|---|---:|
| Overview | Sensors 10 s, automation 15 s, dosing and pumps each 60 s, history 5 min | 19,008 |
| Outlet controls | Status 10 s | 10,080 |
| Rules | Settings 30 s | 4,320 |

Estimates include a session check every minute. They exclude page loads,
tab switches, camera use, commands and the public site. After a command or
rule save the dashboard checks status every half second for up to eight
seconds. Only reads repeat. The device broker still validates commands
against its own fresh controller state.

## Public request budget

The laptop publishes fresh readings every 30 seconds (up to 2,880 routine
uploads per day). This leaves time to retry a missed upload before the
Worker marks the last report stale at 90 seconds. The daily photo schedule
is independent of this interval.

Each visible public tab requests a snapshot once a minute and refreshes
when it returns to the foreground. The report age and 90-second expiry
update locally between requests. Opening a chart loads the last 24 hours
and limits history reads to once every five minutes. Allow about 1,440
snapshot reads and up to 288 chart reads per continuously visible tab
per day, plus page loads, photos, and returns to the foreground.

The Windows publisher executable controls upload timing. Deploy the
public Worker assets separately to change browser timing. Reload existing
tabs after deployment. Compare per-Worker totals in Cloudflare with the
[account limits](https://developers.cloudflare.com/workers/platform/limits/).

## Grow tracker

Open **Grow tracker** in the admin dashboard (`/?view=grows`). Facing the
tent, row 1 is the back row and row 3 is nearest. The empty map starts at
5, 6 and 5 slots, numbered left to right. Edit rows to adjust the counts.
Select any set of empty slots to plant one variety on a common date. Each
slot then has its own record. Set days to harvest using your seed packet
or experience. The editable 45-day starting value is only an estimate.

Choose a plant to see its age, target harvest date and private journal.
Log heads, leaves or bunches with an optional weight in grams. Leave
**Final harvest** unchecked to continue growing. A final harvest or
**Clear slot** frees the hole while retaining its history. Past plantings
can still display their photos and readings. Editing a slot corrects its
recorded position for the full planting period.

To erase a mistaken entry, select it on the map or under **Past plantings**.
Choose **Delete planting**, check the variety, slot and planting date, then
choose **Delete permanently**. If the plant has harvests, first confirm that
they should be deleted from the totals too. This erases the selected record
and its notes from the journal. Other plantings, shared photos and readings
stay intact. Use **Clear slot** to keep a record of a plant you removed.

The operator reads and updates `/api/v1/grows` on demand. The simulator
stores `grow-tracker.json` under `-telemetry-history`. Backup and restore
include this file. Revisions reject conflicting edits. A selected plant
loads shared daily conditions from minute samples grouped by Mountain
calendar date and links whole-tent JPEGs under `-camera-archive` for that
date range. Missing readings stay missing. A planting does not operate
the controller, change thresholds or schedule a photo.

Deploy both Worker scripts, the dashboard, operator, gateway and publisher
together. The Windows launchers supply the photo and journal directories.
On the public dashboard, **Growing now** shows the current row sizes and
empty positions. Each active slot shows progress toward estimated harvest.
Select a plant to see its variety, planting date, age in farm calendar days,
estimated harvest date and days remaining. Progress divides age by the
plant's estimated growing period. It stops at 100% and reports any days
past the estimate. Actual maturity can vary. The map and navigation link
stay hidden when the tent is empty or readings are stale.

The publisher reads `-grow-archive` and sends the allowlisted `tent` rows
in the existing snapshot. The Worker rebuilds each slot, derives counts
for older tabs and accepts counts from older publishers. No extra requests
or D1 tables are needed. Notes, IDs, completed plantings, harvest logs and
archive links stay private. For a map-only update, deploy the public Worker
and its assets before updating the publisher. A publisher without planting
dates still shows the map without progress bars. An older counts-only
publisher displays the row summary.

## Growth time-lapse

Select an active plant under **Growing now** and choose **Watch time-lapse**.
The button appears with at least two available frames since planting.
Each frame shows the whole tent. Pause, drag the date slider, zoom or replay
without another download. Missing dates are skipped. Reduced-motion visitors
start paused.

The publisher automatically includes dated daily JPEGs from the earliest
active planting through today. The public grid includes the entire window,
even when playback starts later for a younger plant. Keep the camera pointed
only at the tent. Visible timestamps and anything in view remain visible.
For more than 48 captures, the publisher samples evenly and keeps both ends.
It rebuilds on startup and when the selected dates change. The first playback
downloads one JPEG of at most 1.5 MB. The existing snapshot carries the dates.
No additional polling, D1 migration or archive browsing route is needed.
The Worker serves the grid only for a matching, current snapshot.

## Hosting setup

1. Configure the account's free `workers.dev` subdomain. Create a D1 database
   named `charlies-farm-public`, add its ID to your local copy of
   `hosting/cloudflare/wrangler.jsonc`, and apply its migrations.
2. Deploy the dedicated admin Worker on its own free hostname. Set its
   `LOCAL_ADMIN` variable to the boolean `true` and connect its
   `FARM_OPERATOR` VPC Service binding to a private Cloudflare Tunnel for
   `http://127.0.0.1:8483`. Workers VPC is free during its beta. Keep the
   admin preview URLs disabled. Cloudflare Access can be used as an
   alternative sign-in provider when its account setup is available.
3. Generate the hosted admin password and authenticator key once. Run the
   gateway on the farm PC with that private credentials file. Add the setup
   key to your authenticator as a time-based, six-digit code under
   **Charlie's Farm**, then use the password and current code at sign-in.

   ```powershell
   go -C backend run ./cmd/farm-access -init-admin -admin-config ../.local/private-wifi-access/hosted-admin.json
   go -C backend run ./cmd/farm-access -listen 127.0.0.1:8483 -operator 127.0.0.1:8083 -access-host charlies-farm-admin.your-account.workers.dev -admin-config ../.local/private-wifi-access/hosted-admin.json
   ```

4. Deploy the Worker using `hosting/cloudflare/wrangler.jsonc`. Set its
   `ADMIN_URL` variable to the protected admin URL and configure a generated
   `FARM_PUBLISH_TOKEN` secret of at least 32 characters. Use a separate
   value from the device credentials.
5. Set the same publisher secret in the farm PC process environment. Run
   the publisher from the repository root after verifying the daily camera
   excludes anything private that visitors should not see.

   ```powershell
   go -C backend run ./cmd/spectator -telemetry-port 8083 -publish-url https://farm.example.com -photo-archive ../.local/grow-camera/photos
   ```

Verify the public page from a signed-out browser, then verify the admin sign-in
from a phone on cellular data. Confirm a signed-out request cannot reach the
controls, and test Enable and Pause with relay mains and dosing motors
disconnected before relying on remote operation.

## Farm laptop startup

The **Charlie's Farm Hosted Admin** Windows task starts at sign-in. It runs
`scripts/start-hosted-admin.ps1` with the existing ESP32 listener address
and Cloudflare connector path. The launcher restarts the telemetry server,
admin gateway, or tunnel individually if a process exits. The tunnel token
is encrypted for this Windows user in `.local/admin-tunnel-token.dpapi`.
The independent Tapo task starts its bridge. Live video connects when a
signed-in viewer opens it.

The **Charlie's Farm Public Publisher** task also starts at Windows sign-in.
It runs `scripts/start-public-publisher.ps1` using the configured Cloudflare
origin and existing local publishing credential. The publisher retries while
it waits for the farm server or connectivity. The task restarts the launcher
if the publisher exits, and its log is `.local/public-publisher-sign-in.log`.
