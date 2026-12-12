# One-shot SoftAP probe: connect, verify SSID/IP, ping, fetch page, verify again.
$ErrorActionPreference = "Continue"
$ap = "IoT-Home-90DD"

function Show-State([string]$label) {
    $iface = netsh wlan show interfaces
    $ssid = ($iface | Select-String -Pattern '^\s+SSID\s*:' |
             Select-Object -First 1).Line -replace '.*:\s*', ''
    $ip = (Get-NetIPAddress -AddressFamily IPv4 -InterfaceAlias WLAN -ErrorAction SilentlyContinue).IPAddress
    Write-Output ("[{0}] SSID={1} IP={2}" -f $label, $ssid, ($ip -join ','))
}

Show-State "before"
Write-Output "connecting to $ap ..."
netsh wlan connect name="$ap" ssid="$ap" | Out-Null

$joined = $false
for ($i = 0; $i -lt 24; $i++) {
    Start-Sleep -Milliseconds 500
    $ssid = (netsh wlan show interfaces | Select-String -Pattern '^\s+SSID\s*:' |
             Select-Object -First 1).Line -replace '.*:\s*', ''
    $ip = (Get-NetIPAddress -AddressFamily IPv4 -InterfaceAlias WLAN -ErrorAction SilentlyContinue).IPAddress
    if ($ssid -eq $ap -and $ip -like '192.168.4.*') {
        $joined = $true
        break
    }
}
Show-State "connected"
if (-not $joined) {
    Write-Output "FAILED: never reached $ap with a 192.168.4.x address"
    exit 1
}

Write-Output "--- ping ---"
ping -n 6 -w 1000 192.168.4.1
Show-State "after-ping"

Write-Output "--- http ---"
$out = Join-Path $env:TEMP "ap_page.html"
curl.exe --noproxy "*" -s -o $out -w "code=%{http_code} bytes=%{size_download} time=%{time_total}`n" --max-time 20 http://192.168.4.1/
if (Test-Path $out) {
    Write-Output ("saved={0} bytes" -f (Get-Item $out).Length)
}
Show-State "after-http"
