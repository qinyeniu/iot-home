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
    [int]$NormalWifiWaitSec = 600,
    [int]$CaptureSec = 90,
    [int]$BootCount = 2,
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

$script:LogPath = $null
$script:ResultPath = $null
$script:StartedAt = Get-Date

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

function Assert-ProvisioningWifi {
    $ssid = Get-CurrentSsid
    if (-not $ssid.StartsWith(
            $ExpectedApPrefix,
            [System.StringComparison]::Ordinal)) {
        throw "请先连接 ${ExpectedApPrefix}<设备后缀> 配网热点，再运行本脚本"
    }
    Write-RunnerLog "current_ssid=$ssid"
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

function Invoke-ChildPowerShell {
    param(
        [string]$FilePath,
        [string[]]$Arguments
    )

    $pwshPath = (Get-Command pwsh -ErrorAction Stop).Source
    & $pwshPath -NoProfile -ExecutionPolicy Bypass -File $FilePath @Arguments |
        Out-Host
    return [int]$LASTEXITCODE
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
    $acceptanceValidation = Invoke-ChildPowerShell `
        -FilePath $acceptanceScript -Arguments @("-Mode", "ValidateOnly")
    if ($acceptanceValidation -ne 0) {
        throw "provisioning_acceptance.ps1 ValidateOnly 失败"
    }
    $postCommitValidation = Invoke-ChildPowerShell `
        -FilePath $postCommitScript -Arguments @("-ValidateOnly")
    if ($postCommitValidation -ne 0) {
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
    Write-RunnerLog "runner_start port=$Port expected_ap_prefix=$ExpectedApPrefix"
    Assert-ProvisioningWifi
    Assert-RunnerPreflight
    Write-Host (
        "MQTT 非敏感配置: host={0} port={1} tls=off username={2} gateway_id={3}" -f
        $MqttHost, $MqttPort, $MqttUsername, $GatewayId)

    $acceptanceStarted = Get-Date
    Write-Host "开始 H4/H5：成功测试、重启保持检查和提交。"
    $acceptanceExitCode = Invoke-ChildPowerShell `
        -FilePath $acceptanceScript `
        -Arguments @(
            "-Mode", "CompleteFlow",
            "-BaseUri", $BaseUri,
            "-ExpectedSsidPrefix", $ExpectedApPrefix,
            "-MqttHostPreset", $MqttHost,
            "-MqttPortPreset", [string]$MqttPort,
            "-MqttUsernamePreset", $MqttUsername,
            "-GatewayIdPreset", $GatewayId,
            "-PlainMqttPreset"
        )
    $acceptanceLog = Find-LatestChildLog `
        -Pattern "provisioning-acceptance-CompleteFlow-*.log" `
        -Since $acceptanceStarted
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
    $postCommitExitCode = Invoke-ChildPowerShell `
        -FilePath $postCommitScript `
        -Arguments @(
            "-Port", $Port,
            "-CaptureSec", [string]$CaptureSec,
            "-BootCount", [string]$BootCount
        )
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
    Write-RunnerLog (
        "RESULT {0} acceptance_exit={1} post_commit_exit={2}" -f
        $result, $acceptanceExitCode, $postCommitExitCode)
    Write-RunnerResult `
        -Result $result `
        -AcceptanceExitCode $acceptanceExitCode `
        -PostCommitExitCode $postCommitExitCode `
        -NormalSsid $normalSsid `
        -AcceptanceLog $acceptanceLog `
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
