#requires -Version 7.0

[CmdletBinding()]
param(
    [ValidateSet(
        "Interactive",
        "ReadOnly",
        "Failure",
        "SuccessNoCommit",
        "Commit",
        "CompleteFlow",
        "VerifyProvisioning",
        "ValidateOnly"
    )]
    [string]$Mode = "Interactive",
    [string]$BaseUri = "http://192.168.4.1",
    [string]$ExpectedSsidPrefix = "IoT-Home-",
    [int]$HttpTimeoutSec = 8,
    [int]$StateTimeoutSec = 180,
    [string]$WifiSsidPreset = "",
    [string]$MqttHostPreset = "",
    [int]$MqttPortPreset = 0,
    [string]$MqttUsernamePreset = "",
    [string]$GatewayIdPreset = "",
    [string]$CandidateConfigPath = "",
    [switch]$PlainMqttPreset
)

$ErrorActionPreference = "Stop"

$script:LogPath = $null
$script:UserSensitiveValues =
    [System.Collections.Generic.List[string]]::new()

function Get-LocalProvisioningCandidatePath {
    param([string]$OverridePath)

    if (-not [string]::IsNullOrWhiteSpace($OverridePath)) {
        return [System.IO.Path]::GetFullPath($OverridePath)
    }
    if ([string]::IsNullOrWhiteSpace($env:USERPROFILE)) {
        throw "USERPROFILE is unavailable; cannot resolve the local candidate"
    }
    return Join-Path $env:USERPROFILE ".iot-home\provisioning-candidate.dat"
}

function Get-LocalCandidateEntropy {
    return [System.Text.Encoding]::UTF8.GetBytes(
        "IoT-Home.ProvisioningCandidate.v1")
}

function Import-LocalProvisioningCandidate {
    param([string]$Path)

    if ([string]::IsNullOrWhiteSpace($Path) -or
        -not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return $null
    }

    Add-Type -AssemblyName System.Security
    $encryptedBytes = [System.IO.File]::ReadAllBytes($Path)
    $plainBytes = $null
    try {
        $plainBytes = [System.Security.Cryptography.ProtectedData]::Unprotect(
            $encryptedBytes,
            (Get-LocalCandidateEntropy),
            [System.Security.Cryptography.DataProtectionScope]::CurrentUser)
        $json = [System.Text.Encoding]::UTF8.GetString($plainBytes)
        $candidate = $json | ConvertFrom-Json
    } catch {
        throw (
            "Local provisioning candidate cannot be decrypted for this " +
            "Windows user; run Set-ProvisioningLocalCandidate.cmd again")
    } finally {
        if ($null -ne $plainBytes) {
            [System.Array]::Clear($plainBytes, 0, $plainBytes.Length)
        }
        [System.Array]::Clear($encryptedBytes, 0, $encryptedBytes.Length)
    }

    if ($null -eq $candidate -or
        -not ($candidate.PSObject.Properties.Name -contains "wifi_ssid")) {
        throw "Local provisioning candidate has an unsupported format"
    }
    return $candidate
}

function Add-UserSensitiveValue {
    param([string]$Value)

    if (-not [string]::IsNullOrWhiteSpace($Value)) {
        $script:UserSensitiveValues.Add($Value)
    }
}

function Assert-LogHasNoSecrets {
    if ([string]::IsNullOrWhiteSpace($script:LogPath) -or
        -not (Test-Path -LiteralPath $script:LogPath -PathType Leaf)) {
        return
    }

    $logText = Get-Content -LiteralPath $script:LogPath -Raw
    foreach ($value in $script:UserSensitiveValues) {
        if ($value.Length -ge 4 -and
            $logText.Contains($value, [System.StringComparison]::Ordinal)) {
            throw "Log redaction check failed"
        }
    }
}

function Write-Log {
    param([string]$Message)

    $line = "{0:yyyy-MM-ddTHH:mm:ss.fffzzz} {1}" -f (Get-Date), $Message
    Add-Content -LiteralPath $script:LogPath -Value $line -Encoding UTF8
    Write-Host $line
}

