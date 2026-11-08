param(
    [string]$PagePath = (Join-Path $PSScriptRoot "..\iot_provisioning_page.html")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $PagePath -PathType Leaf)) {
    throw "Provisioning page is missing: $PagePath"
}

$page = Get-Content -LiteralPath $PagePath -Raw

$requiredPaths = @(
    "/api/provision/status",
    "/api/provision/test",
    "/api/provision/commit",
    "/api/provision/cancel"
)

foreach ($path in $requiredPaths) {
    if (-not $page.Contains($path)) {
        throw "Provisioning page does not reference $path"
    }
}

$requiredFields = @(
    "wifi_ssid",
    "wifi_password",
    "open_network",
    "mqtt_host",
    "mqtt_port",
    "mqtt_tls",
    "mqtt_username",
    "mqtt_password",
    "gateway_id",
    "test_id"
)

foreach ($field in $requiredFields) {
    if (-not $page.Contains($field)) {
        throw "Provisioning page does not use field $field"
    }
}

if (-not $page.Contains("fetch(")) {
    throw "Provisioning page must call the real device API"
}

$simulationMarkers = @(
    "静态原型",
    "模拟",
    "activeTest",
    "testTimerId",
    "commitTimerId",
    "Math.random"
)

foreach ($marker in $simulationMarkers) {
    if ($page.Contains($marker)) {
        throw "Provisioning page still contains simulation marker: $marker"
    }
}

if ($page -match "<script\s+[^>]*src=" -or
    $page -match "<link\s+[^>]*rel=[`"']stylesheet") {
    throw "Provisioning page must not depend on external UI assets"
}

$node = Get-Command node -ErrorAction SilentlyContinue
if ($node) {
    $scriptMatch = [regex]::Match(
        $page,
        "(?s)<script>(.*?)</script>",
        [System.Text.RegularExpressions.RegexOptions]::None)
    if (-not $scriptMatch.Success) {
        throw "Provisioning page has no inline script"
    }
    $tempScript = Join-Path ([System.IO.Path]::GetTempPath()) `
        ("provisioning-page-" + [guid]::NewGuid().ToString("N") + ".js")
    try {
        Set-Content -LiteralPath $tempScript -Value $scriptMatch.Groups[1].Value `
            -Encoding utf8 -NoNewline
        & $node.Source --check $tempScript
        if ($LASTEXITCODE -ne 0) {
            throw "Provisioning page JavaScript syntax check failed"
        }
    } finally {
        Remove-Item -LiteralPath $tempScript -Force -ErrorAction SilentlyContinue
    }
}

Write-Output "provisioning page contract passed"
