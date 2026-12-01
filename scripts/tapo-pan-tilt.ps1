param([Parameter(Mandatory)][ValidateSet('left','right','up','down','inspect','save','recall')][string]$Direction,
      [switch]$WaitForPosition)
$ErrorActionPreference = 'Stop'
# Use the same DPAPI-protected camera account as the scheduled photo capture.
$saved = Import-Clixml -LiteralPath (Join-Path $PSScriptRoot '../.local/grow-camera/daily-photo.clixml')
$ip = [Net.IPAddress]::Parse(([uri]$saved.Settings.CameraURL).Host)
if ($saved.Settings.Source -ne 'tapo' -or $ip.AddressFamily -ne 'InterNetwork') { throw 'Invalid camera configuration.' }
$origin = "http://${ip}:2020"
$cred = $saved.Credential
$wsse = 'http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd'
$wsu = 'http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd'
$profile = 'http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-username-token-profile-1.0'
function Invoke-CameraSoap([string]$path,[string]$body) {
    $nonce = New-Object byte[] 16
    $rng = [Security.Cryptography.RandomNumberGenerator]::Create()
    $sha = [Security.Cryptography.SHA1]::Create()
    try {
        $rng.GetBytes($nonce)
        $created = [DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ')
        $bytes = $nonce + [Text.Encoding]::UTF8.GetBytes($created + $cred.GetNetworkCredential().Password)
        $digest = [Convert]::ToBase64String($sha.ComputeHash([byte[]]$bytes))
    } finally { $rng.Dispose(); $sha.Dispose() }
    $encoded = [Convert]::ToBase64String($nonce)
    $user = [Security.SecurityElement]::Escape($cred.UserName)
    $xml = @"
<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns:w="$wsse" xmlns:u="$wsu" xmlns:d="http://www.onvif.org/ver10/device/wsdl" xmlns:m="http://www.onvif.org/ver10/media/wsdl" xmlns:p="http://www.onvif.org/ver20/ptz/wsdl" xmlns:t="http://www.onvif.org/ver10/schema"><s:Header><w:Security><w:UsernameToken><w:Username>$user</w:Username><w:Password Type="$profile#PasswordDigest">$digest</w:Password><w:Nonce EncodingType="http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-soap-message-security-1.0#Base64Binary">$encoded</w:Nonce><u:Created>$created</u:Created></w:UsernameToken></w:Security></s:Header><s:Body>$body</s:Body></s:Envelope>
"@
    $reply = Invoke-WebRequest -UseBasicParsing -Method Post -Uri ($origin+$path) -ContentType 'application/soap+xml; charset=utf-8' -Body ([Text.Encoding]::UTF8.GetBytes($xml)) -MaximumRedirection 0 -TimeoutSec 3
    $doc = [xml]$reply.Content
    if ($doc.SelectSingleNode("//*[local-name()='Fault']")) { throw 'Camera rejected command.' }
    return $doc
}
$caps = Invoke-CameraSoap '/onvif/device_service' '<d:GetCapabilities><d:Category>All</d:Category></d:GetCapabilities>'
function Get-ServicePath($name) {
    $address = $caps.SelectSingleNode("//*[local-name()='Capabilities']/*[local-name()='$name']/*[local-name()='XAddr']")
    if (!$address) { throw "Camera lacks $name service." }
    return ([uri]$address.InnerText).AbsolutePath
}
$ptz = Get-ServicePath 'PTZ'
$profiles = Invoke-CameraSoap (Get-ServicePath 'Media') '<m:GetProfiles/>'
$item = $profiles.SelectSingleNode("//*[local-name()='Profiles'][*[local-name()='PTZConfiguration']]")
if (!$item) { throw 'Camera has no pan/tilt profile.' }
$token = [Security.SecurityElement]::Escape($item.GetAttribute('token'))
$viewFile = Join-Path $PSScriptRoot '../.local/grow-camera/grow-view.json'
function Get-Coordinate([string]$value) {
    $n = [Xml.XmlConvert]::ToDouble($value)
    if ([double]::IsNaN($n) -or [math]::Abs($n) -gt 1) { throw 'Invalid pan/tilt coordinate.' }
    return [Xml.XmlConvert]::ToString($n)
}
function Get-PanTiltPosition {
    $status = Invoke-CameraSoap $ptz "<p:GetStatus><p:ProfileToken>$token</p:ProfileToken></p:GetStatus>"
    $position = $status.SelectSingleNode("//*[local-name()='Position']/*[local-name()='PanTilt']")
    if (!$position) { throw 'Camera position unavailable.' }
    return @{x=Get-Coordinate $position.GetAttribute('x'); y=Get-Coordinate $position.GetAttribute('y')}
}
. (Join-Path $PSScriptRoot 'tapo-position-lock.ps1')
Invoke-WithTapoPositionLock {
if ($Direction -eq 'save') {
    $view = Get-PanTiltPosition
    $view | ConvertTo-Json | Set-Content -LiteralPath $viewFile -Encoding Ascii
    return
}
if ($Direction -eq 'recall') {
    $view = Get-Content -LiteralPath $viewFile -Raw | ConvertFrom-Json
    $x = Get-Coordinate $view.x
    $y = Get-Coordinate $view.y
    $null = Invoke-CameraSoap $ptz "<p:AbsoluteMove><p:ProfileToken>$token</p:ProfileToken><p:Position><t:PanTilt x=""$x"" y=""$y""/></p:Position></p:AbsoluteMove>"
    if ($WaitForPosition) {
        $timer = [Diagnostics.Stopwatch]::StartNew()
        $settled = 0
        do {
            Start-Sleep -Milliseconds 400
            $position = Get-PanTiltPosition
            if ([math]::Abs([double]$position.x - [double]$x) -le 0.003 -and
                [math]::Abs([double]$position.y - [double]$y) -le 0.003) {
                $settled++
            } else { $settled = 0 }
            if ($settled -ge 2) { return }
        } while ($timer.Elapsed.TotalSeconds -lt 15)
        throw 'Camera did not settle at the saved grow view.'
    }
    return
}
if ($Direction -eq 'inspect') {
    $nodes = Invoke-CameraSoap $ptz '<p:GetNodes/>'
    $status = Invoke-CameraSoap $ptz "<p:GetStatus><p:ProfileToken>$token</p:ProfileToken></p:GetStatus>"
    $position = $status.SelectSingleNode("//*[local-name()='Position']/*[local-name()='PanTilt']")
    if ($position) { Write-Output ('Position ' + $position.GetAttribute('x') + ', ' + $position.GetAttribute('y')) }
    $nodes.SelectNodes("//*[local-name()='SupportedPTZSpaces']/*") | ForEach-Object { $_.LocalName }
    return
}
$x = 0; $y = 0
switch ($Direction) { left {$x=-0.08} right {$x=0.08} up {$y=0.08} down {$y=-0.08} }
$null = Invoke-CameraSoap $ptz "<p:RelativeMove><p:ProfileToken>$token</p:ProfileToken><p:Translation><t:PanTilt x=""$x"" y=""$y""/></p:Translation></p:RelativeMove>"
}
