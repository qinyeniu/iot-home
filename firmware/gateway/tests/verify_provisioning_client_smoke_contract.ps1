param(
    [string]$ScriptPath = (Join-Path $PSScriptRoot "..\..\..\tools\tests\provisioning_client_smoke.ps1")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ScriptPath -PathType Leaf)) {
    throw "Provisioning client smoke script is missing: $ScriptPath"
}

$script = Get-Content -LiteralPath $ScriptPath -Raw

$requiredMarkers = @(
    "http://192.168.4.1",
    "IoT-Home-",
    "netsh wlan show interfaces",
    "/api/provision/status",
    "Cache-Control",
    "wifi_password",
    "mqtt_password",
    "ValidateOnly"
)

foreach ($marker in $requiredMarkers) {
    if (-not $script.Contains($marker)) {
        throw "Provisioning client smoke marker missing: $marker"
    }
}

$forbiddenPatterns = @(
    "netsh\s+wlan\s+(connect|disconnect|add|delete)",
    "netsh\s+wlan\s+set\s+profileparameter",
    "Set-NetConnectionProfile",
    "Start-Process",
    "Set-Content",
    "Out-File",
    "New-Item"
)

foreach ($pattern in $forbiddenPatterns) {
    if ($script -match $pattern) {
        throw "Provisioning client smoke contains a forbidden WLAN or file operation: $pattern"
    }
}

Write-Output "provisioning client smoke contract passed"
