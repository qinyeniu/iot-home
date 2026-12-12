$ErrorActionPreference = "Stop"

$pagePath = Join-Path $PSScriptRoot `
    "..\components\iot_provisioning_runtime\iot_provisioning_page.html"
$page = Get-Content -LiteralPath $pagePath -Raw

foreach ($marker in @(
    "let pendingTestRecovery = false;",
    "pendingTestRecoveryTries",
    "const REQUEST_TIMEOUT_MS = 4000;",
    "new AbortController()",
    "signal: controller.signal",
    "controller.abort()",
    "请求超时，热点可能已断开",
    "请重新连接 IoT-Home-90DD 后刷新本页",
    "连接已中断（热点正在切换信道），正在等待设备返回测试结果",
    "连接已中断：若热点随后消失，说明配置已保存"
)) {
    if (-not $page.Contains($marker)) {
        throw "Provisioning page recovery marker missing: $marker"
    }
}

if ($page -match '测试请求未生效。"\);\s*\} finally') {
    throw "Test failures must poll for the real result instead of stopping"
}

Write-Output "provisioning page recovery contract passed"
