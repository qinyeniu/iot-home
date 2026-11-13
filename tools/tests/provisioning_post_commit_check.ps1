#requires -Version 7.0

[CmdletBinding()]
param(
    [string]$Port = "COM6",
    [int]$CaptureSec = 90,
    [int]$BootCount = 2,
    [string]$ExpectedApPrefix = "IoT-Home-",
    [switch]$SkipSerial,
    [switch]$ValidateOnly
)

$ErrorActionPreference = "Stop"

$script:ReportPath = $null

function Write-Report {
    param([string]$Message)

    $line = "{0:yyyy-MM-ddTHH:mm:ss.fffzzz} {1}" -f (Get-Date), $Message
    Add-Content -LiteralPath $script:ReportPath -Value $line -Encoding UTF8
    Write-Host $line
}

function Initialize-Report {
    $logDirectory = Join-Path $PSScriptRoot "logs"
    New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
    $stamp = Get-Date -Format "yyyyMMdd-HHmmss"
    $script:ReportPath = Join-Path $logDirectory (
        "provisioning-post-commit-$stamp.log")
    Set-Content -LiteralPath $script:ReportPath -Encoding UTF8 -Value (
        "IoT-Home post-commit verification")
    Write-Report "port=$Port capture_sec=$CaptureSec boot_count=$BootCount"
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

function Get-VisibleSsids {
    $output = & netsh wlan show networks mode=bssid
    if ($LASTEXITCODE -ne 0) {
        throw "Unable to scan visible WLAN networks"
    }

    $matches = [regex]::Matches(
        ($output -join "`n"),
        "(?m)^\s*SSID\s+\d+\s*:\s*(.*?)\s*$")
    return @($matches | ForEach-Object { $_.Groups[1].Value.Trim() })
}

function Assert-NormalWlan {
    $ssid = Get-CurrentSsid
    if ($ssid.StartsWith(
            $ExpectedApPrefix,
            [System.StringComparison]::Ordinal)) {
        throw "Still connected to $ssid; commit did not finish or reboot is pending"
    }
    Write-Report "host_ssid=$ssid"
}

function Assert-ProvisioningApAbsent {
    param([int]$TimeoutSec = 60)

    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $lastSummary = ""
    do {
        try {
            $visible = Get-VisibleSsids
            $provisioning = @(
                $visible | Where-Object {
                    $_.StartsWith(
                        $ExpectedApPrefix,
                        [System.StringComparison]::Ordinal)
                })
            $summary = "visible_ssids={0} provisioning_aps={1}" -f
                $visible.Count,
                ($provisioning -join ',')
            if ($summary -ne $lastSummary) {
                Write-Report "ap_wait $summary"
                $lastSummary = $summary
            }
            if ($provisioning.Count -eq 0) {
                Write-Report (
                    "visible_ssids={0} provisioning_ap_absent=true" -f
                    $visible.Count)
                return
            }
        } catch {
            if ($lastSummary -ne "scan_retry") {
                Write-Report "ap_wait scan_retry"
                $lastSummary = "scan_retry"
            }
        }
        Start-Sleep -Seconds 2
    } while ((Get-Date) -lt $deadline)

    throw "Provisioning AP remained visible for $TimeoutSec seconds"
}

function Invoke-BootCapture {
    param([int]$BootNumber)

    $stamp = Get-Date -Format "yyyyMMdd-HHmmss"
    $capturePath = Join-Path $PSScriptRoot "logs" (
        "provisioning-normal-boot-$BootNumber-$stamp.log")

    $captureMessage = (
        "Capturing boot {0}/{1} on {2} for {3}s. " +
        "The capture opens the port and may reset the board.")
    Write-Host ($captureMessage -f
        $BootNumber, $BootCount, $Port, $CaptureSec)
    & python (Join-Path $PSScriptRoot "..\capture_serial_no_reset.py") `
        $Port $capturePath $CaptureSec | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Serial capture failed for boot $BootNumber"
    }
    if (-not (Test-Path -LiteralPath $capturePath -PathType Leaf)) {
        throw "Serial capture file is missing: $capturePath"
    }

    $text = Get-Content -LiteralPath $capturePath -Raw -Encoding UTF8
    if ([string]::IsNullOrWhiteSpace($text)) {
        throw "Serial capture is empty for boot $BootNumber"
    }
    $forbidden = @(
        "No usable A/B product bundle",
        "Provisioning mode active; normal gateway startup deferred",
        "DHCP server started on interface WIFI_AP_DEF"
    )
    foreach ($marker in $forbidden) {
        if ($text.Contains($marker, [System.StringComparison]::Ordinal)) {
            throw "Boot $BootNumber entered provisioning: $marker"
        }
    }

    $required = @(
        "Runtime config: wifi=A/B-bundle mqtt=A/B-bundle",
        "WiFi OK, IP:",
        "Gateway ready!"
    )
    foreach ($marker in $required) {
        if (-not $text.Contains(
                $marker, [System.StringComparison]::Ordinal)) {
            throw "Boot $BootNumber missing normal marker: $marker"
        }
    }

    Write-Report "boot_$BootNumber`_normal_path=true capture=$capturePath"
}

function Assert-LogsHaveNoCredentialFields {
    $logDirectory = Join-Path $PSScriptRoot "logs"
    $patterns = @(
        'wifi_password\s*["'']?\s*[:=]',
        'mqtt_password\s*["'']?\s*[:=]'
    )
    $files = Get-ChildItem -LiteralPath $logDirectory -File |
        Where-Object { $_.Extension -eq ".log" }

    foreach ($file in $files) {
        $text = Get-Content -LiteralPath $file.FullName -Raw -Encoding UTF8
        foreach ($pattern in $patterns) {
            if ($text -match $pattern) {
                throw "Credential field found in log: $($file.Name)"
            }
        }
    }
    Write-Report "credential_field_scan_files=$($files.Count) pass=true"
}

if ($ValidateOnly) {
    Write-Output "post-commit verification script validation passed"
    exit 0
}
if ($CaptureSec -lt 30) {
    throw "CaptureSec must be at least 30 seconds"
}
if ($BootCount -lt 1 -or $BootCount -gt 3) {
    throw "BootCount must be between 1 and 3"
}

$exitCode = 0
try {
    Initialize-Report
    Assert-NormalWlan

    if (-not $SkipSerial) {
        for ($boot = 1; $boot -le $BootCount; $boot++) {
            Invoke-BootCapture -BootNumber $boot
        }
    } else {
        Write-Report "serial_capture=skipped"
    }

    # Boot captures refresh Windows' stale pre-commit SoftAP scan cache.
    Assert-ProvisioningApAbsent
    Assert-LogsHaveNoCredentialFields
    if ($SkipSerial) {
        Write-Report "RESULT INCOMPLETE serial_capture_required_for_H6"
        $exitCode = 2
    } else {
        Write-Report "RESULT PASS"
    }
    Write-Host "Report: $script:ReportPath"
} catch {
    $message = $_.Exception.Message
    if (-not [string]::IsNullOrWhiteSpace($script:ReportPath)) {
        Write-Report "RESULT FAIL error=$message"
    }
    Write-Error $message
    $exitCode = 1
} finally {
    if (-not [string]::IsNullOrWhiteSpace($script:ReportPath)) {
        Write-Host "Report: $script:ReportPath"
    }
}

exit $exitCode
