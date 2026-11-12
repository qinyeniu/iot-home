param(
    [string]$MainPath = (Join-Path $PSScriptRoot "..\main\main.c"),
    [string]$MainCMakePath = (Join-Path $PSScriptRoot "..\main\CMakeLists.txt"),
    [string]$RuntimePath = (
        Join-Path $PSScriptRoot `
            "..\components\iot_provisioning_runtime\iot_provisioning_runtime.c"),
    [string]$OffCommandsPath = (Join-Path $PSScriptRoot "..\..\..\build\compile_commands.json"),
    [string]$OnCommandsPath = (Join-Path $PSScriptRoot "..\..\..\build-prov\compile_commands.json"),
    [string]$SdkconfigDefaultsPath = (Join-Path $PSScriptRoot "..\sdkconfig.defaults"),
    [string]$OnSdkconfigHeaderPath = (Join-Path $PSScriptRoot "..\..\..\build-prov\config\sdkconfig.h")
)

$ErrorActionPreference = "Stop"

$main = Get-Content -LiteralPath $MainPath -Raw
$mainCMake = Get-Content -LiteralPath $MainCMakePath -Raw
$runtime = Get-Content -LiteralPath $RuntimePath -Raw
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

if (-not $runtime.Contains("WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G")) {
    throw "Provisioning AP should use compatibility 802.11b/g mode"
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
