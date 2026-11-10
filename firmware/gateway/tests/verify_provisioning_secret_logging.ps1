$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
Set-Location -LiteralPath $repoRoot

$sourceRoots = @(
    "firmware/common/iot_product_config",
    "firmware/common/iot_provisioning_command",
    "firmware/common/iot_provisioning_http",
    "firmware/common/iot_provisioning_recovery_quiesce",
    "firmware/common/iot_provisioning_session",
    "firmware/common/iot_provisioning_wifi_event",
    "firmware/common/iot_provisioning_wifi_owner",
    "firmware/common/iot_provisioning_wifi_phase",
    "firmware/common/iot_provisioning_worker",
    "firmware/gateway/components/iot_provisioning_runtime"
)

$forbiddenPatterns = @(
    "\bESP_LOG[A-Z]\s*\(",
    "\bprintf\s*\(",
    "\bfprintf\s*\(",
    "\bfputs\s*\(",
    "\bputs\s*\(",
    "\bsyslog\s*\("
)

$violations = @()

foreach ($root in $sourceRoots) {
    $rootPath = Join-Path $repoRoot $root
    if (-not (Test-Path -LiteralPath $rootPath -PathType Container)) {
        throw "Provisioning source root is missing: $root"
    }

    $files = Get-ChildItem -LiteralPath $rootPath -Recurse -File |
        Where-Object {
            ($_.Extension -eq ".c" -or $_.Extension -eq ".h") -and
            $_.FullName -notmatch "[\\/]tests[\\/]"
        }

    foreach ($file in $files) {
        $lineNumber = 0
        foreach ($line in Get-Content -LiteralPath $file.FullName -Encoding UTF8) {
            $lineNumber++
            foreach ($pattern in $forbiddenPatterns) {
                if ($line -match $pattern) {
                    $relativePath = [System.IO.Path]::GetRelativePath(
                        $repoRoot, $file.FullName)
                    $violations += "${relativePath}:${lineNumber}: $line"
                }
            }
        }
    }
}

if ($violations.Count -gt 0) {
    throw "Provisioning production code must not log directly:`n$($violations -join "`n")"
}

Write-Output "provisioning secret logging contract passed"
