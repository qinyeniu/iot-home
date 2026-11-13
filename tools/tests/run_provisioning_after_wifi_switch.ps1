#requires -Version 7.0

[CmdletBinding()]
param(
    [string]$Port = "COM6",
    [string]$BaseUri = "http://192.168.4.1",
    [string]$ExpectedApPrefix = "IoT-Home-",
    [string]$MqttHost = "8.163.110.27",
    [int]$MqttPort = 1883,
    [string]$MqttUsername = "iot_user",
    [string]$GatewayId = "gw-001",
    [int]$PortalReadyTimeoutSec = 180,
    [int]$PortalStableSec = 5,
    [int]$StateTimeoutSec = 180,
    [int]$NormalWifiWaitSec = 600,
    [int]$H4CaptureSec = 240,
    [int]$CaptureSec = 90,
    [int]$BootCount = 2,
    [ValidateSet("CompleteFlow", "Commit")]
    [string]$AcceptanceMode = "CompleteFlow",
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

$script:LogPath = $null
$script:ResultPath = $null
$script:StartedAt = Get-Date
$script:LastChildExitCode = $null
$script:H4CaptureJob = $null
$script:H4CaptureLog = $null
$script:H4CaptureErrorLog = $null

function Write-RunnerLog {
    param([string]$Message)

    $line = "{0:yyyy-MM-ddTHH:mm:ss.fffzzz} {1}" -f (Get-Date), $Message
    Add-Content -LiteralPath $script:LogPath -Value $line -Encoding UTF8
    Write-Host $line
}

function Initialize-RunnerPaths {
    $logDirectory = Join-Path $PSScriptRoot "logs"
    New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
    $stamp = Get-Date -Format "yyyyMMdd-HHmmss"
    $script:LogPath = Join-Path $logDirectory (
        "provisioning-wifi-switch-runner-$stamp.log")
    $script:ResultPath = Join-Path $logDirectory (
        "provisioning-wifi-switch-result-$stamp.json")
    Set-Content -LiteralPath $script:LogPath -Encoding UTF8 -Value (
        "IoT-Home Wi-Fi switch provisioning runner")
}

function Get-CurrentSsid {
    $output = & netsh wlan show interfaces
    if ($LASTEXITCODE -ne 0) {
        throw "无法读取当前 WLAN 状态"
    }

    $match = [regex]::Match(
        ($output -join "`n"),
        "(?m)^\s*SSID\s*:\s*(.+?)\s*$")
    if (-not $match.Success) {
        throw "当前电脑未连接任何 WLAN"
    }
    return $match.Groups[1].Value.Trim()
}

function Assert-RunnerPreflight {
    $ports = [System.IO.Ports.SerialPort]::GetPortNames()
    if ($ports -notcontains $Port) {
        throw "未找到串口 $Port；请确认网关 USB 已连接后再运行"
    }
    Write-RunnerLog "preflight_port=$Port present=true"

    & python -c "import serial" 2>$null | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Python 环境缺少 pyserial，无法执行 H6 串口采集"
    }
    Write-RunnerLog "preflight_pyserial=true"
}

function Start-H4SerialCapture {
    param([int]$DurationSec)

    $captureScript = Join-Path (Split-Path $PSScriptRoot -Parent) `
        "capture_serial_no_reset.py"
    if (-not (Test-Path -LiteralPath $captureScript -PathType Leaf)) {
        throw "缺少串口采集脚本: $captureScript"
    }

    $stamp = Get-Date -Format "yyyyMMdd-HHmmss"
    $logDirectory = Join-Path $PSScriptRoot "logs"
    $script:H4CaptureLog = Join-Path $logDirectory (
        "provisioning-h4-serial-$stamp.log")
    $script:H4CaptureErrorLog = Join-Path $logDirectory (
        "provisioning-h4-serial-$stamp.err.log")

    $pythonPath = (Get-Command python -ErrorAction Stop).Source
    $script:H4CaptureJob = Start-Job -ArgumentList @(
        $pythonPath,
        $captureScript,
        $Port,
        $script:H4CaptureLog,
        $DurationSec,
        $script:H4CaptureErrorLog
    ) -ScriptBlock {
        param($PythonPath, $CaptureScript, $PortName, $OutputPath,
              $Duration, $ErrorPath)

        & $PythonPath $CaptureScript $PortName $OutputPath ([string]$Duration) `
            2> $ErrorPath | Out-Null
        exit $LASTEXITCODE
    }

    Start-Sleep -Milliseconds 750
    if ($script:H4CaptureJob.State -eq "Failed") {
        Write-RunnerLog (
            "h4_serial_capture_failed log={0} error_log={1}" -f
            $script:H4CaptureLog, $script:H4CaptureErrorLog)
        return
    }
    Write-RunnerLog (
        "h4_serial_capture_started port={0} duration_sec={1} log={2}" -f
        $Port, $DurationSec, $script:H4CaptureLog)
}

