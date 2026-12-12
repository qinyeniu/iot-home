$ErrorActionPreference = "Stop"

$httpPath = Join-Path $PSScriptRoot `
    "..\components\iot_provisioning_runtime\iot_provisioning_runtime_http.c"
$source = Get-Content -LiteralPath $httpPath -Raw

$start = $source.IndexOf('static esp_err_t send_page(httpd_req_t *request)')
if ($start -lt 0) {
    throw "send_page() not found"
}
$end = $source.IndexOf("`n}", $start)
if ($end -le $start) {
    throw "send_page() body not terminated"
}
$body = $source.Substring($start, $end - $start)

if ($body -notmatch 'httpd_resp_send_chunk') {
    throw "Page must be streamed with httpd_resp_send_chunk to avoid EAGAIN"
}
if ($body -match 'httpd_resp_send\(\s*request\s*,\s*\(const char \*\)iot_provisioning_page_html_start') {
    throw "Page must not be sent in a single httpd_resp_send call"
}

if ($source -notmatch '#define\s+PAGE_CHUNK_SIZE\s+(\d+)') {
    throw "PAGE_CHUNK_SIZE not defined"
}
$chunk = [int]$Matches[1]
if ($chunk -le 0 -or $chunk -gt 2048) {
    throw "PAGE_CHUNK_SIZE must be within 1..2048 bytes, got $chunk"
}

Write-Output "provisioning page streaming contract passed"
