"""Capture Node A boot logs across a USB unplug/replug.

Opens COM5 without touching BOOT/EN, keeps reading until the requested
duration expires, and transparently reopens the port when Windows reports
the handle invalid after a physical disconnect.
"""

import sys
import time

import serial


def main() -> int:
    port = sys.argv[1] if len(sys.argv) > 1 else "COM5"
    out_path = sys.argv[2] if len(sys.argv) > 2 else "nodeA_replug_capture.bin"
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 180.0

    deadline = time.time() + seconds
    link = None
    base = time.time()
    with open(out_path, "wb") as handle:
        while time.time() < deadline:
            if link is None:
                try:
                    link = serial.Serial(port, 115200, timeout=0.2)
                    link.rts = False  # BOOT high
                    link.dtr = False  # EN released
                    handle.write(
                        f"\n[CAPTURE] port open at t={time.time() - base:.2f}s\n".encode()
                    )
                    handle.flush()
                except (serial.SerialException, OSError):
                    time.sleep(0.2)
                    continue
            try:
                chunk = link.read(4096)
                if chunk:
                    handle.write(chunk)
                    handle.flush()
            except (serial.SerialException, OSError):
                try:
                    link.close()
                except Exception:
                    pass
                link = None
                handle.write(
                    f"\n[CAPTURE] port lost at t={time.time() - base:.2f}s\n".encode()
                )
                handle.flush()
                time.sleep(0.2)
    if link is not None:
        link.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
