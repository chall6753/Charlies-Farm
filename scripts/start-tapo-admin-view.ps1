<#
.SYNOPSIS
Start the local Tapo bridge for the private admin dashboard.
.DESCRIPTION
Uses this Windows account's saved daily-capture camera account by default,
or prompts once when a camera IP is supplied. The bridge requests video
when a viewer opens it. Ctrl+C stops an attached bridge. Use -Background
to keep it available for the admin dashboard after PowerShell closes.
#>
[CmdletBinding()]
param([string]$CameraIP, [switch]$Background)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$cameraDirectory = Join-Path $root '.local/grow-camera'
$executable = Join-Path $cameraDirectory 'go2rtc.exe'
if (!(Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw 'Install go2rtc.exe in .local/grow-camera first.'
}
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 1984)
try { $listener.Start() }
catch { throw 'Port 1984 is in use. Stop the previous camera bridge first.' }
finally { $listener.Stop() }

if ($CameraIP) {
    $credential = Get-Credential -Message 'Tapo Camera Account'
} else {
    $saved = Import-Clixml -LiteralPath (Join-Path $cameraDirectory 'daily-photo.clixml')
    $cameraUri = [uri]$saved.Settings.CameraURL
    if ($saved.Settings.Source -ne 'tapo' -or !$cameraUri.IsAbsoluteUri -or $cameraUri.Scheme -ne 'rtsp') {
        throw 'The saved photo task does not contain a Tapo RTSP address.'
    }
    $CameraIP = $cameraUri.Host
    $credential = $saved.Credential
}
$address = [Net.IPAddress]::None
if (![Net.IPAddress]::TryParse($CameraIP, [ref]$address) -or
    $address.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork) {
    throw 'Use the Tapo camera IPv4 address.'
}
if ($credential -isnot [pscredential] -or !$credential.UserName -or !$credential.Password.Length) {
    throw 'A Tapo Camera Account is required.'
}

$info = [Diagnostics.ProcessStartInfo]::new()
$info.FileName = $executable
$info.Arguments = '-config "' + (Join-Path $PSScriptRoot 'tapo-go2rtc.yaml') + '"'
$info.UseShellExecute = $false
$info.CreateNoWindow = [bool]$Background
$user = [uri]::EscapeDataString($credential.UserName)
$password = [uri]::EscapeDataString($credential.GetNetworkCredential().Password)
$info.EnvironmentVariables['FARM_TAPO_RTSP'] = "rtsp://${user}:${password}@${address}:554/stream2"
$bridge = $null
$detach = $false
try {
    try { $bridge = [Diagnostics.Process]::Start($info) }
    finally {
        $info.EnvironmentVariables.Remove('FARM_TAPO_RTSP')
        $password = $null
        $credential = $null
        $saved = $null
    }
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    do {
        if ($bridge.HasExited) { throw 'The camera bridge exited.' }
        try {
            $null = Invoke-WebRequest -UseBasicParsing -Uri 'http://127.0.0.1:1984/stream.html' -TimeoutSec 1
            $ready = $true
        } catch { Start-Sleep -Milliseconds 200 }
    } until ($ready -or [DateTime]::UtcNow -ge $deadline)
    if (!$ready) { throw 'The camera bridge did not start.' }
    if ($Background) {
        $detach = $true
        Write-Host "Private camera bridge ready (PID $($bridge.Id))."
    } else {
        Write-Host 'Open Grow Camera on the private admin dashboard. Ctrl+C stops the camera bridge.'
        while (!$bridge.HasExited) { Start-Sleep -Milliseconds 250 }
        throw 'The camera bridge exited unexpectedly.'
    }
} finally {
    if ($null -ne $bridge) {
        if (!$detach -and !$bridge.HasExited) {
            $bridge.Kill()
            $null = $bridge.WaitForExit(3000)
        }
        $bridge.Dispose()
    }
}
