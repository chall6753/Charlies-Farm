# Grow Camera setup

## Tapo C210 live view on demand

Put the PC and C210 on the same local network. In the Tapo app, find the
camera's IPv4 address in Device Info and create a Camera Account under
**Settings → Advanced Settings → Camera Account**. Keep the credentials
for the local prompt. [TP-Link RTSP setup](https://www.tp-link.com/us/support/faq/2680/)

Extract the Windows release of [go2rtc](https://github.com/AlexxIT/go2rtc/releases/latest)
to `.local/grow-camera/go2rtc.exe`. From the repository root, run:

```powershell
.\scripts\start-simulator.ps1 -TapoCameraIP 192.168.4.35
```

Use the IP from the app. The launcher prompts once for the Camera Account,
then starts the dashboard and its local camera bridge. Open
[Grow Camera](http://127.0.0.1:8080/#grow-camera) and select **Open live view**.
Press **Ctrl+C** in the launcher window to stop both processes. Close any
previously started dashboard or go2rtc session first. The dashboard
controls remain simulated. This setup provides Tapo live view.

### Capture a Tapo test photo

Install a Windows build from the [FFmpeg downloads page](https://ffmpeg.org/download.html).
Place `ffmpeg.exe` in `.local/grow-camera/ffmpeg/` or on PATH. From
the repository root, run the one-photo capture and enter the Camera
Account at the local prompt.

```powershell
.\scripts\capture-tapo-photo.ps1 -CameraIP 192.168.4.35
```

The command captures one frame from the high-quality Tapo RTSP stream and
validates it as a JPEG. It uses the local date in America/Denver and saves
to `.local/grow-camera/photos` by default. The manual test can run outside
the normal capture window. An existing photo for today is kept. Use
`-CameraArchive` to select a different archive if needed.

Supply the same archive to the dashboard to view photos. You can add
`-TapoCameraIP` when you also want live view.

```powershell
.\scripts\start-simulator.ps1 -CameraArchive '.local/grow-camera/photos'
```

Grow Camera shows the first capture and offers date comparison when two
days are available. Capture runs independently of the live feed.

### Schedule Tapo photos in Windows

After a manual photo appears in Grow Camera, register a daily task from
the same Windows account. This example uses a 10:00 AM capture during
the 06:00–21:00 Mountain Time lights-on window.

```powershell
.\scripts\capture-tapo-photo.ps1 -CameraIP 192.168.4.35 -DailyAt 10:00 -LightsOn 06:00 -LightsOff 21:00
```

Enter the Camera Account locally. Windows encrypts the password for this
user and PC in the ignored `.local/grow-camera/daily-photo.clixml` file.
The task **Charlie's Farm Tapo Grow Photo** uses the same archive as
manual capture, unless you supply a different `-CameraArchive`.
Keep the PC awake and signed in at the capture time. A missed start can
run later when Windows is available. The capture program checks the
lights-on window and keeps any photo already saved for that day. The
dashboard and its live stream bridge can be closed.

## Reolink RLC-811WA setup

The camera runs on Wi-Fi after initial setup. You need an outlet within reach
of the included 12 V adapter and extension, a home router, and the Windows PC
that runs Charlie's Farm. The PC stores the daily JPEGs. A recorder, PoE
injector, and microSD card are optional for other uses. [Camera and box contents](https://reolink.com/us/product/rlc-811wa/)

## 1. Join your home Wi-Fi

1. Put the camera near the router. Attach its antennas, connect the included
   power adapter, and temporarily plug the camera's Ethernet cable into a LAN
   port on the router.
2. On a phone connected to your home Wi-Fi, open the Reolink app. Tap **+** and
   scan the camera's QR code, or select the camera under **LAN**. Create a device
   password, name the camera, and select your home Wi-Fi and enter its password.
   Keep the camera device username (typically `admin`) and device password
   handy for the Windows configuration. [Reolink first-time Wi-Fi setup](https://support.reolink.com/articles/360015776493-How-to-Initially-Set-up-Reolink-WiFi-Cameras-With-LAN-Port-and-without-Voice-Prompt/)
3. Unplug Ethernet from the camera and confirm live view still works in the
   app. Mount the camera at the grow tray, reconnect power, and check the feed
   there. Use the same home network for the camera and Windows PC. Guest Wi-Fi
   may block direct connections between them.
4. With the camera on Wi-Fi, open its **gear icon → Device Info** and record
   the IP address. If your router supports DHCP reservations, reserve that IP
   for the camera's Wi-Fi connection. Replace every example `192.168.1.80`
   below with the address you found. [Finding the camera IP](https://support.reolink.com/articles/360012078573-How-to-Find-the-IP-Address-of-Reolink-Devices-via-Reolink-App/)
5. In the app, open **gear icon → More Features → Advanced Network Settings →
   Server Settings**. Enable **RTSP** (default **554**) and **HTTP** (default
   **80**) or **HTTPS** (default **443**) for snapshots. In Reolink Client for
   Windows, use **Device Settings → Network → Advanced → Server Settings**.
   Keep these ports on your local network. [Reolink port settings](https://support.reolink.com/articles/900000621783-How-to-Configure-Reolink-Ports-Settings/)

## 2. Get live video working

Run the PowerShell commands in this guide from the Charlie's Farm repository
root, the folder containing `backend`, `dashboard`, and `scripts`.

1. Create a private setup folder and extract the Windows build from
   [go2rtc releases](https://github.com/AlexxIT/go2rtc/releases/latest) into it
   as `go2rtc.exe`. The repository ignores `.local`.

   ```powershell
   New-Item -ItemType Directory -Force .local\grow-camera
   ```

2. Save this as `.local/grow-camera/go2rtc.yaml`. Replace the IP and device
   credentials. Percent-encode special characters in the RTSP credentials,
   such as `@` as `%40` and `#` as `%23`.

   ```yaml
   app:
     modules: [api, ws, rtsp, mp4]
   api:
     listen: "127.0.0.1:1984"
   rtsp:
     listen: "127.0.0.1:8554"
   streams:
     grow: "rtsp://CAMERA_USER:CAMERA_PASSWORD@192.168.1.80:554/Preview_01_sub"
   ```

3. Start go2rtc and leave this PowerShell window running. Open the
   [local player](http://127.0.0.1:1984/stream.html?src=grow&mode=mse) on
   the Windows PC and confirm you can see the tray.
   [Reolink RTSP reference](https://support.reolink.com/articles/900000630706-Introduction-to-RTSP/)

   ```powershell
   .\.local\grow-camera\go2rtc.exe -config .\.local\grow-camera\go2rtc.yaml
   ```

## 3. Save and schedule the daily photo

1. Save the following as `.local/grow-camera/capture.json`. Use the camera's
   Wi-Fi IP and actual device credentials. Enter the original password as a
   JSON string here. Use an absolute archive path on a persistent NTFS drive.
   Use HTTP only on a trusted local network because it transmits credentials
   in clear text. For HTTPS, use an address matching the camera certificate
   and a certificate Windows trusts.

   ```json
   {
     "CameraURL": "http://192.168.1.80",
     "Username": "CAMERA_USER",
     "Password": "CAMERA_PASSWORD",
     "Directory": "C:/FarmData/grow-tray",
     "TimeZone": "America/Denver",
     "WindowStart": "10:00",
     "WindowEnd": "11:00"
   }
   ```

   Set a window completely inside your actual lights-on schedule and within
   one local calendar day. The job checks the schedule in this file. Keep the
   camera angle and zoom fixed so successive photos are comparable.

2. In a second PowerShell window, build the capture command. Run the second
   line during the configured window. On the first successful run, check
   for a `YYYY-MM-DD.jpg` in the archive and open it to check framing, focus,
   and lighting.

   ```powershell
   go -C backend build -o grow-capture.exe ./cmd/grow-capture
   .\backend\grow-capture.exe -config .\.local\grow-camera\capture.json
   ```

3. In **Windows Task Scheduler**, choose **Create Task** and name it
   **Charlie's Farm Grow Photo**.

   - In **Triggers → New**, choose **Daily** and start before the capture
     window. For the example 10:00–11:00 window, start at **9:55 AM**, repeat
     every **5 minutes** for **2 hours**, and leave the trigger enabled.
     Adjust those times to cover your own window.
   - In **Actions → New**, choose **Start a program**. Set **Program/script**
     to the full path to `backend\grow-capture.exe`. In **Add arguments** enter
     `-config "FULL_PATH_TO_CAPTURE_JSON"` using the full path to your
     private JSON file. Use a Windows account that can read the file and
     write to the archive.
   - Keep the PC awake during the window. The next trigger retries if a capture
     fails. Once today's photo exists, later runs skip it. You can use **Run**
     in Task Scheduler to test the action during the window.

## 4. Open the Grow Camera panel

Start the dashboard with the same archive directory you used in
`capture.json`. Keep go2rtc running for live view.

```powershell
.\scripts\start-simulator.ps1 -CameraArchive 'C:/FarmData/grow-tray' -CameraLive
```

Open [Charlie's Farm](http://127.0.0.1:8080/#grow-camera) on that PC and select
**Open live view**. The first daily photo appears after capture. Once two
dates are available, the panel shows them side by side and lets you select
earlier dates. Task Scheduler can capture with the dashboard and go2rtc closed.
Back up the archive directory to keep the growth record.

## Troubleshooting

- **The app loses the feed when Ethernet is unplugged.** Reconnect Ethernet
  temporarily and re-enter the Wi-Fi password. Confirm Wi-Fi near the router
  before testing at the tray.
- **The app works but go2rtc is blank.** On the PC run
  `Test-NetConnection 192.168.1.80 -Port 554` with the camera's Wi-Fi IP. If
  the port is reachable, check the RTSP credentials and the go2rtc console.
- **Video works but the photo is missing.** Run the capture command during
  the configured window. Check the snapshot port, URL, device credentials,
  TLS trust if using HTTPS, and permissions for the archive directory.
  [Reolink JPEG capture reference](https://support.reolink.com/articles/360007011233-How-to-Capture-Live-JPEG-Image-of-Reolink-Cameras-via-Web-Browsers/)

## Live view on the private admin dashboard

Start the camera bridge on the farm PC without launching another dashboard.

```powershell
.\scripts\start-tapo-admin-view.ps1 -Background
```

The launcher uses the Windows-protected camera account already saved for daily
capture. To enter a separate Camera Account instead, add `-CameraIP <address>`.
Skip `-Background` to keep the launcher attached to PowerShell with Ctrl+C
available to stop it. On the farm laptop, the **Charlie's Farm Tapo Admin
Bridge** scheduled task starts the bridge at Windows sign-in. It uses the same
Windows account as the daily photo task. The bridge waits for a viewer before
connecting to the camera.

After signing in to the admin dashboard, choose **Grow Camera** and **Open
live view**. The viewer requests live video when it opens and closes the
connection when you close it. The admin gateway forwards only the fixed,
video-only stream from the loopback bridge. The public spectator page
continues to use the daily photo.