function Stop-H4SerialCapture {
    if ($null -eq $script:H4CaptureJob) {
        return
    }

    $state = $script:H4CaptureJob.State
    if ($state -eq "Running" -or $state -eq "NotStarted") {
        Stop-Job -Job $script:H4CaptureJob
    }
    Remove-Job -Job $script:H4CaptureJob -Force
    $script:H4CaptureJob = $null
    Write-RunnerLog (
        "h4_serial_capture_finished state={0} log={1} error_log={2}" -f
        $state, $script:H4CaptureLog, $script:H4CaptureErrorLog)
}

function Wait-ForProvisioningPortal {
    param(
        [int]$TimeoutSec = 180,
        [int]$StableSec = 5
    )

    $parsedUri = [uri]$BaseUri
    $portalIp = $parsedUri.Host
    $octets = $portalIp.Split(".")
    if ($octets.Count -ne 4) {
        throw "BaseUri 必须使用 IPv4 地址，当前为 $BaseUri"
    }
    $subnetPrefix = "{0}.{1}.{2}." -f $octets[0], $octets[1], $octets[2]

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $readySince = $null
    $lastSummary = ""
    $lastDetail = ""
    do {
        $ssid = $null
        $localIp = $null
        $apiState = "not_checked"
        try {
            $ssid = Get-CurrentSsid
            $ip = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction Stop |
                Where-Object {
                    $_.IPAddress.StartsWith(
                        $subnetPrefix,
                        [System.StringComparison]::Ordinal) -and
                    $_.IPAddress -ne $portalIp -and
                    $_.AddressState -ne "Tentative"
                } |
                Select-Object -First 1
            if ($null -ne $ip) {
                $localIp = $ip.IPAddress
            }

            if ($ssid.StartsWith(
                    $ExpectedApPrefix,
                    [System.StringComparison]::Ordinal) -and
                -not [string]::IsNullOrWhiteSpace($localIp)) {
                $request = @{
                    Uri = "$BaseUri/api/provision/status"
                    TimeoutSec = 5
                    NoProxy = $true
                    SkipHttpErrorCheck = $true
                    ErrorAction = "Stop"
                }
                $response = Invoke-WebRequest @request
                if ([int]$response.StatusCode -eq 200 -and
                    -not [string]::IsNullOrWhiteSpace([string]$response.Content)) {
                    $status = [string]$response.Content | ConvertFrom-Json
                    if (-not [string]::IsNullOrWhiteSpace([string]$status.state)) {
                        $apiState = "ready"
                    } else {
                        $apiState = "invalid_json"
                    }
                } else {
                    $apiState = "http_$([int]$response.StatusCode)"
                }
            } elseif (-not $ssid.StartsWith(
                    $ExpectedApPrefix,
                    [System.StringComparison]::Ordinal)) {
                $apiState = "not_provisioning_ssid"
            } else {
                $apiState = "waiting_dhcp"
            }
        } catch {
            $apiState = "error"
            $lastDetail = $_.Exception.Message
        }

        $summary = "ssid={0} ipv4={1} api={2}" -f
            $ssid,
            ($(if ($localIp) { $localIp } else { "none" })),
            $apiState
        if ($summary -ne $lastSummary) {
            Write-RunnerLog "portal_wait $summary"
            Write-Host "等待配网页面: SSID=$ssid IPv4=$localIp API=$apiState"
            $lastSummary = $summary
        }

        if ($apiState -eq "ready") {
            if ($null -eq $readySince) {
                $readySince = Get-Date
            }
            if (((Get-Date) - $readySince).TotalSeconds -ge $StableSec) {
                Write-RunnerLog (
                    "portal_ready ssid={0} ipv4={1} stable_sec={2}" -f
                    $ssid, $localIp, $StableSec)
                return
            }
        } else {
            $readySince = $null
        }
        Start-Sleep -Seconds 2
    } while ((Get-Date) -lt $deadline)

    $detailText = ""
    if (-not [string]::IsNullOrWhiteSpace($lastDetail)) {
        $detailText = " last_error=$lastDetail"
    }
    throw (
        "配网页面在 {0} 秒内未稳定可用；串口采集已经启动，请连接 " +
        "{1}* 并保持连接，确认电脑获得 192.168.4.x 地址，无需重启脚本。{2}" -f
        $TimeoutSec, $ExpectedApPrefix, $detailText)
}

