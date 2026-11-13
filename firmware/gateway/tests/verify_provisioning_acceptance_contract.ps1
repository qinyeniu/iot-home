param(
    [string]$ScriptPath = (Join-Path $PSScriptRoot "..\..\..\tools\tests\provisioning_acceptance.ps1")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ScriptPath -PathType Leaf)) {
    throw "Provisioning acceptance script is missing: $ScriptPath"
}

$setupScriptPath = Join-Path $PSScriptRoot "..\..\..\tools\tests\Set-ProvisioningLocalCandidate.ps1"
if (-not (Test-Path -LiteralPath $setupScriptPath -PathType Leaf)) {
    throw "Local candidate setup script is missing: $setupScriptPath"
}
$mqttImportPath = Join-Path $PSScriptRoot "..\..\..\tools\tests\Import-ProvisioningMqttFromServerEnv.cmd"
if (-not (Test-Path -LiteralPath $mqttImportPath -PathType Leaf)) {
    throw "MQTT local import entry is missing: $mqttImportPath"
}

$mqttPathProbe = Join-Path $PSScriptRoot "..\..\..\tools\tests\Test-ProvisioningMqttPath.ps1"
if (-not (Test-Path -LiteralPath $mqttPathProbe -PathType Leaf)) {
    throw "MQTT network path probe is missing: $mqttPathProbe"
}
$mqttPathProbeCmd = Join-Path $PSScriptRoot "..\..\..\tools\tests\Test-ProvisioningMqttPath.cmd"
if (-not (Test-Path -LiteralPath $mqttPathProbeCmd -PathType Leaf)) {
    throw "MQTT network path probe entry is missing: $mqttPathProbeCmd"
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
    "WifiSsidPreset",
    "CandidateConfigPath",
    "Get-LocalProvisioningCandidatePath",
    "Import-LocalProvisioningCandidate",
    "System.Security.Cryptography.ProtectedData",
    "DataProtectionScope",
    "CurrentUser",
    "USERPROFILE",
    "provisioning-candidate.dat",
    "wifi_password_configured",
    "mqtt_password_configured",
    "Confirm-PlainMqttOnly",
    "MqttHostPreset",
    "MqttPortPreset",
    "MqttUsernamePreset",
    "GatewayIdPreset",
    "PlainMqttPreset",
    "Invoke-HttpRequestWithRetry",
    "host_wifi_reconnect_required",
    "host_wifi_reconnected",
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

$setupScript = Get-Content -LiteralPath $setupScriptPath -Raw
$setupMarkers = @(
    "Set-ProvisioningLocalCandidate",
    "Read-Host `$Prompt -AsSecureString",
    "System.Security.Cryptography.ProtectedData",
    "DataProtectionScope",
    "CurrentUser",
    "wifi_password_configured",
    "mqtt_password_configured",
    "MqttFromServerEnv",
    "Read-DotEnvValues",
    "MQTT_GATEWAY_PASSWORD",
    "MQTT_PASSWORD",
    "ValidateOnly"
)
foreach ($marker in $setupMarkers) {
    if (-not $setupScript.Contains($marker)) {
        throw "Local candidate setup marker missing: $marker"
    }
}
if ($setupScript -match '\[string\]\$WifiPassword') {
    throw "Local candidate setup must not accept Wi-Fi passwords as arguments"
}
if ($setupScript -match '\[string\]\$MqttPassword') {
    throw "Local candidate setup must not accept MQTT passwords as arguments"
}
if ($setupScript -match 'Write-(Host|Output).*\$mqttPassword') {
    throw "Local candidate setup must not print MQTT password values"
}

& $ScriptPath -Mode ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Provisioning acceptance ValidateOnly mode failed"
}

& $setupScriptPath -ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Local candidate setup ValidateOnly mode failed"
}

& $mqttPathProbe -ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "MQTT network path probe ValidateOnly mode failed"
}

Write-Output "provisioning acceptance contract passed"
