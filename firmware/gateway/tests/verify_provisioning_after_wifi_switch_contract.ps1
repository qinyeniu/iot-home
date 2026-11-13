param(
    [string]$ScriptPath = (
        Join-Path $PSScriptRoot `
            "..\..\..\tools\tests\run_provisioning_after_wifi_switch.ps1")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ScriptPath -PathType Leaf)) {
    throw "Provisioning Wi-Fi switch runner is missing: $ScriptPath"
}

$script = Get-Content -LiteralPath $ScriptPath -Raw
$requiredMarkers = @(
    "#requires -Version 7.0",
    "ValidateOnly",
    "Assert-RunnerPreflight",
    "Start-H4SerialCapture",
    "Stop-H4SerialCapture",
    "capture_serial_no_reset.py",
    "h4_serial_log",
    "h4_serial_error_log",
    "Wait-ForProvisioningPortal",
    "Get-NetIPAddress",
    "waiting_dhcp",
    "portal_ready",
    "waiting_for_manual_provisioning_wifi",
    "LastChildExitCode",
    "-StateTimeoutSec",
    "Invoke-ChildPowerShell",
    "Wait-ForNormalWifi",
    "provisioning_acceptance.ps1",
    "provisioning_post_commit_check.ps1",
    "CompleteFlow",
    "Commit",
    "AcceptanceMode",
    "provisioning-acceptance-`$AcceptanceMode-*.log",
    "-MqttHostPreset",
    "-MqttUsernamePreset",
    "-GatewayIdPreset",
    "-PlainMqttPreset",
    "provisioning-wifi-switch-runner-",
    "provisioning-wifi-switch-result-"
)

foreach ($marker in $requiredMarkers) {
    if (-not $script.Contains($marker)) {
        throw "Provisioning Wi-Fi switch marker missing: $marker"
    }
}

$captureIndex = $script.IndexOf(
    'Start-H4SerialCapture -DurationSec $H4CaptureSec',
    [System.StringComparison]::Ordinal)
$portalIndex = $script.IndexOf(
    'Wait-ForProvisioningPortal `',
    [System.StringComparison]::Ordinal)
if ($captureIndex -lt 0 -or $portalIndex -lt 0) {
    throw "Provisioning Wi-Fi switch capture/portal calls are missing"
}
if ($captureIndex -ge $portalIndex) {
    throw "Provisioning Wi-Fi switch must start serial capture before waiting for the portal"
}

$forbiddenPatterns = @(
    "netsh\s+wlan\s+(connect|disconnect|add|delete)",
    "netsh\s+wlan\s+set\s+profileparameter",
    "Set-NetConnectionProfile",
    "New-NetConnection",
    "Start-Process",
    "Start-Transcript",
    "esptool",
    "idf\.py.*flash",
    "erase_flash",
    "erase-flash"
)

foreach ($pattern in $forbiddenPatterns) {
    if ($script -match $pattern) {
        throw "Provisioning Wi-Fi switch runner contains a forbidden operation: $pattern"
    }
}

$directCommitCmd = Join-Path (Split-Path $ScriptPath -Parent) `
    "run_provisioning_direct_commit_after_wifi_switch.cmd"
if (-not (Test-Path -LiteralPath $directCommitCmd -PathType Leaf)) {
    throw "Direct-commit command entry is missing: $directCommitCmd"
}
$directCommitText = Get-Content -LiteralPath $directCommitCmd -Raw
if (-not $directCommitText.Contains("-AcceptanceMode Commit")) {
    throw "Direct-commit command entry must select Commit mode"
}

& $ScriptPath -ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Provisioning Wi-Fi switch runner ValidateOnly failed"
}
& $ScriptPath -AcceptanceMode Commit -ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Provisioning Wi-Fi switch runner Commit ValidateOnly failed"
}

Write-Output "provisioning Wi-Fi switch runner contract passed"