function Invoke-ChildPowerShell {
    param(
        [string]$FilePath,
        [string[]]$Arguments
    )

    $pwshPath = (Get-Command pwsh -ErrorAction Stop).Source
    & $pwshPath -NoProfile -ExecutionPolicy Bypass -File $FilePath @Arguments
    $script:LastChildExitCode = [int]$LASTEXITCODE
}

function Find-LatestChildLog {
    param(
        [string]$Pattern,
        [datetime]$Since
    )

    $item = Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot "logs") `
        -Filter $Pattern -File |
        Where-Object { $_.LastWriteTime -ge $Since } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if ($null -eq $item) {
        return $null
    }
    return $item.FullName
}

function Wait-ForNormalWifi {
    param([int]$TimeoutSec = 600)

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $promptShown = $false
    do {
        try {
            $ssid = Get-CurrentSsid
            if (-not $ssid.StartsWith(
                    $ExpectedApPrefix,
                    [System.StringComparison]::Ordinal)) {
                Write-RunnerLog "normal_wifi_connected ssid=$ssid"
                return $ssid
            }
        } catch {
            # The host can be temporarily disconnected while the AP reboots.
        }

        if (-not $promptShown) {
            Write-Host ""
            Write-Host "H5 已提交。请现在手动切回普通 Wi-Fi。"
            Write-Host "脚本会自动检测连接，然后完成 H6/H7 串口检查。"
            Write-RunnerLog "waiting_for_manual_normal_wifi_switch"
            $promptShown = $true
        }
        Start-Sleep -Seconds 2
    } while ((Get-Date) -lt $deadline)

    return $null
}

function Write-RunnerResult {
    param(
        [string]$Result,
        [Nullable[int]]$AcceptanceExitCode,
        [Nullable[int]]$PostCommitExitCode,
        [string]$NormalSsid,
        [string]$AcceptanceLog,
        [string]$H4SerialLog,
        [string]$H4SerialErrorLog,
        [string]$PostCommitLog,
        [string]$ErrorMessage
    )

    $resultData = [ordered]@{
        result = $Result
        started_at = $script:StartedAt.ToString("o")
        finished_at = (Get-Date).ToString("o")
        port = $Port
        base_uri = $BaseUri
        acceptance_exit_code = $AcceptanceExitCode
        post_commit_exit_code = $PostCommitExitCode
        normal_ssid = $NormalSsid
        acceptance_log = $AcceptanceLog
        h4_serial_log = $H4SerialLog
        h4_serial_error_log = $H4SerialErrorLog
        post_commit_log = $PostCommitLog
        runner_log = $script:LogPath
        error = $ErrorMessage
    }
    $resultData | ConvertTo-Json -Depth 4 |
        Set-Content -LiteralPath $script:ResultPath -Encoding UTF8
}

$acceptanceScript = Join-Path $PSScriptRoot "provisioning_acceptance.ps1"
$postCommitScript = Join-Path $PSScriptRoot "provisioning_post_commit_check.ps1"

if ($ValidateOnly) {
    foreach ($dependency in @($acceptanceScript, $postCommitScript)) {
        if (-not (Test-Path -LiteralPath $dependency -PathType Leaf)) {
            throw "缺少依赖脚本: $dependency"
        }
    }
    Invoke-ChildPowerShell `
        -FilePath $acceptanceScript -Arguments @("-Mode", "ValidateOnly")
    if ($script:LastChildExitCode -ne 0) {
        throw "provisioning_acceptance.ps1 ValidateOnly 失败"
    }
    Invoke-ChildPowerShell `
        -FilePath $postCommitScript -Arguments @("-ValidateOnly")
    if ($script:LastChildExitCode -ne 0) {
        throw "provisioning_post_commit_check.ps1 ValidateOnly 失败"
    }
    if ($MqttPort -lt 1 -or $MqttPort -gt 65535) {
        throw "MqttPort 必须在 1-65535 之间"
    }
    if ([string]::IsNullOrWhiteSpace($MqttHost)) {
        throw "MqttHost 不能为空"
    }
    if ([string]::IsNullOrWhiteSpace($MqttUsername)) {
        throw "MqttUsername 不能为空"
    }
    if ([string]::IsNullOrWhiteSpace($GatewayId)) {
        throw "GatewayId 不能为空"
    }
    if ($PortalReadyTimeoutSec -lt 30) {
        throw "PortalReadyTimeoutSec 不能小于 30"
    }
    if ($PortalStableSec -lt 1 -or $PortalStableSec -gt 30) {
        throw "PortalStableSec 必须在 1-30 之间"
    }
    if ($StateTimeoutSec -lt 30) {
        throw "StateTimeoutSec 不能小于 30"
    }
    if ($H4CaptureSec -lt 30 -or $H4CaptureSec -gt 600) {
        throw "H4CaptureSec 必须在 30-600 之间"
    }
    Write-Output "provisioning Wi-Fi switch runner validation passed"
    exit 0
}

Initialize-RunnerPaths
$result = "FAIL"
$acceptanceExitCode = $null
$postCommitExitCode = $null
$normalSsid = $null
$acceptanceLog = $null
$postCommitLog = $null
$errorMessage = $null

try {
    Write-RunnerLog (
        "runner_start port={0} expected_ap_prefix={1} acceptance_mode={2}" -f
        $Port, $ExpectedApPrefix, $AcceptanceMode)
    Assert-RunnerPreflight

    try {
        Write-RunnerLog "initial_ssid=$(Get-CurrentSsid)"
    } catch {
        Write-RunnerLog "initial_ssid=<disconnected>"
    }

    # Opening COM6 can reset the gateway, so wait for the host to join the
    # freshly restarted SoftAP only after serial capture has started.
    Start-H4SerialCapture -DurationSec $H4CaptureSec
    Write-Host ""
    Write-Host "COM6 采集已启动，网关可能刚刚复位。"
    Write-Host "请现在连接 IoT-Home-90DD 并保持连接；如果热点暂时消失，稍等恢复后重新连接。"
    Write-Host "脚本会自动等待配网页面，无需重新启动脚本。"
    Write-RunnerLog (
        "waiting_for_manual_provisioning_wifi prefix={0} timeout_sec={1}" -f
        $ExpectedApPrefix, $PortalReadyTimeoutSec)
    Wait-ForProvisioningPortal `
        -TimeoutSec $PortalReadyTimeoutSec `
        -StableSec $PortalStableSec
    Write-Host (
        "MQTT 非敏感配置: host={0} port={1} tls=off username={2} gateway_id={3}" -f
        $MqttHost, $MqttPort, $MqttUsername, $GatewayId)

    $acceptanceStarted = Get-Date
    if ($AcceptanceMode -eq "Commit") {
        Write-Host "开始 H4/H5：成功测试后立即提交，跳过重启后第二次测试。"
    } else {
        Write-Host "开始 H4/H5：成功测试、重启保持检查和提交。"
    }
    Write-Host "注意：H4 连接 CU_0D84 后配网 AP 可能短暂消失。"
    Write-Host "如果电脑回到普通 Wi-Fi，请立即重新连接 IoT-Home-90DD；脚本会继续等待。"
    Write-RunnerLog "host_wifi_reconnect_watch_enabled"
    Invoke-ChildPowerShell `
        -FilePath $acceptanceScript `
        -Arguments @(
            "-Mode", $AcceptanceMode,
            "-BaseUri", $BaseUri,
            "-ExpectedSsidPrefix", $ExpectedApPrefix,
            "-StateTimeoutSec", [string]$StateTimeoutSec,
            "-MqttHostPreset", $MqttHost,
            "-MqttPortPreset", [string]$MqttPort,
            "-MqttUsernamePreset", $MqttUsername,
            "-GatewayIdPreset", $GatewayId,
            "-PlainMqttPreset"
        )
    $acceptanceExitCode = $script:LastChildExitCode
    $acceptanceLog = Find-LatestChildLog `
        -Pattern "provisioning-acceptance-$AcceptanceMode-*.log" `
        -Since $acceptanceStarted
    Stop-H4SerialCapture
    Write-RunnerLog (
        "acceptance_finished exit_code={0} log={1}" -f
        $acceptanceExitCode, $acceptanceLog)
    if ($acceptanceExitCode -ne 0) {
        throw "H4/H5 配网验收失败，退出码 $acceptanceExitCode"
    }

    $normalSsid = Wait-ForNormalWifi -TimeoutSec $NormalWifiWaitSec
    if ([string]::IsNullOrWhiteSpace($normalSsid)) {
        $result = "INCOMPLETE"
        throw "等待普通 Wi-Fi 超时；H5 已提交，但 H6/H7 尚未执行"
    }

    $postCommitStarted = Get-Date
    Write-Host "开始 H6/H7：检查 AP 消失、两次 COM6 启动和日志脱敏。"
    Invoke-ChildPowerShell `
        -FilePath $postCommitScript `
        -Arguments @(
            "-Port", $Port,
            "-CaptureSec", [string]$CaptureSec,
            "-BootCount", [string]$BootCount
        )
    $postCommitExitCode = $script:LastChildExitCode
    $postCommitLog = Find-LatestChildLog `
        -Pattern "provisioning-post-commit-*.log" `
        -Since $postCommitStarted
    Write-RunnerLog (
        "post_commit_finished exit_code={0} log={1}" -f
        $postCommitExitCode, $postCommitLog)
    if ($postCommitExitCode -ne 0) {
        throw "H6/H7 提交后检查失败，退出码 $postCommitExitCode"
    }

    $result = "PASS"
} catch {
    $errorMessage = $_.Exception.Message
    if ($result -ne "INCOMPLETE") {
        $result = "FAIL"
    }
} finally {
        Stop-H4SerialCapture
    Write-RunnerLog (
        "RESULT {0} acceptance_exit={1} post_commit_exit={2}" -f
        $result, $acceptanceExitCode, $postCommitExitCode)
    Write-RunnerResult `
        -Result $result `
        -AcceptanceExitCode $acceptanceExitCode `
        -PostCommitExitCode $postCommitExitCode `
        -NormalSsid $normalSsid `
        -AcceptanceLog $acceptanceLog `
        -H4SerialLog $script:H4CaptureLog `
        -H4SerialErrorLog $script:H4CaptureErrorLog `
        -PostCommitLog $postCommitLog `
        -ErrorMessage $errorMessage

    Write-Host ""
    Write-Host "测试结果: $result"
    if (-not [string]::IsNullOrWhiteSpace($errorMessage)) {
        Write-Host "原因: $errorMessage"
    }
    Write-Host "总控日志: $script:LogPath"
    Write-Host "结果 JSON: $script:ResultPath"
    if (-not [string]::IsNullOrWhiteSpace($acceptanceLog)) {
        Write-Host "配网验收日志: $acceptanceLog"
    }
    if (-not [string]::IsNullOrWhiteSpace($script:H4CaptureLog)) {
        Write-Host "H4 串口日志: $script:H4CaptureLog"
    }
    if (-not [string]::IsNullOrWhiteSpace($postCommitLog)) {
        Write-Host "提交后检查日志: $postCommitLog"
    }
}

if ($result -eq "PASS") {
    exit 0
}
if ($result -eq "INCOMPLETE") {
    exit 2
}
exit 1
