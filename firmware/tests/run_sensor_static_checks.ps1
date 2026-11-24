param(
    [switch]$Inconclusive,
    [string]$Cppcheck = "cppcheck"
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

$sources = @(
    "firmware/common/iot_sensor_core/iot_sensor_core.c",
    "firmware/common/iot_sensor_aht21/iot_sensor_aht21.c",
    "firmware/common/iot_sensor_bh1750/iot_sensor_bh1750.c",
    "firmware/common/iot_sensor_bmp280/iot_sensor_bmp280.c",
    "firmware/common/iot_sensor_mpu6050/iot_sensor_mpu6050.c",
    "firmware/common/iot_sensor_ens160/iot_sensor_ens160.c",
    "firmware/common/iot_sensor_ld2410c/iot_sensor_ld2410c.c"
)

$includeDirs = @(
    "firmware/node_zigbee/tests/host/fakes",
    "firmware/common/iot_sensor_core/include",
    "firmware/common/iot_i2c_bus/include",
    "firmware/common/iot_sensor_aht21/include",
    "firmware/common/iot_sensor_bh1750/include",
    "firmware/common/iot_sensor_bmp280/include",
    "firmware/common/iot_sensor_mpu6050/include",
    "firmware/common/iot_sensor_ens160/include",
    "firmware/common/iot_sensor_ld2410c/include"
)

if (-not (Get-Command $Cppcheck -ErrorAction SilentlyContinue)) {
    Write-Host ("cppcheck not found: {0}" -f $Cppcheck)
    exit 1
}

foreach ($source in $sources) {
    $path = Join-Path $repoRoot $source
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        Write-Host ("source not found: {0}" -f $path)
        exit 1
    }
}

foreach ($includeDir in $includeDirs) {
    $path = Join-Path $repoRoot $includeDir
    if (-not (Test-Path -LiteralPath $path -PathType Container)) {
        Write-Host ("include directory not found: {0}" -f $path)
        exit 1
    }
}

$arguments = @(
    "--enable=warning,style,performance,portability",
    "--check-level=exhaustive",
    "--std=c11",
    "--suppress=missingIncludeSystem",
    "--inline-suppr",
    "--error-exitcode=2",
    "-q"
)
if ($Inconclusive) {
    $arguments += "--inconclusive"
}
foreach ($includeDir in $includeDirs) {
    $arguments += @("-I", (Join-Path $repoRoot $includeDir))
}
foreach ($source in $sources) {
    $arguments += (Join-Path $repoRoot $source)
}

Write-Host ("Running cppcheck ({0} sensor sources, inconclusive={1})" -f
    $sources.Count, [bool]$Inconclusive)

& $Cppcheck @arguments
if ($LASTEXITCODE -ne 0) {
    Write-Host "PRODUCTION SENSOR STATIC CHECK FAILED"
    exit 1
}

Write-Host "ALL PRODUCTION SENSOR STATIC CHECKS PASSED"
exit 0
