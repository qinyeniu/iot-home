$ErrorActionPreference = "Stop"

$mainPath = Join-Path $PSScriptRoot "..\main\main.c"
$main = Get-Content -LiteralPath $mainPath -Raw

foreach ($marker in @(
    '#define REPROVISION_REBOOT_DELAY_MS 1500',
    'static bool s_reprovision_requested;',
    'strcmp(command->valuestring, "reprovision") == 0',
    'gateway_handle_reprovision_request(request_id);',
    'iot_product_config_clear_bundle()',
    'gateway_publish_self_cmd_ack(request_id, "reprovision", "success");',
    'esp_restart();'
)) {
    if (-not $main.Contains($marker)) {
        throw "Reprovision contract marker missing: $marker"
    }
}

$defineIndex = $main.IndexOf('#define REPROVISION_REBOOT_DELAY_MS 1500')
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

$clearIndex = $helper.IndexOf('iot_product_config_clear_bundle()')
$successIndex = $helper.IndexOf(
    'gateway_publish_self_cmd_ack(request_id, "reprovision", "success")')
$scheduleIndex = $helper.IndexOf('xTaskCreate(gateway_reprovision_restart_task')
if ($clearIndex -lt 0 -or $successIndex -le $clearIndex -or
    $scheduleIndex -le $successIndex) {
    throw "Reprovision order must be clear bundle -> ACK -> restart"
}

Write-Output "provisioning reprovision command validation passed"
