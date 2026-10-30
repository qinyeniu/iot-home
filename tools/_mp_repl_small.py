"""小步进运行器：分批写入脚本，多次短读，规避 ClearCommError。"""
import sys, time, serial

port = sys.argv[1]
script_path = sys.argv[2]
wait_s = float(sys.argv[3]) if len(sys.argv) > 3 else 40.0

with open(script_path, "r", encoding="utf-8") as f:
    script = f.read()

p = serial.Serial(port, 115200, timeout=0.2)
try:
    time.sleep(0.8)
    # 中断并等待 REPL
    p.write(b"\x03")
    time.sleep(0.6)
    p.reset_input_buffer()

    # 进入粘贴模式
    p.write(b"\x05")
    time.sleep(0.4)
    p.reset_input_buffer()

    # 分批发送脚本
    data = script.encode("utf-8")
    for i in range(0, len(data), 64):
        p.write(data[i:i+64])
        time.sleep(0.02)

    p.write(b"\x04")  # Ctrl+D 执行

    # 小步读取
    out = bytearray()
    deadline = time.time() + wait_s
    while time.time() < deadline:
        try:
            chunk = p.read(256)
        except Exception:
            time.sleep(0.05)
            continue
        if chunk:
            out.extend(chunk)
            if out[-20:].find(b">>>") != -1:
                break
        else:
            time.sleep(0.05)
    sys.stdout.buffer.write(bytes(out))
    sys.stdout.buffer.write(b"\r\n")
finally:
    p.close()