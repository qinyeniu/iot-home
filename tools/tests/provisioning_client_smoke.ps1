param(
    [string]$BaseUri = "http://192.168.4.1",
    [string]$ExpectedSsidPrefix = "IoT-Home-",
    [int]$TimeoutSec = 5,
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($BaseUri)) {
    throw "BaseUri must not be empty"
}
if ([string]::IsNullOrWhiteSpace($ExpectedSsidPrefix)) {
    throw "ExpectedSsidPrefix must not be empty"
}
if ($TimeoutSec -lt 1) {
    throw "TimeoutSec must be positive"
}

if ($ValidateOnly) {
    Write-Output "provisioning client smoke validation passed"
    exit 0
}

$wlanOutput = & netsh wlan show interfaces
if ($LASTEXITCODE -ne 0) {
    throw "Unable to read the current WLAN state"
}

$ssidMatch = [regex]::Match(
    ($wlanOutput -join "`n"),
    "(?m)^\s*SSID\s*:\s*(.+?)\s*$")
if (-not $ssidMatch.Success) {
    throw "The host is not connected to a WLAN"
}

$ssid = $ssidMatch.Groups[1].Value.Trim()
if (-not $ssid.StartsWith($ExpectedSsidPrefix, [System.StringComparison]::Ordinal)) {
    throw "Connect the client to $ExpectedSsidPrefix<device suffix> before running this check"
}

$page = Invoke-WebRequest -Uri "$BaseUri/" -UseBasicParsing -TimeoutSec $TimeoutSec
if ([int]$page.StatusCode -ne 200) {
    throw "Provisioning page returned HTTP $($page.StatusCode)"
}

$pageText = [string]$page.Content
if (-not $pageText.Contains("IoT-Home") -or -not $pageText.Contains("配网")) {
    throw "Provisioning page content did not match the expected local page"
}

$cacheControl = @($page.Headers["Cache-Control"]) -join ","
if (-not $cacheControl.Contains("no-store")) {
    throw "Provisioning page is missing Cache-Control: no-store"
}

$statusResponse = Invoke-WebRequest `
    -Uri "$BaseUri/api/provision/status" `
    -UseBasicParsing `
    -TimeoutSec $TimeoutSec
if ([int]$statusResponse.StatusCode -ne 200) {
    throw "Provisioning status returned HTTP $($statusResponse.StatusCode)"
}

$statusText = [string]$statusResponse.Content
$status = $statusText | ConvertFrom-Json
if ($null -eq $status.PSObject.Properties["state"]) {
    throw "Provisioning status response has no state field"
}

$forbiddenSecretKeys = @("wifi_password", "mqtt_password")
foreach ($key in $forbiddenSecretKeys) {
    if ($statusText.Contains($key)) {
        throw "Provisioning status response exposed $key"
    }
}

$errorCount = 0
if ($null -ne $status.PSObject.Properties["errors"] -and $null -ne $status.errors) {
    $errorCount = @($status.errors).Count
}

Write-Output "ssid=$ssid"
Write-Output "page_http=200"
Write-Output "cache_control=$cacheControl"
Write-Output "status_http=200"
Write-Output "state=$($status.state)"
Write-Output "test_id_present=$($null -ne $status.PSObject.Properties['test_id'] -and $null -ne $status.test_id)"
Write-Output "error_count=$errorCount"
Write-Output "provisioning client smoke passed"
