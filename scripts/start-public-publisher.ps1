<# Run the public Cloudflare publisher under the Windows sign-in task. #>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$local = Join-Path $root '.local'
$executable = Join-Path $local 'farm-public-comparison.exe'
$archive = Join-Path $local 'grow-camera/photos'
$origin = (Get-Content -LiteralPath (Join-Path $local 'cloudflare-public-origin.txt') -Raw).Trim()
$credential = (Get-Content -LiteralPath (Join-Path $local 'cloudflare-public-secrets.json') -Raw | ConvertFrom-Json).FARM_PUBLISH_TOKEN
if ($credential.Length -lt 32) { throw 'The public publishing credential is missing.' }

$arguments = @('-telemetry-port', '8083', '-publish-url', ('"{0}"' -f $origin), '-photo-archive', ('"{0}"' -f $archive),
               '-grow-archive', ('"{0}"' -f (Join-Path $local 'esp32-telemetry-history')))
$log = Join-Path $local 'public-publisher-sign-in.log'
$previous = [Environment]::GetEnvironmentVariable('FARM_PUBLISH_TOKEN', 'Process')
$child = $null
try {
    try {
        [Environment]::SetEnvironmentVariable('FARM_PUBLISH_TOKEN', $credential, 'Process')
        $child = Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $root -PassThru -WindowStyle Hidden -RedirectStandardError $log
    } finally {
        [Environment]::SetEnvironmentVariable('FARM_PUBLISH_TOKEN', $previous, 'Process')
        $credential = $null
        $previous = $null
    }
    $child.WaitForExit()
    throw "The public publisher exited with code $($child.ExitCode)."
} finally {
    if ($child) {
        if (!$child.HasExited) {
            $child.Kill()
            $null = $child.WaitForExit(3000)
        }
        $child.Dispose()
    }
}
