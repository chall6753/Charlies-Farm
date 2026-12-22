<# Keep the farm PC services for the hosted admin running in this Windows session. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$CloudflaredPath,
    [Parameter(Mandatory)][string]$TelemetryListen
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$local = Join-Path $root '.local'
$web = Join-Path $root 'dashboard/dist'
$archive = Join-Path $local 'esp32-telemetry-history'
$adminConfig = Join-Path $local 'private-wifi-access/hosted-admin.json'
$tunnelTokenPath = Join-Path $local 'admin-tunnel-token.dpapi'
$adminHost = (Get-Content -LiteralPath (Join-Path $local 'cloudflare-admin.json') -Raw | ConvertFrom-Json).vars.ADMIN_HOST

$services = @(
    @{ Name = 'telemetry'; Executable = (Join-Path $local 'farm-wifi-history.exe')
       Arguments = @('-port', '8083', '-telemetry-listen', $TelemetryListen, '-wifi-outlet-test',
                     '-web', $web, '-telemetry-history', $archive, '-camera-archive', (Join-Path $local 'grow-camera/photos')) },
    @{ Name = 'gateway'; Executable = (Join-Path $local 'farm-hosted-camera.exe')
       Arguments = @('-listen', '127.0.0.1:8483', '-operator', '127.0.0.1:8083',
                     '-access-host', $adminHost, '-admin-config', $adminConfig) },
    @{ Name = 'tunnel'; Executable = $CloudflaredPath
       Arguments = @('tunnel', '--no-autoupdate', '--loglevel', 'warn', '--metrics', '127.0.0.1:20247', 'run') }
)

function Start-FarmProcess($Service) {
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $Service.Executable
    $info.Arguments = ($Service.Arguments | ForEach-Object { '"' + ($_ -replace '(\\+)$','$1$1') + '"' }) -join ' '
    $info.WorkingDirectory = $root
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $variables = $info.EnvironmentVariables
    try {
        if ($Service.Name -eq 'telemetry') {
            $keyPath = Join-Path $root 'firmware/esp32/include/wifi_outlet_config.h'
            $key = [regex]::Match((Get-Content -LiteralPath $keyPath -Raw), '(?m)^\s*#define\s+FARM_OUTLET_KEY\s+"([^"\\]+)"').Groups[1].Value
            $token = (Get-Content -LiteralPath (Join-Path $local 'telemetry-bench-token') -Raw).Trim()
            if ($key.Length -lt 32 -or $token.Length -lt 16) { throw 'Device credentials are missing.' }
            $variables['FARM_OUTLET_KEY'] = $key
            $variables['FARM_TELEMETRY_TOKEN'] = $token
        }
        if ($Service.Name -eq 'tunnel') {
            if (!(Test-Path -LiteralPath $tunnelTokenPath -PathType Leaf)) { return }
            $protectedToken = ConvertTo-SecureString (Get-Content -LiteralPath $tunnelTokenPath -Raw).Trim()
            try { $variables['TUNNEL_TOKEN'] = ([pscredential]::new('cloudflared', $protectedToken)).GetNetworkCredential().Password }
            finally { $protectedToken.Dispose() }
        }
        [Diagnostics.Process]::Start($info)
    } finally {
        foreach ($name in 'FARM_OUTLET_KEY', 'FARM_TELEMETRY_TOKEN', 'TUNNEL_TOKEN') {
            $variables.Remove($name)
        }
    }
}

foreach ($service in $services) {
    if (!(Test-Path -LiteralPath $service.Executable -PathType Leaf)) { throw "Missing $($service.Name) executable." }
}
$owned = @{}
try {
    while ($true) {
        foreach ($service in $services) {
            $name = $service.Name
            if ($owned[$name] -and !$owned[$name].HasExited) { continue }
            if ($owned[$name]) { $owned[$name].Dispose() }
            try { $owned[$name] = Start-FarmProcess $service }
            catch { Write-Warning "Could not start $name. Retrying." }
        }
        Start-Sleep -Seconds 5
    }
} finally {
    foreach ($process in $owned.Values) {
        if (!$process) { continue }
        try {
            if (!$process.HasExited) {
                $process.Kill()
                $null = $process.WaitForExit(3000)
            }
        } finally { $process.Dispose() }
    }
}
