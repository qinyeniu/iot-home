$ErrorActionPreference = "Stop"

$mainPath = Join-Path $PSScriptRoot "..\main\main.c"
$main = Get-Content -LiteralPath $mainPath -Raw

foreach ($marker in @(
    '#define REPROVISION_REBOOT_DELAY_US 1500000LL',
    'static bool s_reprovision_requested;',
    'static esp_timer_handle_t s_reprovision_timer;',
    'gateway_reprovision_restart_callback',
    'strcmp(command->valuestring, "reprovision") == 0',
    'gateway_handle_reprovision_request(request_id);',
    'iot_product_config_clear_bundle()',
    'gateway_publish_self_cmd_ack(request_id, "reprovision", "success");',
    'esp_timer_create',
    'esp_timer_start_once',
    'esp_restart();'
)) {
    if (-not $main.Contains($marker)) {
        throw "Reprovision contract marker missing: $marker"
    }
}

$defineIndex = $main.IndexOf('#define REPROVISION_REBOOT_DELAY_US 1500000LL')
$guardStart = $main.LastIndexOf(
    '#if defined(IOT_GATEWAY_PROVISIONING_ENABLE) && IOT_GATEWAY_PROVISIONING_ENABLE',
    $defineIndex)
$guardEnd = $main.IndexOf('#endif', $defineIndex)
if ($guardStart -lt 0 -or $guardEnd -le $guardStart) {
    throw "Reprovision helper must be guarded by provisioning build flag"
}

$helper = $main.Substring($guardStart, $guardEnd - $guardStart)
if ($helper -match 'nvs_flash_erase\s*\(') {
    throw "Reprovision must not erase the full NVS partition"
}
if ($helper -match 'xTaskCreate\s*\(\s*gateway_reprovision_restart_task') {
    throw "Reprovision restart must use the one-shot esp_timer path, not a new task"
}

$clearIndex = $helper.IndexOf('iot_product_config_clear_bundle()')
$successIndex = $helper.IndexOf(
    'gateway_publish_self_cmd_ack(request_id, "reprovision", "success")')
$scheduleIndex = $helper.IndexOf(
    'gateway_reprovision_schedule_restart()', $successIndex)
if ($clearIndex -lt 0 -or $successIndex -le $clearIndex -or
    $scheduleIndex -le $successIndex) {
    throw "Reprovision order must be clear bundle -> ACK -> restart"
}

$callbackStart = $helper.IndexOf('static void gateway_reprovision_restart_callback')
if ($callbackStart -lt 0) {
    throw "Reprovision timer callback missing"
}
$callbackEnd = $helper.IndexOf("`n}", $callbackStart)
if ($callbackEnd -le $callbackStart) {
    throw "Reprovision timer callback body not terminated"
}
$callback = $helper.Substring($callbackStart, $callbackEnd - $callbackStart)
if ($callback -notmatch 'esp_restart\s*\(\s*\)') {
    throw "Reprovision timer callback must call esp_restart()"
}

if ($helper.IndexOf('esp_timer_create') -gt $scheduleIndex) {
    throw "Reprovision timer must be created before it is started"
}

Write-Output "provisioning reprovision command validation passed"
