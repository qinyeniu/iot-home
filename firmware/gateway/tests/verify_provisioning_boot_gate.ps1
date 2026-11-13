param(
    [string]$MainPath = (Join-Path $PSScriptRoot "..\main\main.c"),
    [string]$MainCMakePath = (Join-Path $PSScriptRoot "..\main\CMakeLists.txt"),
    [string]$RuntimePath = (
        Join-Path $PSScriptRoot `
            "..\components\iot_provisioning_runtime\iot_provisioning_runtime.c"),
    [string]$WorkerPath = (
        Join-Path $PSScriptRoot `
            "..\components\iot_provisioning_runtime\iot_provisioning_runtime_worker.c"),
    [string]$OffCommandsPath = (Join-Path $PSScriptRoot "..\..\..\build\compile_commands.json"),
    [string]$OnCommandsPath = (Join-Path $PSScriptRoot "..\..\..\build-prov\compile_commands.json"),
    [string]$SdkconfigDefaultsPath = (Join-Path $PSScriptRoot "..\sdkconfig.defaults"),
    [string]$OnSdkconfigHeaderPath = (Join-Path $PSScriptRoot "..\..\..\build-prov\config\sdkconfig.h")
)

$ErrorActionPreference = "Stop"

$main = Get-Content -LiteralPath $MainPath -Raw
$mainCMake = Get-Content -LiteralPath $MainCMakePath -Raw
$runtime = Get-Content -LiteralPath $RuntimePath -Raw
$worker = Get-Content -LiteralPath $WorkerPath -Raw
$sdkconfigDefaults = Get-Content -LiteralPath $SdkconfigDefaultsPath -Raw

$requiredMarkers = @(
    "#if defined(IOT_GATEWAY_PROVISIONING_ENABLE) && IOT_GATEWAY_PROVISIONING_ENABLE",
    "iot_product_config_load_bundle",
    "iot_provisioning_runtime_init",
    "iot_provisioning_runtime_start",
    "Provisioning mode active",
    "return;"
)

foreach ($marker in $requiredMarkers) {
    if (-not $main.Contains($marker)) {
        throw "Boot gate marker missing from main.c: $marker"
    }
}

$cmakeMarkers = @(
    "IOT_GATEWAY_PROVISIONING_ENABLE",
    "add_compile_definitions(IOT_GATEWAY_PROVISIONING_ENABLE=1)"
)

foreach ($marker in $cmakeMarkers) {
    if (-not $mainCMake.Contains($marker)) {
        throw "Main CMake marker missing: $marker"
    }
}

if (-not $sdkconfigDefaults.Contains("CONFIG_LWIP_DHCPS=y")) {
    throw "Provisioning AP requires CONFIG_LWIP_DHCPS=y in sdkconfig.defaults"
}

if (-not $runtime.Contains("ap_config.ap.max_connection = 4;")) {
    throw "Provisioning AP must reserve multiple station slots for reconnects"
}

$runtimeNetifMarkers = @(
    "s_sta_netif",
    "esp_netif_create_default_wifi_sta",
    "esp_netif_destroy_default_wifi(s_sta_netif)"
)
foreach ($marker in $runtimeNetifMarkers) {
    if (-not $runtime.Contains($marker)) {
        throw "Provisioning runtime STA netif marker missing: $marker"
    }
}

$workerNetifMarkers = @(
    'select_default_netif("WIFI_STA_DEF")',
    'select_default_netif("WIFI_AP_DEF")',
    "esp_netif_set_default_netif(netif)"
)
foreach ($marker in $workerNetifMarkers) {
    if (-not $worker.Contains($marker)) {
        throw "Provisioning worker scoped default-route marker missing: $marker"
    }
}

if (Test-Path -LiteralPath $OffCommandsPath) {
    $off = Get-Content -LiteralPath $OffCommandsPath -Raw
    if ($off.Contains("iot_provisioning_runtime")) {
        throw "Default OFF build still references iot_provisioning_runtime"
    }
}

if (Test-Path -LiteralPath $OnCommandsPath) {
    $on = Get-Content -LiteralPath $OnCommandsPath -Raw
    if (-not $on.Contains("iot_provisioning_runtime")) {
        throw "Provisioning ON build does not include iot_provisioning_runtime"
    }
}

if (Test-Path -LiteralPath $OnSdkconfigHeaderPath) {
    $onSdkconfig = Get-Content -LiteralPath $OnSdkconfigHeaderPath -Raw
    if (-not $onSdkconfig.Contains("#define CONFIG_LWIP_DHCPS 1")) {
        throw "Provisioning ON build does not enable the SoftAP DHCP server"
    }
}

Write-Output "provisioning boot gate contract passed"