function Initialize-Log {
    $logDirectory = Join-Path $PSScriptRoot "logs"
    New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null

    $stamp = Get-Date -Format "yyyyMMdd-HHmmss"
    $script:LogPath = Join-Path $logDirectory (
        "provisioning-acceptance-$Mode-$stamp.log")
    Set-Content -LiteralPath $script:LogPath -Encoding UTF8 -Value (
        "IoT-Home provisioning acceptance")
    Write-Log "mode=$Mode base_uri=$BaseUri"
}

function Get-CurrentSsid {
    $wlanOutput = & netsh wlan show interfaces
    if ($LASTEXITCODE -ne 0) {
        throw "Unable to read the current WLAN state"
    }

    $match = [regex]::Match(
        ($wlanOutput -join "`n"),
        "(?m)^\s*SSID\s*:\s*(.+?)\s*$")
    if (-not $match.Success) {
        throw "The host is not connected to a WLAN"
    }
    return $match.Groups[1].Value.Trim()
}

function Assert-IotHomeWifi {
    $ssid = Get-CurrentSsid
    if (-not $ssid.StartsWith(
            $ExpectedSsidPrefix,
            [System.StringComparison]::Ordinal)) {
        throw "Connect the host to $ExpectedSsidPrefix<device suffix> first"
    }
    Write-Log "current_ssid=$ssid"
}

function Invoke-HttpRequestWithRetry {
    param(
        [hashtable]$Parameters,
        [string]$Label,
        [int]$TimeoutSec = $StateTimeoutSec
    )

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $attempt = 0
    $wifiHintShown = $false
    while ($true) {
        try {
            return Invoke-WebRequest @Parameters
        } catch {
            $attempt++
            if ((Get-Date) -ge $deadline) {
                Write-Log "retry_exhausted label=$Label attempts=$attempt"
                throw
            }
            $retrySsid = ""
            try {
                $retrySsid = Get-CurrentSsid
            } catch {
                $retrySsid = "<disconnected>"
            }
            $onExpectedWifi = $retrySsid.StartsWith(
                $ExpectedSsidPrefix,
                [System.StringComparison]::Ordinal)
            if (-not $onExpectedWifi -and -not $wifiHintShown) {
                $remainingSec = [Math]::Max(
                    0,
                    [int](($deadline - (Get-Date)).TotalSeconds))
                Write-Log (
                    "host_wifi_reconnect_required current_ssid={0} " +
                    "expected_prefix={1} remaining_sec={2}" -f
                    $retrySsid, $ExpectedSsidPrefix, $remainingSec)
                Write-Host ""
                Write-Host "网关切换 Wi-Fi 信道后，配网 AP 可能暂时断开。"
                Write-Host "请立即重新连接 ${ExpectedSsidPrefix}* 并保持连接；当前仍会等待约 $remainingSec 秒。"
                Write-Host "仍可直接按当前控制台继续，不需要重启脚本。"
                $wifiHintShown = $true
            } elseif ($onExpectedWifi -and $wifiHintShown) {
                Write-Log "host_wifi_reconnected ssid=$retrySsid"
                $wifiHintShown = $false
            }
            $delaySec = [Math]::Min(3, $attempt)
            Write-Log (
                "retry label={0} attempt={1} error={2}" -f
                $Label,
                $attempt,
                $_.Exception.Message)
            Start-Sleep -Seconds $delaySec
        }
    }
}

