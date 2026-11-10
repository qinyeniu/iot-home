param(
    [string]$SourcePath = (Join-Path $PSScriptRoot "..\components\iot_provisioning_runtime\iot_provisioning_runtime_http.c")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $SourcePath -PathType Leaf)) {
    throw "Provisioning HTTP source is missing: $SourcePath"
}

$source = Get-Content -LiteralPath $SourcePath -Raw
$requiredMarkers = @(
    "send_json_error",
    "application/json",
    "Cache-Control",
    "REQUEST_BODY_READ_FAILED",
    "INTERNAL_ERROR"
)

foreach ($marker in $requiredMarkers) {
    if (-not $source.Contains($marker)) {
        throw "Provisioning HTTP fallback marker missing: $marker"
    }
}

if ($source.Contains("httpd_resp_send_err")) {
    throw "Provisioning API must return JSON errors instead of httpd_resp_send_err"
}

Write-Output "provisioning HTTP fallback contract passed"
