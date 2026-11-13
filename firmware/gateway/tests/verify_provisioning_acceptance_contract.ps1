param(
    [string]$ScriptPath = (Join-Path $PSScriptRoot "..\..\..\tools\tests\provisioning_acceptance.ps1")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ScriptPath -PathType Leaf)) {
    throw "Provisioning acceptance script is missing: $ScriptPath"
}

$script = Get-Content -LiteralPath $ScriptPath -Raw
$requiredMarkers = @(
    "#requires -Version 7.0",
    "ValidateOnly",
    "Interactive",
    "ReadOnly",
    "Failure",
    "SuccessNoCommit",
    "Commit",
    "CompleteFlow",
    "Invoke-CompleteFlow",
    "Provisioning test entered test_failed",
    "Wait-ForIotHomeReconnect",
    "Wait-ForPostRebootProvisioning",
    "VerifyProvisioning",
    "/api/provision/status",
    "/api/provision/test",
    "/api/provision/commit",
    "/api/provision/cancel",
    "Read-Host `$Prompt -AsSecureString",
    "Secure input is unavailable",
    "ZeroFreeBSTR",
    "Read-WifiPassword",
    "Confirm-PlainMqttOnly",
    "MqttHostPreset",
    "MqttPortPreset",
    "MqttUsernamePreset",
    "GatewayIdPreset",
    "PlainMqttPreset",
    "Invoke-HttpRequestWithRetry",
    "retry_exhausted",
    "Assert-LogHasNoSecrets",
    "SkipHttpErrorCheck",
    "provisioning-acceptance-"
)

foreach ($marker in $requiredMarkers) {
    if (-not $script.Contains($marker)) {
        throw "Provisioning acceptance marker missing: $marker"
    }
}

$forbiddenPatterns = @(
    "netsh\s+wlan\s+(connect|disconnect|add|delete)",
    "netsh\s+wlan\s+set\s+profileparameter",
    "Set-NetConnectionProfile",
    "New-NetConnection",
    "Start-Transcript",
    "ConvertFrom-SecureString",
    "Invoke-Expression",
    "Start-Process"
)

foreach ($pattern in $forbiddenPatterns) {
    if ($script -match $pattern) {
        throw "Provisioning acceptance script contains a forbidden operation: $pattern"
    }
}

& $ScriptPath -Mode ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Provisioning acceptance ValidateOnly mode failed"
}

Write-Output "provisioning acceptance contract passed"
