#requires -Version 7.0

# Set-ProvisioningLocalCandidate.ps1 stores test credentials for this user only.

[CmdletBinding()]
param(
    [ValidateSet("All", "WifiOnly", "MqttOnly", "MqttFromServerEnv", "Status")]
    [string]$Mode = "All",
    [string]$WifiSsid = "qyn",
    [string]$MqttHost = "8.163.110.27",
    [int]$MqttPort = 1883,
    [string]$MqttUsername = "iot_user",
    [string]$GatewayId = "gw-001",
    [string]$CandidateConfigPath = "",
    [string]$ServerEnvPath = "",
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

function Get-CandidatePath {
    param([string]$OverridePath)

    if (-not [string]::IsNullOrWhiteSpace($OverridePath)) {
        return [System.IO.Path]::GetFullPath($OverridePath)
    }
    if ([string]::IsNullOrWhiteSpace($env:USERPROFILE)) {
        throw "USERPROFILE is unavailable; cannot resolve the local candidate"
    }
    return Join-Path $env:USERPROFILE ".iot-home\provisioning-candidate.dat"
}

function Get-CandidateEntropy {
    return [System.Text.Encoding]::UTF8.GetBytes(
        "IoT-Home.ProvisioningCandidate.v1")
}

function Read-SecretText {
    param([string]$Prompt)

    $secure = Read-Host $Prompt -AsSecureString
    if ($null -eq $secure) {
        throw "Secure input is unavailable; run this script in Windows Terminal"
    }
    $bstr = [System.Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure)
    if ($bstr -eq [IntPtr]::Zero) {
        throw "Unable to allocate secure password input"
    }
    try {
        return [System.Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr)
    } finally {
        [System.Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr)
    }
}

function Read-LocalCandidate {
    param([string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return $null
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
    } catch {
        throw (
            "Existing local candidate cannot be decrypted for this user. " +
            "Remove $Path and run this setup again.")
    } finally {
        if ($null -ne $plainBytes) {
            [System.Array]::Clear($plainBytes, 0, $plainBytes.Length)
        }
        [System.Array]::Clear($encryptedBytes, 0, $encryptedBytes.Length)
    }
}

function Write-LocalCandidate {
    param([string]$Path, $Candidate)

    Add-Type -AssemblyName System.Security
    $json = $Candidate | ConvertTo-Json -Compress
    $plainBytes = [System.Text.Encoding]::UTF8.GetBytes($json)
    $encryptedBytes = $null
    $temporaryPath = "$Path.new-$PID"
    try {
        $encryptedBytes = [System.Security.Cryptography.ProtectedData]::Protect(
            $plainBytes,
            (Get-CandidateEntropy),
            [System.Security.Cryptography.DataProtectionScope]::CurrentUser)
        $directory = Split-Path -Parent $Path
        New-Item -ItemType Directory -Force -Path $directory | Out-Null
        [System.IO.File]::WriteAllBytes($temporaryPath, $encryptedBytes)
        [System.IO.File]::Move($temporaryPath, $Path, $true)
    } finally {
        [System.Array]::Clear($plainBytes, 0, $plainBytes.Length)
        if ($null -ne $encryptedBytes) {
            [System.Array]::Clear($encryptedBytes, 0, $encryptedBytes.Length)
        }
        if (Test-Path -LiteralPath $temporaryPath -PathType Leaf) {
            [System.IO.File]::Delete($temporaryPath)
        }
        $json = $null
    }
}

function Test-Wpa2Password {
    param([string]$Value)

    if ([string]::IsNullOrEmpty($Value)) {
        return $false
    }
    $byteCount = [System.Text.Encoding]::UTF8.GetByteCount($Value)
    return ($byteCount -ge 8 -and $byteCount -le 63)
}

function Read-DotEnvValues {
    param([string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Server environment file is missing: $Path"
    }
    $values = @{}
    foreach ($line in [System.IO.File]::ReadAllLines($Path)) {
        $text = $line.Trim()
        if ([string]::IsNullOrWhiteSpace($text) -or $text.StartsWith("#")) {
            continue
        }
        if ($text.StartsWith("export ")) {
            $text = $text.Substring(7).TrimStart()
        }
        $separator = $text.IndexOf("=")
        if ($separator -le 0) {
            continue
        }
        $key = $text.Substring(0, $separator).Trim()
        $value = $text.Substring($separator + 1).Trim()
        if ($value.Length -ge 2 -and
            (($value.StartsWith('"') -and $value.EndsWith('"')) -or
             ($value.StartsWith("'") -and $value.EndsWith("'")))) {
            $value = $value.Substring(1, $value.Length - 2)
        }
        $values[$key] = $value
    }
    return $values
}

function Test-CandidateProperty {
    param($Candidate, [string]$Name)

    return ($null -ne $Candidate -and
        ($Candidate.PSObject.Properties.Name -contains $Name))
}

if ($ValidateOnly) {
    Write-Output "local provisioning candidate setup validation passed"
    exit 0
}
if ($MqttPort -lt 1 -or $MqttPort -gt 65535) {
    throw "MqttPort must be between 1 and 65535"
}
if ([string]::IsNullOrWhiteSpace($MqttHost)) {
    throw "MqttHost must not be empty"
}

$path = Get-CandidatePath -OverridePath $CandidateConfigPath
$existing = Read-LocalCandidate -Path $path

if ($Mode -eq "Status") {
    if ($null -eq $existing) {
        Write-Output "candidate_present=false"
        exit 1
    }
    Write-Output (
        "candidate_present=true wifi_ssid={0} wifi_secret={1} mqtt_secret={2}" -f
        $existing.wifi_ssid,
        [bool]$existing.wifi_password_configured,
        [bool]$existing.mqtt_password_configured)
    exit 0
}

if ([string]::IsNullOrWhiteSpace($WifiSsid) -and
    (Test-CandidateProperty $existing "wifi_ssid")) {
    $WifiSsid = [string]$existing.wifi_ssid
}
if ([string]::IsNullOrWhiteSpace($MqttHost) -and
    (Test-CandidateProperty $existing "mqtt_host")) {
    $MqttHost = [string]$existing.mqtt_host
}
if ($MqttPort -le 0 -and
    (Test-CandidateProperty $existing "mqtt_port")) {
    $MqttPort = [int]$existing.mqtt_port
}
if ([string]::IsNullOrWhiteSpace($MqttUsername) -and
    (Test-CandidateProperty $existing "mqtt_username")) {
    $MqttUsername = [string]$existing.mqtt_username
}
if ([string]::IsNullOrWhiteSpace($GatewayId) -and
    (Test-CandidateProperty $existing "gateway_id")) {
    $GatewayId = [string]$existing.gateway_id
}

$wifiPassword = $null
$wifiConfigured = $false
if ($Mode -eq "All" -or $Mode -eq "WifiOnly") {
    if ([string]::IsNullOrWhiteSpace($WifiSsid)) {
        throw "WifiSsid must not be empty"
    }
    $wifiPassword = Read-SecretText "Wi-Fi password"
    if ([string]::IsNullOrEmpty($wifiPassword) -and
        (Test-CandidateProperty $existing "wifi_password_configured") -and
        [bool]$existing.wifi_password_configured -and
        (Test-CandidateProperty $existing "wifi_password")) {
        $wifiPassword = [string]$existing.wifi_password
    }
    if (-not (Test-Wpa2Password $wifiPassword)) {
        throw "Wi-Fi password must be 8 to 63 UTF-8 bytes"
    }
    $wifiConfigured = $true
} elseif ((Test-CandidateProperty $existing "wifi_password_configured") -and
    [bool]$existing.wifi_password_configured -and
    (Test-CandidateProperty $existing "wifi_password")) {
    $wifiPassword = [string]$existing.wifi_password
    $wifiConfigured = $true
}

$mqttPassword = $null
$mqttConfigured = $false
if ($Mode -eq "MqttFromServerEnv") {
    $serverEnv = $ServerEnvPath
    if ([string]::IsNullOrWhiteSpace($serverEnv)) {
        $serverEnv = Join-Path $PSScriptRoot "..\..\server\.env"
    }
    $serverEnv = [System.IO.Path]::GetFullPath($serverEnv)
    $values = Read-DotEnvValues -Path $serverEnv

    $gatewayPassword = [string]$values["MQTT_GATEWAY_PASSWORD"]
    $legacyPassword = [string]$values["MQTT_PASSWORD"]
    if (-not [string]::IsNullOrEmpty($gatewayPassword)) {
        $mqttPassword = $gatewayPassword
        if (-not [string]::IsNullOrWhiteSpace($values["MQTT_GATEWAY_USER"])) {
            $MqttUsername = [string]$values["MQTT_GATEWAY_USER"]
        }
        if (-not [string]::IsNullOrWhiteSpace($values["MQTT_GATEWAY_ID"])) {
            $GatewayId = [string]$values["MQTT_GATEWAY_ID"]
        }
    } elseif (-not [string]::IsNullOrEmpty($legacyPassword)) {
        $mqttPassword = $legacyPassword
        if (-not [string]::IsNullOrWhiteSpace($values["MQTT_USER"])) {
            $MqttUsername = [string]$values["MQTT_USER"]
        }
    } else {
        $values.Clear()
        throw "server/.env does not contain MQTT gateway or legacy password"
    }
    $values.Clear()
    $serverEnv = $null
    $gatewayPassword = $null
    $legacyPassword = $null
    $mqttConfigured = $true
} elseif ($Mode -eq "All" -or $Mode -eq "MqttOnly") {
    $mqttPassword = Read-SecretText "MQTT password (blank allowed)"
    $mqttConfigured = $true
} elseif ((Test-CandidateProperty $existing "mqtt_password_configured") -and
    [bool]$existing.mqtt_password_configured -and
    (Test-CandidateProperty $existing "mqtt_password")) {
    $mqttPassword = [string]$existing.mqtt_password
    $mqttConfigured = $true
}

if (-not $wifiConfigured) {
    throw "Wi-Fi credentials are not configured; use -Mode All or WifiOnly"
}

$candidate = [ordered]@{
    version = 1
    wifi_ssid = $WifiSsid
    wifi_password = $wifiPassword
    wifi_password_configured = $wifiConfigured
    open_network = $false
    mqtt_host = $MqttHost
    mqtt_port = $MqttPort
    mqtt_tls = $false
    mqtt_username = $MqttUsername
    mqtt_password = $mqttPassword
    mqtt_password_configured = $mqttConfigured
    gateway_id = $GatewayId
}

Write-LocalCandidate -Path $path -Candidate $candidate
$wifiPassword = $null
$mqttPassword = $null
$candidate = $null
[GC]::Collect()

Write-Output (
    "candidate_saved=true wifi_ssid={0} wifi_secret=true mqtt_secret={1}" -f
    $WifiSsid, $mqttConfigured)
Write-Output "candidate_path=$path"
