import argparse
import os
import threading
import time
from datetime import datetime

import serial


ROOT = r"C:\Users\HJB\Documents\iot-home"


def reader(port, path, seconds, stop_event):
    end = time.time() + seconds
    total = 0
    with open(path, "w", encoding="utf-8", buffering=1) as f:
        while time.time() < end and not stop_event.is_set():
            try:
                s = serial.Serial()
                s.port = port
                s.baudrate = 115200
                s.dtr = False
                s.rts = False
                s.timeout = 0.3
                s.open()
                s.dtr = False
                s.rts = False
                f.write(f"# opened {port} at {datetime.now().isoformat()}\n")
                f.flush()
                while time.time() < end and not stop_event.is_set():
                    chunk = s.read(4096)
                    if chunk:
                        f.write(chunk.decode("utf-8", "replace"))
                        f.flush()
                        total += len(chunk)
                s.close()
            except Exception as exc:
                f.write(f"\n# {port} error at {datetime.now().isoformat()}: {exc}\n")
                f.flush()
                time.sleep(1.0)
    print(f"{port}_BYTES={total}", flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tag", required=True)
    parser.add_argument("--seconds", type=int, default=300)
    args = parser.parse_args()

    paths = {
        "COM6": os.path.join(ROOT, "tools", f"com6_{args.tag}.log"),
        "COM7": os.path.join(ROOT, "tools", f"com7_{args.tag}.log"),
    }
    stop_event = threading.Event()
    threads = [
        threading.Thread(target=reader, args=(port, paths[port], args.seconds, stop_event), daemon=True)
        for port in paths
    ]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    for port, path in paths.items():
        print(f"{port}_SIZE={os.path.getsize(path)}", flush=True)


if __name__ == "__main__":
    main()
