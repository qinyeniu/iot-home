#requires -Version 7.0

# Tests the current host network path to the provisioning MQTT broker.

[CmdletBinding()]
param(
    [string]$CandidateConfigPath = "",
    [string]$PythonPath = "python",
    [int]$TimeoutSeconds = 12,
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

function Get-CandidatePath {
    param([string]$OverridePath)

    if (-not [string]::IsNullOrWhiteSpace($OverridePath)) {
        return [System.IO.Path]::GetFullPath($OverridePath)
    }
    if ([string]::IsNullOrWhiteSpace($env:USERPROFILE)) {
        throw "USERPROFILE is unavailable"
    }
    return Join-Path $env:USERPROFILE ".iot-home\provisioning-candidate.dat"
}

function Get-CandidateEntropy {
    return [System.Text.Encoding]::UTF8.GetBytes(
        "IoT-Home.ProvisioningCandidate.v1")
}

function Read-LocalCandidate {
    param([string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Local provisioning candidate is missing: $Path"
    }

    Add-Type -AssemblyName System.Security
    $encryptedBytes = [System.IO.File]::ReadAllBytes($Path)
    $plainBytes = $null
    try {
        $plainBytes = [System.Security.Cryptography.ProtectedData]::Unprotect(
            $encryptedBytes,
            (Get-CandidateEntropy),
            [System.Security.Cryptography.DataProtectionScope]::CurrentUser)
        $json = [System.Text.Encoding]::UTF8.GetString($plainBytes)
        return ($json | ConvertFrom-Json)
    } finally {
        if ($null -ne $plainBytes) {
            [System.Array]::Clear($plainBytes, 0, $plainBytes.Length)
        }
        [System.Array]::Clear($encryptedBytes, 0, $encryptedBytes.Length)
        $json = $null
    }
}

function Get-CurrentWifiSsid {
    $line = netsh wlan show interfaces |
        Where-Object { $_ -match '^\s*SSID\s*:\s*(.+)$' } |
        Select-Object -First 1
    if ($null -eq $line) {
        return "<disconnected>"
    }
    return $Matches[1].Trim()
}

if ($TimeoutSeconds -lt 3 -or $TimeoutSeconds -gt 60) {
    throw "TimeoutSeconds must be between 3 and 60"
}

$probePath = Join-Path $PSScriptRoot "provisioning_mqtt_path_probe.py"
if (-not (Test-Path -LiteralPath $probePath -PathType Leaf)) {
    throw "MQTT path probe Python helper is missing: $probePath"
}

if ($ValidateOnly) {
    $source = Get-Content -LiteralPath $PSCommandPath -Raw
    $markers = @(
        "System.Security.Cryptography.ProtectedData",
        "DataProtectionScope",
        "CurrentUser",
        "mqtt_password_configured",
        "provisioning_mqtt_path_probe.py"
    )
    foreach ($marker in $markers) {
        if (-not $source.Contains($marker)) {
            throw "MQTT path probe marker missing: $marker"
        }
    }
    $python = Get-Content -LiteralPath $probePath -Raw
    foreach ($marker in @("tcp_reachable", "mqtt_connect", "paho.mqtt.client")) {
        if (-not $python.Contains($marker)) {
            throw "MQTT path probe Python marker missing: $marker"
        }
    }
    if ($source -match 'netsh\s+wlan\s+(connect|disconnect|add|delete)') {
        throw "MQTT path probe must not change the host WLAN"
    }
    Write-Output "provisioning MQTT path probe validation passed"
    exit 0
}

$candidatePath = Get-CandidatePath -OverridePath $CandidateConfigPath
$candidate = Read-LocalCandidate -Path $candidatePath
if ($null -eq $candidate -or
    -not [bool]$candidate.mqtt_password_configured -or
    [string]::IsNullOrEmpty([string]$candidate.mqtt_password)) {
    throw "Local provisioning candidate does not contain MQTT credentials"
}

$mqttHost = [string]$candidate.mqtt_host
$mqttPort = [int]$candidate.mqtt_port
$mqttUsername = [string]$candidate.mqtt_username
$mqttPassword = [string]$candidate.mqtt_password
$mqttTls = [bool]$candidate.mqtt_tls
$currentSsid = Get-CurrentWifiSsid
$startedAt = Get-Date

if ([string]::IsNullOrWhiteSpace($mqttHost) -or $mqttPort -le 0) {
    throw "Local provisioning candidate has invalid MQTT host or port"
}

$env:IOT_MQTT_PATH_HOST = $mqttHost
$env:IOT_MQTT_PATH_PORT = [string]$mqttPort
$env:IOT_MQTT_PATH_USERNAME = $mqttUsername
$env:IOT_MQTT_PATH_PASSWORD = $mqttPassword
$env:IOT_MQTT_PATH_TLS = $mqttTls.ToString().ToLowerInvariant()
$env:IOT_MQTT_PATH_TIMEOUT = [string]$TimeoutSeconds

$probeExitCode = 1
try {
    $probeOutput = & $PythonPath $probePath 2>&1
    $probeExitCode = $LASTEXITCODE
} finally {
    Remove-Item Env:IOT_MQTT_PATH_HOST,
        Env:IOT_MQTT_PATH_PORT,
        Env:IOT_MQTT_PATH_USERNAME,
        Env:IOT_MQTT_PATH_PASSWORD,
        Env:IOT_MQTT_PATH_TLS,
        Env:IOT_MQTT_PATH_TIMEOUT -ErrorAction SilentlyContinue
    $mqttPassword = $null
    $candidate = $null
}

$logLines = @(
    "IoT-Home provisioning MQTT path probe",
    "started_at=$($startedAt.ToString('o'))",
    "current_ssid=$currentSsid"
) + @($probeOutput | ForEach-Object { [string]$_ })
$logDirectory = Join-Path $PSScriptRoot "logs"
New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
$logPath = Join-Path $logDirectory (
    "provisioning-mqtt-path-$($startedAt.ToString('yyyyMMdd-HHmmss')).log")
[System.IO.File]::WriteAllLines(
    $logPath,
    $logLines,
    [System.Text.UTF8Encoding]::new($false))
$logLines | ForEach-Object { Write-Output $_ }
Write-Output "log_path=$logPath"
exit $probeExitCode
