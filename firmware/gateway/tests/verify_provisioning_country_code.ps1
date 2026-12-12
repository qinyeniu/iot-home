$ErrorActionPreference = "Stop"

$path = Join-Path $PSScriptRoot `
    "..\components\iot_provisioning_runtime\iot_provisioning_runtime.c"
$source = Get-Content -LiteralPath $path -Raw

if ($source -notmatch "\.cc\s*=\s*\{\s*'C'\s*,\s*'N'\s*\}") {
    throw "Provisioning STA must use the CN country code (home APs use channels 12/13)"
}
if ($source -notmatch '\.nchan\s*=\s*13') {
    throw "Provisioning STA must allow channels 1..13"
}
if ($source -notmatch 'WIFI_COUNTRY_POLICY_MANUAL') {
    throw "Provisioning STA must set the country policy explicitly"
}

$country = $source.IndexOf('esp_wifi_set_country(')
$start = $source.IndexOf('esp_wifi_start()')
if ($country -lt 0) {
    throw "esp_wifi_set_country call missing"
}
if ($start -lt 0) {
    throw "esp_wifi_start call missing"
}
if ($country -gt $start) {
    throw "Country code must be applied before esp_wifi_start()"
}

Write-Output "provisioning country code contract passed"
