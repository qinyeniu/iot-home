#requires -Version 7.0

# Exercises on/off through MQTT and captures COM output without exposing secrets.

[CmdletBinding()]
param(
    [string]$CandidateConfigPath = "",
    [string]$PythonPath = "python",
    [string]$SerialPort = "COM6",
    [string]$GatewayId = "gw-001",
    [string]$NodeId = "zb-c49d",
    [int]$TimeoutSeconds = 25,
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

if ($TimeoutSeconds -lt 5 -or $TimeoutSeconds -gt 60) {
    throw "TimeoutSeconds must be between 5 and 60"
}
if ($NodeId -notmatch '^zb-[0-9A-Fa-f]{4}$') {
    throw "NodeId must use the form zb-XXXX"
}

$probePath = Join-Path $PSScriptRoot "provisioning_cloud_control_probe.py"
if (-not (Test-Path -LiteralPath $probePath -PathType Leaf)) {
    throw "Cloud control probe Python helper is missing: $probePath"
}

if ($ValidateOnly) {
    $source = Get-Content -LiteralPath $PSCommandPath -Raw
    foreach ($marker in @(
        "DataProtectionScope",
        "IOT_CLOUD_MQTT_PASSWORD",
        "provisioning_cloud_control_probe.py"
    )) {
        if (-not $source.Contains($marker)) {
            throw "Cloud control probe marker missing: $marker"
        }
    }
    $python = Get-Content -LiteralPath $probePath -Raw
    foreach ($marker in @(
        "cmd_ack",
        "telemetry",
        "publish_command",
        "serial.Serial",
        "on_off"
    )) {
        if (-not $python.Contains($marker)) {
            throw "Cloud control Python marker missing: $marker"
        }
    }
    if ($source -match 'netsh\s+wlan\s+(connect|disconnect|add|delete)') {
        throw "Cloud control probe must not change the host WLAN"
    }
    Write-Output "provisioning cloud control probe validation passed"
    exit 0
}

$candidate = Read-LocalCandidate -Path (Get-CandidatePath $CandidateConfigPath)
if ($null -eq $candidate -or
    -not [bool]$candidate.mqtt_password_configured -or
    [string]::IsNullOrEmpty([string]$candidate.mqtt_password)) {
    throw "Local provisioning candidate does not contain MQTT credentials"
}

$startedAt = Get-Date
$logDirectory = Join-Path $PSScriptRoot "logs"
New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
$stamp = $startedAt.ToString("yyyyMMdd-HHmmss")
$consoleLog = Join-Path $logDirectory "provisioning-cloud-control-$stamp.log"
$serialLog = Join-Path $logDirectory "provisioning-cloud-control-$stamp.serial.log"

$env:IOT_CLOUD_MQTT_HOST = [string]$candidate.mqtt_host
$env:IOT_CLOUD_MQTT_PORT = [string]$candidate.mqtt_port
$env:IOT_CLOUD_MQTT_USERNAME = [string]$candidate.mqtt_username
$env:IOT_CLOUD_MQTT_PASSWORD = [string]$candidate.mqtt_password
$env:IOT_CLOUD_MQTT_TLS = ([bool]$candidate.mqtt_tls).ToString().ToLowerInvariant()
$env:IOT_CLOUD_SERIAL_PORT = $SerialPort
$env:IOT_CLOUD_GATEWAY_ID = $GatewayId
$env:IOT_CLOUD_NODE_ID = $NodeId.ToLowerInvariant()
$env:IOT_CLOUD_TIMEOUT = [string]$TimeoutSeconds
$env:IOT_CLOUD_SERIAL_LOG = $serialLog

$probeExitCode = 1
try {
    $probeOutput = & $PythonPath $probePath 2>&1
    $probeExitCode = $LASTEXITCODE
} finally {
    Remove-Item Env:IOT_CLOUD_MQTT_HOST,
        Env:IOT_CLOUD_MQTT_PORT,
        Env:IOT_CLOUD_MQTT_USERNAME,
        Env:IOT_CLOUD_MQTT_PASSWORD,
        Env:IOT_CLOUD_MQTT_TLS,
        Env:IOT_CLOUD_SERIAL_PORT,
        Env:IOT_CLOUD_GATEWAY_ID,
        Env:IOT_CLOUD_NODE_ID,
        Env:IOT_CLOUD_TIMEOUT,
        Env:IOT_CLOUD_SERIAL_LOG -ErrorAction SilentlyContinue
    $candidate = $null
}

$logLines = @(
    "IoT-Home provisioning cloud control probe",
    "started_at=$($startedAt.ToString('o'))",
    "current_ssid=$(Get-CurrentWifiSsid)",
    "serial_port=$SerialPort",
    "gateway_id=$GatewayId",
    "node_id=$($NodeId.ToLowerInvariant())"
) + @($probeOutput | ForEach-Object { [string]$_ })
[System.IO.File]::WriteAllLines(
    $consoleLog,
    $logLines,
    [System.Text.UTF8Encoding]::new($false))
$logLines | ForEach-Object { Write-Output $_ }
Write-Output "console_log=$consoleLog"
Write-Output "serial_log=$serialLog"
exit $probeExitCode
