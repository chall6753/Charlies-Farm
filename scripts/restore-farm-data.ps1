[CmdletBinding(DefaultParameterSetName='Restore')]
param(
    [Parameter(Mandatory)][string]$Archive,
    [Parameter(Mandatory,ParameterSetName='Restore')][string]$Destination,
    [Parameter(Mandatory,ParameterSetName='Verify')][switch]$VerifyOnly
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip=[IO.Compression.ZipFile]::OpenRead((Get-Item -LiteralPath $Archive).FullName)
try {
    $reader=[IO.StreamReader]::new($zip.GetEntry('manifest.json').Open())
    try { $manifest=$reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
    if ($manifest.version -ne 1 -or !$manifest.files.Count -or $zip.Entries.Count -ne ($manifest.files.Count+1)) { throw 'Invalid archive manifest.' }
    $seen=@{}
    foreach ($item in $manifest.files) {
        $name=[string]$item.path
        if ($name -cnotmatch '^(esp32-telemetry-history/(\d{4}-\d{2}-\d{2}\.jsonl|(?:dosing-activity|pump-history|grow-tracker)\.json|controller-settings/rules-v1\.json)|grow-camera/photos/\d{4}-\d{2}-\d{2}\.jpg)$' -or $seen.ContainsKey($name)) { throw "Invalid archive entry: $name" }
        $seen[$name]=$true
        $entry=$zip.GetEntry($name)
        if (!$entry -or $entry.Length -ne $item.bytes) { throw "Size mismatch: $name" }
        $sha=[Security.Cryptography.SHA256]::Create()
        $inputFile=$entry.Open()
        try { $hash=[BitConverter]::ToString($sha.ComputeHash($inputFile)).Replace('-','') }
        finally { $inputFile.Dispose(); $sha.Dispose() }
        if ($hash -cne $item.sha256) { throw "Checksum mismatch: $name" }
    }
    if ($VerifyOnly) { return }
    $dest=[IO.Path]::GetFullPath($Destination)
    if (Test-Path -LiteralPath $dest) { throw 'Choose a new restore folder.' }
    $stage=Join-Path ([IO.Path]::GetDirectoryName($dest)) ('.farm-restore-'+[guid]::NewGuid())
    $null=[IO.Directory]::CreateDirectory($stage)
    foreach ($item in $manifest.files) {
        $path=Join-Path $stage $item.path
        $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry($item.path),$path)
        if ((Get-FileHash -LiteralPath $path).Hash -cne $item.sha256) { throw "Restored checksum mismatch: $path" }
    }
    [IO.Directory]::Move($stage,$dest)
    Write-Output "Restored and verified $($manifest.files.Count) files in $dest"
} finally { $zip.Dispose() }
