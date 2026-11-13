param(
    [string]$ScriptPath = (
        Join-Path $PSScriptRoot `
            "..\..\..\tools\tests\Capture-ProvisioningStatusAfterWifiSwitch.ps1")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ScriptPath -PathType Leaf)) {
    throw "Provisioning status capture script is missing: $ScriptPath"
}

$cmdPath = Join-Path (Split-Path $ScriptPath -Parent) `
    "capture_provisioning_status_after_wifi_switch.cmd"
if (-not (Test-Path -LiteralPath $cmdPath -PathType Leaf)) {
    throw "Provisioning status capture command entry is missing: $cmdPath"
}

$script = Get-Content -LiteralPath $ScriptPath -Raw
$requiredMarkers = @(
    "#requires -Version 7.0",
    "ValidateOnly",
    "Get-CurrentSsid",
    "Get-PortalIpv4",
    "/api/provision/status",
    "test_expires_at",
    "provisioning-status-capture-",
    "Invoke-WebRequest",
    "SkipHttpErrorCheck",
    "NoProxy"
)
foreach ($marker in $requiredMarkers) {
    if (-not $script.Contains($marker)) {
        throw "Provisioning status capture marker missing: $marker"
    }
}

$forbiddenPatterns = @(
    "netsh\s+wlan\s+(connect|disconnect|add|delete|set)",
    "Set-NetConnectionProfile",
    "New-NetConnection",
    "Start-Process",
    "started_at_ms|expires_at_ms",
    "/api/provision/test",
    "/api/provision/commit",
    "SerialPort",
    "esptool",
    "idf\.py.*flash"
)
foreach ($pattern in $forbiddenPatterns) {
    if ($script -match $pattern) {
        throw "Provisioning status capture contains a forbidden operation: $pattern"
    }
}

& $ScriptPath -ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Provisioning status capture validation failed"
}

$cmd = Get-Content -LiteralPath $cmdPath -Raw
if (-not $cmd.Contains("Capture-ProvisioningStatusAfterWifiSwitch.ps1")) {
    throw "Provisioning status capture command entry does not call the script"
}

Write-Output "provisioning status capture contract passed"
