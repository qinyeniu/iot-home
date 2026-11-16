param(
    [switch]$Inconclusive,
    [string]$Cppcheck = "cppcheck"
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

$sources = @(
    "firmware/common/iot_actuator_core/iot_actuator_core.c",
    "firmware/common/iot_actuator_relay/iot_actuator_relay.c",
    "firmware/common/iot_actuator_buzzer/iot_actuator_buzzer.c",
    "firmware/common/iot_actuator_fan/iot_actuator_fan.c",
    "firmware/common/iot_actuator_servo/iot_actuator_servo.c",
    "firmware/common/iot_actuator_ws2812/iot_actuator_ws2812.c",
    "firmware/node_control/main/node_control_command.c"
)

$includeDirs = @(
    "firmware/node_zigbee/tests/host/fakes",
    "firmware/node_zigbee/tests/host/fakes/driver",
    "firmware/common/iot_actuator_core/include",
    "firmware/common/iot_actuator_relay/include",
    "firmware/common/iot_actuator_buzzer/include",
    "firmware/common/iot_actuator_fan/include",
    "firmware/common/iot_actuator_servo/include",
    "firmware/common/iot_actuator_ws2812/include",
    "firmware/node_control/main"
)

if (-not (Get-Command $Cppcheck -ErrorAction SilentlyContinue)) {
    Write-Host ("cppcheck not found: {0}" -f $Cppcheck)
    exit 1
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

Write-Host ("Running cppcheck ({0} sources, inconclusive={1})" -f
    $sources.Count, [bool]$Inconclusive)

& $Cppcheck @arguments
if ($LASTEXITCODE -ne 0) {
    Write-Host "ACTUATOR STATIC CHECK FAILED"
    exit 1
}

Write-Host "ALL ACTUATOR STATIC CHECKS PASSED"
exit 0
