#requires -Version 7.0

[CmdletBinding()]
param(
    [string]$BaseUri = "http://192.168.4.1",
    [string]$ExpectedSsidPrefix = "IoT-Home-",
    [int]$TimeoutSec = 180,
    [int]$StableSamples = 3,
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

if ($TimeoutSec -lt 10) {
    throw "TimeoutSec must be at least 10 seconds"
}
if ($StableSamples -lt 1 -or $StableSamples -gt 20) {
    throw "StableSamples must be between 1 and 20"
}
if ([string]::IsNullOrWhiteSpace($ExpectedSsidPrefix)) {
    throw "ExpectedSsidPrefix cannot be empty"
}

$parsedUri = [uri]$BaseUri
if ($parsedUri.Scheme -ne "http") {
    throw "BaseUri must use http"
}
if ($parsedUri.Host -ne "192.168.4.1") {
    throw "BaseUri host must be 192.168.4.1 for this capture"
}
if ($ValidateOnly) {
    Write-Output "provisioning status capture validation passed"
    exit 0
}

$logDirectory = Join-Path $PSScriptRoot "logs"
New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$logPath = Join-Path $logDirectory "provisioning-status-capture-$stamp.log"
$resultPath = Join-Path $logDirectory "provisioning-status-capture-$stamp.json"

function Write-CaptureLog {
    param([string]$Message)

    $line = "{0:yyyy-MM-ddTHH:mm:ss.fffzzz} {1}" -f (Get-Date), $Message
    Add-Content -LiteralPath $logPath -Value $line -Encoding UTF8
    Write-Host $line
}

function Get-CurrentSsid {
    $output = & netsh wlan show interfaces
    if ($LASTEXITCODE -ne 0) {
        throw "Unable to read the current WLAN state"
    }
    $match = [regex]::Match(
        ($output -join "`n"),
        "(?m)^\s*SSID\s*:\s*(.+?)\s*$")
    if (-not $match.Success) {
        throw "The host is not connected to a WLAN"
    }
    return $match.Groups[1].Value.Trim()
}

function Get-PortalIpv4 {
    $address = Get-NetIPAddress -InterfaceAlias "WLAN" `
        -AddressFamily IPv4 -ErrorAction Stop |
        Where-Object {
            $_.IPAddress.StartsWith(
                "192.168.4.",
                [System.StringComparison]::Ordinal) -and
            $_.AddressState -ne "Tentative"
        } |
        Select-Object -First 1
    if ($null -eq $address) {
        return $null
    }
    return $address.IPAddress
}

Set-Content -LiteralPath $logPath -Encoding UTF8 -Value (
    "IoT-Home provisioning status capture")
Write-CaptureLog "starting base_uri=$BaseUri expected_prefix=$ExpectedSsidPrefix"
Write-Host ""
Write-Host "本脚本只在本地运行，不需要公网。"
Write-Host "现在可以切换到 IoT-Home-90DD；采集完成后切回普通 Wi-Fi 即可。"
Write-Host "脚本不会切换 WLAN、打开 COM6、执行测试或提交配置。"
Write-CaptureLog "waiting_for_provisioning_wifi"

$deadline = (Get-Date).AddSeconds($TimeoutSec)
$samples = [System.Collections.Generic.List[object]]::new()
$lastSummary = ""

do {
    try {
        $ssid = Get-CurrentSsid
        $localIp = Get-PortalIpv4
        $summary = "ssid=$ssid ipv4=$(if ($localIp) { $localIp } else { 'none' })"
        if ($summary -ne $lastSummary) {
            Write-CaptureLog "wait $summary"
            $lastSummary = $summary
        }

        if ($ssid.StartsWith(
                $ExpectedSsidPrefix,
                [System.StringComparison]::Ordinal) -and
            -not [string]::IsNullOrWhiteSpace($localIp)) {
            $response = Invoke-WebRequest `
                -Uri "$BaseUri/api/provision/status" `
                -TimeoutSec 8 `
                -NoProxy `
                -SkipHttpErrorCheck `
                -ErrorAction Stop
            $rawText = [string]$response.Content
            $statusData = $null
            try {
                $statusData = $rawText | ConvertFrom-Json
            } catch {
                $statusData = $null
            }
            [void]$samples.Add([ordered]@{
                captured_at = (Get-Date).ToString("o")
                ssid = $ssid
                local_ipv4 = $localIp
                http_status = [int]$response.StatusCode
                status = $statusData
                raw_status = $rawText
            })
            Write-CaptureLog (
                "sample={0} http={1} state={2} started_at_ms={3} " +
                "expires_at_ms={4}" -f
                $samples.Count,
                [int]$response.StatusCode,
                $statusData.state,
                $statusData.started_at_ms,
                $statusData.expires_at_ms)
            if ($samples.Count -ge $StableSamples) {
                break
            }
        }
    } catch {
        Write-CaptureLog "wait_error=$($_.Exception.Message)"
    }
    Start-Sleep -Seconds 2
} while ((Get-Date) -lt $deadline)

if ($samples.Count -lt $StableSamples) {
    throw "Captured $($samples.Count) status samples; expected $StableSamples. Log: $logPath"
}

[ordered]@{
    captured_at = (Get-Date).ToString("o")
    base_uri = $BaseUri
    expected_ssid_prefix = $ExpectedSsidPrefix
    sample_count = $samples.Count
    samples = $samples
    log_path = $logPath
} | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $resultPath -Encoding UTF8

Write-CaptureLog "RESULT PASS samples=$($samples.Count) result=$resultPath"
Write-Host "RESULT PASS"
Write-Host "切回 CU_0D84_5G 后，把这个文件路径告诉 Codex："
Write-Host $resultPath
