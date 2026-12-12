$ErrorActionPreference = "Stop"

$path = Join-Path $PSScriptRoot `
    "..\components\iot_provisioning_runtime\iot_provisioning_runtime.c"
$source = Get-Content -LiteralPath $path -Raw

if ($source -notmatch 'esp_wifi_set_bandwidth\s*\(\s*WIFI_IF_AP\s*,\s*WIFI_BW_HT20\s*\)') {
    throw "SoftAP must be pinned to HT20; HT40 on 2.4 GHz flaps phones"
}

$bandwidth = $source.IndexOf('esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20)')
$mode = $source.IndexOf('esp_wifi_set_mode(WIFI_MODE_APSTA)')
if ($mode -lt 0) {
    throw "SoftAP mode setup not found"
}
if ($bandwidth -lt $mode) {
    throw "Bandwidth must be set after the AP/STA mode is selected"
}

Write-Output "provisioning SoftAP HT20 contract passed"
