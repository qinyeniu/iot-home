"""Dual-port long-run logger for node A and the gateway.

Keeps one file per port, reopens the port after a USB disconnect and
writes a short comment line for each open/lost event. Raw serial bytes
are appended unchanged so tools/analyze_long_test.py can parse them.
"""

import argparse
import faulthandler
import os
import sys
import time
from datetime import datetime
from pathlib import Path

import serial


def _stamp() -> str:
    return datetime.now().isoformat(timespec="seconds")


def main() -> int:
    if os.environ.get("LOGGER_STACK_DUMP") == "1":
        faulthandler.dump_traceback_later(20, repeat=True)

    parser = argparse.ArgumentParser()
    parser.add_argument("--ports", default="COM5,COM6")
    parser.add_argument("--hours", type=float, default=24.0)
    parser.add_argument("--out-dir", default="backups/long-test")
    args = parser.parse_args()

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    deadline = time.time() + args.hours * 3600.0

    ports = [p.strip() for p in args.ports.split(",") if p.strip()]
    links: dict[str, serial.Serial | None] = {port: None for port in ports}
    files: dict[str, object] = {}
    retry_at: dict[str, float] = {port: 0.0 for port in ports}
    opened_once: set[str] = set()

    for port in ports:
        path = out_dir / f"{port.lower()}_{_stamp().replace(':', '')}.log"
        files[port] = path.open("wb", buffering=0)
        print(f"{port} -> {path}", flush=True)

    while time.time() < deadline:
        for port in ports:
            handle = files[port]
            link = links[port]
            if link is None:
                if time.time() < retry_at[port]:
                    continue
                try:
                    print(f"[logger] opening {port}", file=sys.stderr, flush=True)
                    # Keep DTR/RTS asserted: deasserting both before open
                    # makes the ESP32-C6 USB-Serial/JTAG endpoint stop
                    # producing console output (observed 2026-11-28),
                    # which yields zero-byte logs for the whole run.
                    link = serial.Serial()
                    link.port = port
                    link.baudrate = 115200
                    # timeout=0 + in_waiting: blocking reads can hang forever
                    # on Windows when a USB CDC endpoint stalls.
                    link.timeout = 0
                    link.dtr = True
                    link.rts = True
                    link.open()
                    print(f"[logger] opened {port}", file=sys.stderr, flush=True)
                    # The USB CDC driver can hand over bytes that were
                    # buffered before this open.  Right after a device reboot
                    # those may end in a partial old line, which the analyzer
                    # would read as a huge uptime rollback.  Flush only the
                    # initial open; reconnects keep their boot banner.
                    if port not in opened_once:
                        link.reset_input_buffer()
                        opened_once.add(port)
                    links[port] = link
                    handle.write(f"\n# {port} opened {_stamp()}\n".encode())
                    handle.flush()
                except (serial.SerialException, OSError) as exc:
                    print(f"[logger] open {port} failed: {exc}", file=sys.stderr, flush=True)
                    handle.write(f"\n# {port} open failed {_stamp()}: {exc}\n".encode())
                    handle.flush()
                    retry_at[port] = time.time() + 2.0
                    continue
            try:
                waiting = link.in_waiting
                if waiting:
                    chunk = link.read(waiting)
                    if chunk:
                        handle.write(chunk)
                        handle.flush()
            except (serial.SerialException, OSError) as exc:
                handle.write(f"\n# {port} lost {_stamp()}: {exc}\n".encode())
                handle.flush()
                try:
                    link.close()
                except Exception:
                    pass
                links[port] = None
                retry_at[port] = time.time() + 0.5
        time.sleep(0.02)

    for port in ports:
        link = links[port]
        if link is not None:
            try:
                link.close()
            except Exception:
                pass
        files[port].close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
