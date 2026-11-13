$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
$sourcePath = Join-Path $repoRoot "firmware\common\iot_mqtt_client\iot_mqtt_client.c"

if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
    throw "MQTT client source is missing: $sourcePath"
}

$source = Get-Content -LiteralPath $sourcePath -Raw -Encoding UTF8
$requiredMarkers = @(
    "case MQTT_EVENT_BEFORE_CONNECT:",
    "MQTT connecting",
    "case MQTT_EVENT_ERROR:",
    "log_mqtt_error(event->error_handle)",
    "error->error_type",
    "error->connect_return_code",
    "error->esp_tls_last_esp_err",
    "error->esp_tls_stack_err",
    "error->esp_tls_cert_verify_flags",
    "error->esp_transport_sock_errno",
    "MQTT default netif=%s route_prio=%d",
    "esp_netif_get_default_netif"
)

foreach ($marker in $requiredMarkers) {
    if (-not $source.Contains($marker)) {
        throw "MQTT diagnostic marker missing: $marker"
    }
}

$forbiddenPatterns = @(
    "ESP_LOG[A-Z]\s*\([^;]*(password|username)",
    "ESP_LOG[A-Z]\s*\([^;]*(config->uri|mqtt_config\.broker)"
)

foreach ($pattern in $forbiddenPatterns) {
    if ($source -match $pattern) {
        throw "MQTT diagnostic logging may expose credentials: $pattern"
    }
}

Write-Output "MQTT error logging contract passed"
