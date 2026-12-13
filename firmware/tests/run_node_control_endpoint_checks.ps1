$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$sourcePath = Join-Path $repoRoot "firmware\node_control\main\main.c"

if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
    Write-Host "node_control source not found: $sourcePath"
    exit 1
}

$source = Get-Content -LiteralPath $sourcePath -Raw
$startMarker = "static esp_zb_ep_list_t *create_control_ep(void)"
$endMarker = "static void zigbee_task(void *arg)"
$start = $source.IndexOf($startMarker, [StringComparison]::Ordinal)
$end = if ($start -ge 0) {
    $source.IndexOf($endMarker, $start, [StringComparison]::Ordinal)
} else {
    -1
}

if ($start -lt 0 -or $end -lt 0) {
    Write-Host "FAIL: node_control endpoint builder is missing"
    exit 1
}

$endpoint = $source.Substring($start, $end - $start)
$failures = @()

$has_onoff = $endpoint -match "esp_zb_cluster_list_add_on_off_cluster\s*\(" -or
    $endpoint -match "esp_zb_on_off_light_ep_create\s*\("
if (-not $has_onoff) {
    $failures += "On/Off server cluster is not registered"
}
if ($endpoint -notmatch "esp_zb_cluster_list_add_custom_cluster\s*\(") {
    $failures += "private cluster is not registered"
}
if ($endpoint -notmatch "RF_POWER_CLUSTER_ID") {
    $failures += "RF_POWER_CLUSTER_ID is not registered"
}
$has_endpoint = $endpoint -match "esp_zb_ep_list_add_ep\s*\(" -or
    $endpoint -match "esp_zb_on_off_light_ep_create\s*\("
if (-not $has_endpoint) {
    $failures += "endpoint is not added to the endpoint list"
}

if ($failures.Count -ne 0) {
    Write-Host "FAIL: node_control endpoint contract"
    foreach ($failure in $failures) {
        Write-Host ("  - " + $failure)
    }
    exit 1
}

Write-Host "node_control endpoint contract passed"
exit 0
