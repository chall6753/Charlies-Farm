[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BackupDirectory
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
$local = Join-Path (Split-Path $PSScriptRoot -Parent) '.local'
$history = Get-Item -LiteralPath (Join-Path $local 'esp32-telemetry-history')
$photos = Get-Item -LiteralPath (Join-Path $local 'grow-camera/photos')
$null = [IO.Directory]::CreateDirectory($BackupDirectory)
$root = (Get-Item -LiteralPath $BackupDirectory).FullName
$stamp = [datetime]::UtcNow.ToString('yyyyMMddTHHmmssfffffffZ')
$archive = Join-Path $root "farm-data-$stamp.zip"
$temp = Join-Path $root ('.partial-' + [guid]::NewGuid())
$list = @()
foreach ($f in Get-ChildItem -LiteralPath $history.FullName -File) {
    if ($f.Name -match '^\d{4}-\d{2}-\d{2}\.jsonl$|^(?:dosing-activity|pump-history|grow-tracker)\.json$') {
        $list += @{file=$f; path="esp32-telemetry-history/$($f.Name)"}
    }
}
$rules = Join-Path $history.FullName 'controller-settings/rules-v1.json'
if (Test-Path -LiteralPath $rules -PathType Leaf) {
    $list += @{file=(Get-Item -LiteralPath $rules); path='esp32-telemetry-history/controller-settings/rules-v1.json'}
}
foreach ($f in Get-ChildItem -LiteralPath $photos.FullName -File) {
    if ($f.Name -match '^\d{4}-\d{2}-\d{2}\.jpg$') {
        $list += @{file=$f; path="grow-camera/photos/$($f.Name)"}
    }
}
if (!$list.Count) { throw 'No farm data found.' }
$records = @()
try {
    $stream = [IO.File]::Open($temp, 'CreateNew', 'ReadWrite', 'None')
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, 'Create', $true)
        try {
            foreach ($item in $list) {
                $inputFile = [IO.File]::Open($item.file.FullName, 'Open', 'Read', [IO.FileShare]'ReadWrite, Delete')
                try {
                    # Snapshot the open file length. A later append belongs to the next backup.
                    $size = $inputFile.Length
                    $remaining = $size
                    $entry = $zip.CreateEntry($item.path)
                    $out = $entry.Open()
                    $sha = [Security.Cryptography.SHA256]::Create()
                    try {
                        $buffer = [byte[]]::new(65536)
                        while ($remaining -gt 0) {
                            $n = $inputFile.Read($buffer, 0, [int][Math]::Min([long]$buffer.Length,$remaining))
                            if (!$n) { throw "File shortened during backup: $($item.path)" }
                            $out.Write($buffer,0,$n)
                            $null = $sha.TransformBlock($buffer,0,$n,$buffer,0)
                            $remaining -= $n
                        }
                        $null = $sha.TransformFinalBlock([byte[]]::new(0),0,0)
                        $records += @{path=$item.path; bytes=$size; sha256=[BitConverter]::ToString($sha.Hash).Replace('-','')}
                    } finally { $sha.Dispose(); $out.Dispose() }
                } finally { $inputFile.Dispose() }
            }
            $writer = [IO.StreamWriter]::new($zip.CreateEntry('manifest.json').Open())
            try {
                $writer.Write((@{version=1; createdUtc=$stamp; files=$records} | ConvertTo-Json -Depth 5))
            } finally { $writer.Dispose() }
        } finally { $zip.Dispose() }
    } finally { $stream.Dispose() }
    # Verify the archive contents independently before publishing the finished ZIP.
    & (Join-Path $PSScriptRoot 'restore-farm-data.ps1') -Archive $temp -VerifyOnly
    [IO.File]::Move($temp,$archive)
    Write-Output $archive
    # Keep two weeks of nightly full backups. Limit retention to this script's exact filename format.
    Get-ChildItem -LiteralPath $root -File | Where-Object {
        $_.Name -cmatch '^farm-data-\d{8}T\d{13}Z\.zip$'
    } | Sort-Object Name -Descending | Select-Object -Skip 14 | ForEach-Object {
        Remove-Item -LiteralPath $_.FullName
    }
} finally {
    if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
}
