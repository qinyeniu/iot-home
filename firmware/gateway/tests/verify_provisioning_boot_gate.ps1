param(
    [string]$MainPath = (Join-Path $PSScriptRoot "..\main\main.c"),
    [string]$MainCMakePath = (Join-Path $PSScriptRoot "..\main\CMakeLists.txt"),
    [string]$OffCommandsPath = (Join-Path $PSScriptRoot "..\..\..\build\compile_commands.json"),
    [string]$OnCommandsPath = (Join-Path $PSScriptRoot "..\..\..\build-prov\compile_commands.json")
)

$ErrorActionPreference = "Stop"

$main = Get-Content -LiteralPath $MainPath -Raw
$mainCMake = Get-Content -LiteralPath $MainCMakePath -Raw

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

Write-Output "provisioning boot gate contract passed"
