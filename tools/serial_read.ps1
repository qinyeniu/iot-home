param(
    [string]$Port = 'COM7',
    [int]$Baud = 115200,
    [int]$Seconds = 10
)

# Passive serial reader: keeps DTR/RTS inactive so the ESP32 USB-Serial-JTAG
# does not enter reset/download mode. Never pulses RTS.
#
# Each chunk is flushed immediately, and the port is reopened if the USB
# device re-enumerates (e.g. node brownout on servo load). Previously the
# reader buffered everything until exit and swallowed read errors, so a node
# reset silently truncated the log.

function New-SerialPort {
    $serial = New-Object System.IO.Ports.SerialPort
    $serial.PortName = $Port
    $serial.BaudRate = $Baud
    $serial.Parity = [System.IO.Ports.Parity]::None
    $serial.DataBits = 8
    $serial.StopBits = [System.IO.Ports.StopBits]::One
    $serial.ReadTimeout = 300
    $serial.WriteTimeout = 300
    # Set modem control lines before Open so opening cannot reset USB-Serial-JTAG.
    try { $serial.DtrEnable = $false } catch {}
    try { $serial.RtsEnable = $false } catch {}
    return $serial
}

$sp = New-SerialPort
try {
    $sp.Open()
} catch {
    Write-Output ("OPEN_FAIL: " + $_.Exception.Message)
    exit 1
}

try { $sp.DtrEnable = $false } catch {}
try { $sp.RtsEnable = $false } catch {}

Start-Sleep -Milliseconds 150
try { $sp.DiscardInBuffer() } catch {}

$end = (Get-Date).AddSeconds($Seconds)
while ((Get-Date) -lt $end) {
    if ($null -eq $sp -or -not $sp.IsOpen) {
        Start-Sleep -Milliseconds 500
        if ((Get-Date) -ge $end) { break }
        $sp = New-SerialPort
        try {
            $sp.Open()
            try { $sp.DtrEnable = $false } catch {}
            try { $sp.RtsEnable = $false } catch {}
            # Do not discard the buffer here: the boot banner after a reset is
            # exactly the evidence we need.
            [Console]::Error.WriteLine("[reader] reopened $Port at $((Get-Date).ToString('HH:mm:ss.fff'))")
        } catch {
            try { $sp.Dispose() } catch {}
            $sp = $null
        }
        continue
    }
    try {
        $chunk = $sp.ReadExisting()
        if ($chunk -and $chunk.Length -gt 0) {
            [Console]::Out.Write($chunk)
            [Console]::Out.Flush()
        }
    } catch {
        [Console]::Error.WriteLine("[reader] read error at $((Get-Date).ToString('HH:mm:ss.fff')): " + $_.Exception.Message)
        try { $sp.Close() } catch {}
        try { $sp.Dispose() } catch {}
        $sp = $null
        continue
    }
    Start-Sleep -Milliseconds 40
}

if ($sp) {
    try { $sp.Close() } catch {}
    try { $sp.Dispose() } catch {}
}
