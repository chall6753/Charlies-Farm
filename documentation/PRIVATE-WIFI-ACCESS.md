# Private Wi-Fi dashboard

The farm PC serves the operator dashboard at
`https://192.168.4.34:8443/?view=wifi-outlets`. Connect the phone or other
computer to the farm Wi-Fi. The gateway serves live device telemetry and the
heater, light, and fan automation controls. Dosing, camera, and simulator
command routes are unavailable through this gateway.

The sign-in name is `farm`. Read the generated password locally from
`.local/private-wifi-access/password.txt`. Copy only the trust certificate
(`farm-wifi-root.cer`) to a computer or Android phone you control. For an
iPhone, copy and install `farm-wifi.mobileconfig`, then enable trust for
**Charlie's Farm Wi-Fi Root** in **Settings → General → About → Certificate
Trust Settings**. Use the gateway address once the browser trusts the
certificate.

The gateway accepts connections only on the specified Wi-Fi address and from
its local subnet. The Windows Firewall rule is scoped to the gateway binary,
interface, address, and port. The existing operator dashboard and ESP32
device listener keep their current ports.

## Restart the gateway

From the repository root, with the operator dashboard already running on port
8083, run:

```powershell
.\.local\farm-access.exe -listen 192.168.4.34:8443 -subnet 192.168.4.0/22 -config .\.local\private-wifi-access
```

The HTTPS certificate is tied to the farm PC's current Wi-Fi address and
expires one year after creation. Initial setup uses the same command with
`-init` in a new configuration directory. Keep the server key and password
on the farm PC.
