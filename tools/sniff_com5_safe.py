"""修正版安全抓取：ESP32-C6 专用。
打开串口后立即 setDTR(True)（GPIO9 高=正常启动），setRTS(True)，永不脉冲。
注意：USB-Serial/JTAG 打开瞬间可能触发芯片复位（硬件特性），这是正常的。
"""
import serial, time, sys

PORT = "COM5"
BAUD = 115200
DURATION = float(sys.argv[1]) if len(sys.argv) > 1 else 200.0

ser = serial.Serial()
ser.port = PORT
ser.baudrate = BAUD
ser.timeout = 0.5
ser.dsrdtr = False
ser.rtscts = False
ser.open()
ser.setDTR(True)
ser.setRTS(True)
time.sleep(0.2)

start = time.monotonic()
total = 0
while time.monotonic() - start < DURATION:
    data = ser.read(4096)
    if not data:
        continue
    total += len(data)
    sys.stdout.buffer.write(data)
    sys.stdout.buffer.flush()

print(f"\n[RESULT] total={total} bytes", file=sys.stderr)
ser.close()
