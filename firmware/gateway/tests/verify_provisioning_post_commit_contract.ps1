param(
    [string]$ScriptPath = (Join-Path $PSScriptRoot "..\..\..\tools\tests\provisioning_post_commit_check.ps1")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ScriptPath -PathType Leaf)) {
    throw "Post-commit script is missing: $ScriptPath"
}

$script = Get-Content -LiteralPath $ScriptPath -Raw
$requiredMarkers = @(
    "#requires -Version 7.0",
    "ValidateOnly",
    "Assert-NormalWlan",
    "Assert-ProvisioningApAbsent",
    "Invoke-BootCapture",
    "Runtime config: wifi=A/B-bundle mqtt=A/B-bundle",
    "Gateway ready!",
    "credential_field_scan"
)

foreach ($marker in $requiredMarkers) {
    if (-not $script.Contains($marker)) {
        throw "Post-commit marker missing: $marker"
    }
}

$forbiddenPatterns = @(
    "netsh\s+wlan\s+(connect|disconnect|add|delete)",
    "netsh\s+wlan\s+set\s+profileparameter",
    "Set-NetConnectionProfile",
    "New-NetConnection",
    "Start-Transcript",
    "Start-Process",
    "esptool",
    "idf\.py.*flash",
    "erase_flash",
    "erase-flash"
)

foreach ($pattern in $forbiddenPatterns) {
    if ($script -match $pattern) {
        throw "Post-commit script contains a forbidden operation: $pattern"
    }
}

& $ScriptPath -ValidateOnly
if ($LASTEXITCODE -ne 0) {
    throw "Post-commit ValidateOnly mode failed"
}

Write-Output "provisioning post-commit contract passed"
