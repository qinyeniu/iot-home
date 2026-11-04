param(
    [Parameter(Mandatory = $true)]
    [string]$Tag,
    [int]$Seconds = 90
)

$root = 'C:\Users\HJB\Documents\iot-home'
$reader = Join-Path $root 'tools\serial_read.ps1'
$com6 = Join-Path $root "tools\com6_$Tag.log"
$com7 = Join-Path $root "tools\com7_$Tag.log"
$com6err = Join-Path $root "tools\com6_$Tag.stderr.log"
$com7err = Join-Path $root "tools\com7_$Tag.stderr.log"
$metadata = Join-Path $root "tools\dual_serial_$Tag.txt"

$started = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss.fff zzz')
@(
    "started=$started",
    "seconds=$Seconds",
    "COM6=$com6",
    "COM7=$com7"
) | Set-Content -LiteralPath $metadata -Encoding UTF8

$common = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $reader, '-Baud', '115200', '-Seconds', "$Seconds")
$p6 = Start-Process -FilePath 'powershell.exe' -ArgumentList ($common + @('-Port', 'COM6')) -WindowStyle Hidden -PassThru -RedirectStandardOutput $com6 -RedirectStandardError $com6err
$p7 = Start-Process -FilePath 'powershell.exe' -ArgumentList ($common + @('-Port', 'COM7')) -WindowStyle Hidden -PassThru -RedirectStandardOutput $com7 -RedirectStandardError $com7err
$p6.WaitForExit()
$p7.WaitForExit()

Write-Output "STARTED=$started"
Write-Output "COM6_SIZE=$((Get-Item -LiteralPath $com6).Length)"
Write-Output "COM7_SIZE=$((Get-Item -LiteralPath $com7).Length)"
Write-Output "COM6_ERR=$((Get-Item -LiteralPath $com6err).Length)"
Write-Output "COM7_ERR=$((Get-Item -LiteralPath $com7err).Length)"