function Invoke-JsonRequest {
    param(
        [string]$Method,
        [string]$Path,
        [string]$Body = $null,
        [string]$ContentType = "application/json",
        [switch]$Retry
    )

    $started = [System.Diagnostics.Stopwatch]::StartNew()
    $parameters = @{
        Uri = "$BaseUri$Path"
        Method = $Method
        TimeoutSec = $HttpTimeoutSec
        SkipHttpErrorCheck = $true
        NoProxy = $true
        ErrorAction = "Stop"
    }
    if ($null -ne $Body) {
        $parameters.Body = $Body
        $parameters.ContentType = $ContentType
    }

    Write-Log "request method=$Method path=$Path"
    if ($Retry) {
        $response = Invoke-HttpRequestWithRetry `
            -Parameters $parameters -Label "$Method $Path"
    } else {
        $response = Invoke-WebRequest @parameters
    }
    $started.Stop()

    $text = [string]$response.Content
    $data = $null
    if (-not [string]::IsNullOrWhiteSpace($text)) {
        try {
            $data = $text | ConvertFrom-Json
        } catch {
            $data = $null
        }
    }

    Write-Log (
        "response method=$Method path=$Path http={0} elapsed_ms={1} bytes={2}" -f
        [int]$response.StatusCode,
        $started.ElapsedMilliseconds,
        $text.Length)

    return [pscustomobject]@{
        StatusCode = [int]$response.StatusCode
        Text = $text
        Data = $data
    }
}

function Format-StatusSummary {
    param($Status)

    if ($null -eq $Status) {
        return "status=null"
    }

    $testId = [string]$Status.test_id
    $tests = ""
    if ($null -ne $Status.tests) {
        $tests = "steps={0}/{1}/{2}" -f
            $Status.tests.input,
            $Status.tests.wifi,
            $Status.tests.mqtt
    }

    $errors = @()
    foreach ($item in @($Status.errors)) {
        if ($null -ne $item) {
            $errors += "{0}:{1}" -f $item.code, $item.field
        }
    }

    return (
        "state={0} can_commit={1} test_id={2} {3} errors={4}" -f
        $Status.state,
        $Status.can_commit,
        $testId,
        $tests,
        ($errors -join ","))
}

function Get-ProvisioningStatus {
    param(
        [switch]$NoLog,
        [int]$TimeoutSec = $StateTimeoutSec
    )

    $response = Invoke-JsonRequest -Method "GET" `
        -Path "/api/provision/status" -Retry -TimeoutSec $TimeoutSec
    if ($response.StatusCode -ne 200 -or $null -eq $response.Data) {
        throw "Provisioning status did not return HTTP 200 JSON"
    }

    $forbiddenKeys = @("wifi_password", "mqtt_password")
    foreach ($key in $forbiddenKeys) {
        if ($response.Text.Contains($key, [System.StringComparison]::Ordinal)) {
            throw "Provisioning status exposed forbidden key $key"
        }
    }

    if (-not $NoLog) {
        Write-Log ("status " + (Format-StatusSummary $response.Data))
    }
    return $response.Data
}

function Wait-ForState {
    param(
        [string]$ExpectedState,
        [int]$TimeoutSec = $StateTimeoutSec
    )

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $lastSummary = ""
    do {
        $status = Get-ProvisioningStatus -NoLog
        $summary = Format-StatusSummary $status
        if ($summary -ne $lastSummary) {
            Write-Log "wait $summary"
            $lastSummary = $summary
        }
        if ([string]$status.state -eq $ExpectedState) {
            return $status
        }
        if ($ExpectedState -eq "test_passed" -and
            [string]$status.state -eq "test_failed") {
            $errorDetail = @(
                foreach ($item in @($status.errors)) {
                    if ($null -ne $item) {
                        "{0}:{1}" -f $item.code, $item.field
                    }
                }
            ) -join ","
            if ([string]::IsNullOrWhiteSpace($errorDetail)) {
                $errorDetail = "unknown"
            }
            throw (
                "Provisioning test entered test_failed before test_passed: " +
                $errorDetail)
        }
        Start-Sleep -Milliseconds 750
    } while ((Get-Date) -lt $deadline)

    throw "Timed out waiting for state $ExpectedState"
}

function Invoke-CancelRequest {
    param([string]$TestId = $null)

    $body = $null
    if (-not [string]::IsNullOrWhiteSpace($TestId)) {
        $body = @{ test_id = $TestId } | ConvertTo-Json -Compress
    }
    $response = Invoke-JsonRequest -Method "POST" `
        -Path "/api/provision/cancel" -Body $body
    if ($response.StatusCode -ne 200) {
        throw "Cancel returned HTTP $($response.StatusCode)"
    }
    return $response.Data
}

function Ensure-Waiting {
    $status = Get-ProvisioningStatus
    if ([string]$status.state -eq "waiting") {
        return
    }

    Write-Log "reset non-waiting session state=$($status.state)"
    $null = Invoke-CancelRequest -TestId ([string]$status.test_id)
    $null = Wait-ForState -ExpectedState "waiting" -TimeoutSec 12
}

function Invoke-TestRequest {
    param([string]$Body)

    $response = Invoke-JsonRequest -Method "POST" `
        -Path "/api/provision/test" -Body $Body
    if ($response.StatusCode -ne 202 -or $null -eq $response.Data) {
        throw "Test request returned HTTP $($response.StatusCode)"
    }

    $testId = [string]$response.Data.test_id
    if ([string]::IsNullOrWhiteSpace($testId)) {
        throw "Test request did not return test_id"
    }
    Write-Log "test_queued test_id=$testId"
    return $testId
}

function New-InvalidCandidateBody {
    return (
        [ordered]@{
            wifi_ssid = "IoT-Home-NoSuchAP"
            wifi_password = "invalid-pass"
            open_network = $false
            mqtt_host = "mqtt.invalid"
            mqtt_port = 1883
            mqtt_tls = $false
            mqtt_username = ""
            mqtt_password = ""
            gateway_id = "gw-test"
        } | ConvertTo-Json -Compress)
}

function Read-DefaultValue {
    param(
        [string]$Prompt,
        [string]$DefaultValue
    )

    $value = Read-Host "$Prompt [$DefaultValue]"
    if ([string]::IsNullOrWhiteSpace($value)) {
        return $DefaultValue
    }
    return $value.Trim()
}

function Read-PlainSecret {
    param([string]$Prompt)

    $secure = Read-Host $Prompt -AsSecureString
    if ($null -eq $secure) {
        throw (
            "Secure input is unavailable. Run the .cmd from Windows " +
            "Terminal so the password prompt has an interactive console.")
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

function Test-Wpa2Password {
    param([string]$Value)

    if ([string]::IsNullOrEmpty($Value)) {
        return $false
    }
    $byteCount = [System.Text.Encoding]::UTF8.GetByteCount($Value)
    return ($byteCount -ge 8 -and $byteCount -le 63)
}

function Read-WifiPassword {
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        $value = Read-PlainSecret "Wi-Fi password (blank for open)"
        if ([string]::IsNullOrEmpty($value)) {
            return ""
        }
        if (Test-Wpa2Password $value) {
            Add-UserSensitiveValue $value
            return $value
        }

        Write-Warning (
            "WPA2 password must be 8 to 63 UTF-8 bytes; attempt {0}/3" -f
            $attempt)
        $value = $null
    }
    throw "WPA2 password was not accepted after 3 attempts"
}

function Test-ObjectProperty {
    param($Object, [string]$Name)

    return ($null -ne $Object -and
        ($Object.PSObject.Properties.Name -contains $Name))
}

function Confirm-PlainMqttOnly {
    while ($true) {
        $tlsText = Read-DefaultValue "Use MQTT TLS (y/N)" "N"
        if ($tlsText -match "^(?i)n$") {
            return
        }
        if ($tlsText -match "^(?i)y$") {
            Write-Warning (
                "This MVP build does not support MQTT TLS during provisioning")
            Write-Host "Choose N to continue with plain MQTT."
            continue
        }
        Write-Warning "Enter Y or N."
    }
}

function Read-CandidateBody {
    Write-Host "Enter a 2.4 GHz Wi-Fi and reachable plain MQTT broker."
    Write-Host "Passwords are read from local DPAPI storage or prompted securely."

    $localCandidatePath = Get-LocalProvisioningCandidatePath `
        -OverridePath $CandidateConfigPath
    $localCandidate = Import-LocalProvisioningCandidate `
        -Path $localCandidatePath
    $localFields = @()

    $wifiSsid = $WifiSsidPreset.Trim()
    if ([string]::IsNullOrWhiteSpace($wifiSsid) -and
        (Test-ObjectProperty $localCandidate "wifi_ssid")) {
        $wifiSsid = ([string]$localCandidate.wifi_ssid).Trim()
        if (-not [string]::IsNullOrWhiteSpace($wifiSsid)) {
            $localFields += "wifi_ssid"
        }
    }
    if ([string]::IsNullOrWhiteSpace($wifiSsid)) {
        $wifiSsid = (Read-Host "Wi-Fi SSID").Trim()
    }
    if ([string]::IsNullOrWhiteSpace($wifiSsid)) {
        throw "Wi-Fi SSID must not be empty"
    }
    Add-UserSensitiveValue $wifiSsid

    $wifiPassword = $null
    $openNetwork = $false
    if ((Test-ObjectProperty $localCandidate "wifi_password_configured") -and
        [bool]$localCandidate.wifi_password_configured -and
        (Test-ObjectProperty $localCandidate "wifi_password")) {
        $wifiPassword = [string]$localCandidate.wifi_password
        $openNetwork = [string]::IsNullOrEmpty($wifiPassword)
        if (-not $openNetwork -and -not (Test-Wpa2Password $wifiPassword)) {
            throw "Local Wi-Fi password must be 8 to 63 UTF-8 bytes"
        }
        Add-UserSensitiveValue $wifiPassword
        $localFields += "wifi_password"
    } else {
        $wifiPassword = Read-WifiPassword
        $openNetwork = [string]::IsNullOrEmpty($wifiPassword)
    }

    $mqttHost = $MqttHostPreset.Trim()
    if ([string]::IsNullOrWhiteSpace($mqttHost) -and
        (Test-ObjectProperty $localCandidate "mqtt_host")) {
        $mqttHost = ([string]$localCandidate.mqtt_host).Trim()
        if (-not [string]::IsNullOrWhiteSpace($mqttHost)) {
            $localFields += "mqtt_host"
        }
    }
    if ([string]::IsNullOrWhiteSpace($mqttHost)) {
        $mqttHost = (Read-Host "MQTT host").Trim()
        if ([string]::IsNullOrWhiteSpace($mqttHost)) {
            throw "MQTT host must not be empty"
        }
    }
    Add-UserSensitiveValue $mqttHost

    $mqttPort = $MqttPortPreset
    if ($mqttPort -le 0 -and
        (Test-ObjectProperty $localCandidate "mqtt_port")) {
        $mqttPort = [int]$localCandidate.mqtt_port
        if ($mqttPort -gt 0) {
            $localFields += "mqtt_port"
        }
    }
    if ($mqttPort -le 0) {
        $portText = Read-DefaultValue "MQTT port" "1883"
        if (-not [int]::TryParse($portText, [ref]$mqttPort) -or
            $mqttPort -lt 1 -or $mqttPort -gt 65535) {
            throw "MQTT port is invalid"
        }
    } elseif ($mqttPort -gt 65535) {
        throw "MQTT port is invalid"
    }

    $mqttTls = $true
    if ((Test-ObjectProperty $localCandidate "mqtt_tls") -and
        -not [bool]$localCandidate.mqtt_tls) {
        $mqttTls = $false
        $localFields += "mqtt_tls"
    }
    if (-not $PlainMqttPreset -and $mqttTls) {
        Confirm-PlainMqttOnly
        $mqttTls = $false
    } elseif (-not $PlainMqttPreset) {
        $mqttTls = $false
    }

    $mqttUsername = $MqttUsernamePreset.Trim()
    if ([string]::IsNullOrWhiteSpace($mqttUsername) -and
        (Test-ObjectProperty $localCandidate "mqtt_username")) {
        $mqttUsername = ([string]$localCandidate.mqtt_username).Trim()
        if (-not [string]::IsNullOrWhiteSpace($mqttUsername)) {
            $localFields += "mqtt_username"
        }
    }
    if ([string]::IsNullOrWhiteSpace($mqttUsername)) {
        $mqttUsername = (Read-Host "MQTT username (blank allowed)").Trim()
    }
    Add-UserSensitiveValue $mqttUsername
    $mqttPassword = $null
    if ((Test-ObjectProperty $localCandidate "mqtt_password_configured") -and
        [bool]$localCandidate.mqtt_password_configured -and
        (Test-ObjectProperty $localCandidate "mqtt_password")) {
        $mqttPassword = [string]$localCandidate.mqtt_password
        $localFields += "mqtt_password"
    } else {
        $mqttPassword = Read-PlainSecret "MQTT password (blank allowed)"
    }
    Add-UserSensitiveValue $mqttPassword
    $gatewayId = $GatewayIdPreset.Trim()
    if ([string]::IsNullOrWhiteSpace($gatewayId) -and
        (Test-ObjectProperty $localCandidate "gateway_id")) {
        $gatewayId = ([string]$localCandidate.gateway_id).Trim()
        if (-not [string]::IsNullOrWhiteSpace($gatewayId)) {
            $localFields += "gateway_id"
        }
    }
    if ([string]::IsNullOrWhiteSpace($gatewayId)) {
        $gatewayId = (Read-DefaultValue "Gateway ID" "gw-001").Trim()
    }
    Add-UserSensitiveValue $gatewayId

    $presetFields = @()
    if (-not [string]::IsNullOrWhiteSpace($MqttHostPreset)) {
        $presetFields += "host"
    }
    if ($MqttPortPreset -gt 0) {
        $presetFields += "port"
    }
    if (-not [string]::IsNullOrWhiteSpace($MqttUsernamePreset)) {
        $presetFields += "username"
    }
    if (-not [string]::IsNullOrWhiteSpace($GatewayIdPreset)) {
        $presetFields += "gateway_id"
    }
    foreach ($field in $localFields) {
        $presetFields += "local:$field"
    }
    Write-Log "candidate_presets=$($presetFields -join ',')"
    return (
        [ordered]@{
            wifi_ssid = $wifiSsid
            wifi_password = $wifiPassword
            open_network = $openNetwork
            mqtt_host = $mqttHost
            mqtt_port = $mqttPort
            mqtt_tls = $mqttTls
            mqtt_username = $mqttUsername
            mqtt_password = $mqttPassword
            gateway_id = $gatewayId
        } | ConvertTo-Json -Compress)
}

function Invoke-ReadOnlyChecks {
    Assert-IotHomeWifi

    $pageParameters = @{
        Uri = "$BaseUri/"
        TimeoutSec = $HttpTimeoutSec
        NoProxy = $true
        ErrorAction = "Stop"
    }
    $page = Invoke-HttpRequestWithRetry `
        -Parameters $pageParameters -Label "GET /page"
    if ([int]$page.StatusCode -ne 200) {
        throw "Page returned HTTP $($page.StatusCode)"
    }

    $cacheControl = @($page.Headers["Cache-Control"]) -join ","
    if (-not $cacheControl.Contains("no-store")) {
        throw "Page is missing Cache-Control: no-store"
    }

    $pageText = [string]$page.Content
    if (-not $pageText.Contains("IoT-Home") -or
        -not $pageText.Contains("testButton")) {
        throw "Page content does not match the provisioning UI"
    }
    Write-Log "page_http=200 cache_control=$cacheControl"

    $null = Get-ProvisioningStatus
    Write-Log "H2 read-only checks PASS"
}

function Invoke-FailureFlow {
    Invoke-ReadOnlyChecks
    Ensure-Waiting

    $invalidBody = New-InvalidCandidateBody
    $testId = Invoke-TestRequest -Body $invalidBody
    $failed = Wait-ForState -ExpectedState "test_failed" -TimeoutSec 45
    if ([bool]$failed.can_commit) {
        throw "Failed candidate unexpectedly allows commit"
    }
    Write-Log "H3 timeout/failure PASS test_id=$testId"

    $null = Invoke-CancelRequest -TestId $testId
    $null = Wait-ForState -ExpectedState "waiting" -TimeoutSec 12

    $cancelTestId = Invoke-TestRequest -Body $invalidBody
    $null = Invoke-CancelRequest -TestId $cancelTestId
    $cancelled = Wait-ForState -ExpectedState "waiting" -TimeoutSec 12
    if ([bool]$cancelled.can_commit) {
        throw "Cancelled candidate unexpectedly allows commit"
    }
    Write-Log "H3 cancel PASS test_id=$cancelTestId"
}

function Invoke-SuccessTestWithBody {
    param([string]$Body)

    Ensure-Waiting
    $testId = Invoke-TestRequest -Body $Body
    $passed = Wait-ForState -ExpectedState "test_passed" -TimeoutSec 60
    if (-not [bool]$passed.can_commit) {
        throw "Passed test did not enable commit"
    }
    return $testId
}

function Invoke-SuccessTest {
    $candidateBody = Read-CandidateBody
    try {
        return Invoke-SuccessTestWithBody -Body $candidateBody
    } finally {
        $candidateBody = $null
        [GC]::Collect()
    }
}

function Invoke-SuccessNoCommitFlow {
    Assert-IotHomeWifi
    $testId = Invoke-SuccessTest
    Write-Log "H4 success-without-commit PASS test_id=$testId"
    Write-Log "Reboot the gateway before checking that this test was not persisted"
}

function Invoke-CommitForTest {
    param([string]$TestId)

    $commitBody = @{ test_id = $testId } | ConvertTo-Json -Compress
    $response = Invoke-JsonRequest -Method "POST" `
        -Path "/api/provision/commit" -Body $commitBody
    if ($response.StatusCode -ne 200) {
        throw "Commit returned HTTP $($response.StatusCode)"
    }

    if ($null -ne $response.Data) {
        Write-Log (
            "commit_response state={0} can_commit={1}" -f
            $response.Data.state,
            $response.Data.can_commit)
    }
    Write-Log "H5 commit request PASS test_id=$TestId"
    Write-Log "The device should reboot in about 2 seconds"
    Start-Sleep -Seconds 5
}

function Invoke-CommitFlow {
    Assert-IotHomeWifi
    $testId = Invoke-SuccessTest
    Invoke-CommitForTest -TestId $testId
}

function Wait-ForIotHomeReconnect {
    param([int]$TimeoutSec = 90)

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    do {
        try {
            $ssid = Get-CurrentSsid
            if ($ssid.StartsWith(
                    $ExpectedSsidPrefix,
                    [System.StringComparison]::Ordinal)) {
                Write-Log "reconnected_ssid=$ssid"
                return
            }
        } catch {
            # The AP can briefly disappear while the gateway reboots.
        }
        Start-Sleep -Seconds 1
    } while ((Get-Date) -lt $deadline)
    throw "Timed out waiting for $ExpectedSsidPrefix connection"
}

function Wait-ForPostRebootProvisioning {
    param([int]$TimeoutSec = 180)

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $lastSummary = ""
    $wifiHintShown = $false
    do {
        try {
            $status = Get-ProvisioningStatus -NoLog -TimeoutSec 3
            $summary = Format-StatusSummary $status
            if ($summary -ne $lastSummary) {
                Write-Log "post_reboot_wait $summary"
                $lastSummary = $summary
            }
            if ([string]$status.state -eq "waiting" -and
                -not [bool]$status.can_commit) {
                Write-Log "post_reboot_wait PASS"
                return $status
            }
        } catch {
            $retrySsid = ""
            try {
                $retrySsid = Get-CurrentSsid
            } catch {
                $retrySsid = "<disconnected>"
            }
            $onExpectedWifi = $retrySsid.StartsWith(
                $ExpectedSsidPrefix,
                [System.StringComparison]::Ordinal)
            if (-not $onExpectedWifi -and -not $wifiHintShown) {
                $remainingSec = [Math]::Max(
                    0,
                    [int](($deadline - (Get-Date)).TotalSeconds))
                Write-Log (
                    "host_wifi_reconnect_required stage=post_reboot " +
                    "current_ssid={0} remaining_sec={1}" -f
                    $retrySsid, $remainingSec)
                Write-Host ""
                Write-Host "网关正在重启，配网 AP 返回后请立即重新连接 ${ExpectedSsidPrefix}*。"
                Write-Host "当前仍会等待约 $remainingSec 秒，不需要重启脚本。"
                $wifiHintShown = $true
            } elseif ($onExpectedWifi -and $wifiHintShown) {
                Write-Log "host_wifi_reconnected stage=post_reboot ssid=$retrySsid"
                $wifiHintShown = $false
            }
            $summary = "post_reboot_wait device_unreachable"
            if ($summary -ne $lastSummary) {
                Write-Log $summary
                $lastSummary = $summary
            }
        }
        Start-Sleep -Seconds 1
    } while ((Get-Date) -lt $deadline)

    throw "Timed out waiting for provisioning to return after H4 reboot"
}

function Invoke-CompleteFlow {
    Assert-IotHomeWifi
    Ensure-Waiting
    $candidateBody = Read-CandidateBody
    try {
        $firstTestId = Invoke-SuccessTestWithBody -Body $candidateBody
        Write-Log "H4 success-without-commit PASS test_id=$firstTestId"

        Write-Host (
            "Reboot the gateway now. The script will wait for the AP to " +
            "return and continue automatically.")
        Write-Log "H4 reboot requested; waiting for fresh provisioning state"
        $null = Wait-ForPostRebootProvisioning -TimeoutSec 180

        $null = Invoke-ReadOnlyChecks
        $afterReboot = Get-ProvisioningStatus
        if ([string]$afterReboot.state -ne "waiting") {
            throw "After H4 reboot expected waiting, got $($afterReboot.state)"
        }
        if ([bool]$afterReboot.can_commit) {
            throw "After H4 reboot commit should be disabled"
        }
        Write-Log "H4 reboot non-persistence PASS"

        $secondTestId = Invoke-SuccessTestWithBody -Body $candidateBody
        Invoke-CommitForTest -TestId $secondTestId
    } finally {
        $candidateBody = $null
        [GC]::Collect()
    }
}

function Invoke-PostRebootCheck {
    Invoke-ReadOnlyChecks
    $status = Get-ProvisioningStatus
    if ([string]$status.state -ne "waiting") {
        throw "After reboot expected waiting, got $($status.state)"
    }
    if ([bool]$status.can_commit) {
        throw "After reboot commit should be disabled"
    }
    Write-Log "post-reboot non-persistence PASS"
}

function Select-InteractionMode {
    Write-Host ""
    Write-Host "1. H2 page and status checks"
    Write-Host "2. H3 failure, timeout, and cancel"
    Write-Host "3. H4 successful test without commit"
    Write-Host "4. H5 successful test and commit"
    Write-Host "5. Verify provisioning after reboot"
    Write-Host "6. Complete H4, manual reboot check, then H5 in one run"
    $selection = Read-Host "Select [1-6]"

    switch ($selection.Trim()) {
        "1" { return "ReadOnly" }
        "2" { return "Failure" }
        "3" { return "SuccessNoCommit" }
        "4" { return "Commit" }
        "5" { return "VerifyProvisioning" }
        "6" { return "CompleteFlow" }
        default { throw "Invalid selection" }
    }
}

function Invoke-SelectedMode {
    param([string]$SelectedMode)

    switch ($SelectedMode) {
        "ReadOnly" { Invoke-ReadOnlyChecks }
        "Failure" { Invoke-FailureFlow }
        "SuccessNoCommit" { Invoke-SuccessNoCommitFlow }
        "Commit" { Invoke-CommitFlow }
        "CompleteFlow" { Invoke-CompleteFlow }
        "VerifyProvisioning" { Invoke-PostRebootCheck }
        default { throw "Unknown mode $SelectedMode" }
    }
}

if ($Mode -eq "ValidateOnly") {
    Write-Output "provisioning acceptance script validation passed"
    exit 0
}
if ([string]::IsNullOrWhiteSpace($BaseUri) -or
    -not $BaseUri.StartsWith("http://", [System.StringComparison]::Ordinal)) {
    throw "BaseUri must be an http:// URL"
}
if ([string]::IsNullOrWhiteSpace($ExpectedSsidPrefix)) {
    throw "ExpectedSsidPrefix must not be empty"
}

$exitCode = 0
try {
    Initialize-Log
    $selectedMode = $Mode
    if ($selectedMode -eq "Interactive") {
        $selectedMode = Select-InteractionMode
        Write-Log "selected_mode=$selectedMode"
    }
    Invoke-SelectedMode -SelectedMode $selectedMode
    Write-Log "RESULT PASS mode=$selectedMode"
    Write-Host "Log file: $script:LogPath"
} catch {
    $message = $_.Exception.Message
    if (-not [string]::IsNullOrWhiteSpace($script:LogPath)) {
        Write-Log "RESULT FAIL error=$message"
    }
    Write-Error $message
    $exitCode = 1
} finally {
    try {
        Assert-LogHasNoSecrets
    } catch {
        Write-Error $_.Exception.Message
        $exitCode = 1
    }
    $script:UserSensitiveValues.Clear()
}

exit $exitCode
