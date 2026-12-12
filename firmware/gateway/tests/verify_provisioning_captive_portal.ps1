$ErrorActionPreference = "Stop"

$httpPath = Join-Path $PSScriptRoot `
    "..\components\iot_provisioning_runtime\iot_provisioning_runtime_http.c"
$source = Get-Content -LiteralPath $httpPath -Raw

if ($source -notmatch 'captive_portal_handler') {
    throw "Captive portal handler missing; phones drop the AP as no-internet"
}

foreach ($uri in @(
    '"/generate_204"',
    '"/gen_204"',
    '"/hotspot-detect.html"',
    '"/library/test/success.html"',
    '"/connecttest.txt"',
    '"/ncsi.txt"'
)) {
    if (-not $source.Contains($uri)) {
        throw "Captive portal probe route missing: $uri"
    }
}

$start = $source.IndexOf('static esp_err_t captive_portal_handler')
$end = $source.IndexOf("`n}", $start)
if ($start -lt 0 -or $end -le $start) {
    throw "captive_portal_handler body not found"
}
$body = $source.Substring($start, $end - $start)
if ($body -notmatch '302') {
    throw "Captive portal must answer with a 302 redirect"
}
if ($body -notmatch '"Location"') {
    throw "Captive portal must send a Location header"
}

if ($source -notmatch 'config\.max_uri_handlers\s*=\s*(\d+)') {
    throw "max_uri_handlers not configured"
}
$handlers = [int]$Matches[1]
if ($handlers -lt 12) {
    throw "max_uri_handlers must be >= 12, got $handlers"
}

Write-Output "provisioning captive portal contract passed"
