"""Read-only dual serial capture for gateway + node A join diagnosis."""

import argparse
import threading
import time
from datetime import datetime
from pathlib import Path

import serial


def hard_reset(ser: serial.Serial) -> None:
    ser.dtr = False
    ser.rts = True
    time.sleep(0.15)
    ser.rts = False
    time.sleep(0.05)


def pump(ser: serial.Serial, out_path: Path, stop: threading.Event) -> None:
    with out_path.open("wb") as handle:
        while not stop.is_set():
            try:
                data = ser.read(ser.in_waiting or 1)
            except serial.SerialException as exc:
                handle.write(f"\n[serial-error] {exc}\n".encode("utf-8", "replace"))
                handle.flush()
                break
            if data:
                handle.write(data)
                handle.flush()
    ser.close()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--gateway", default="COM6")
    parser.add_argument("--node", default="COM5")
    parser.add_argument("--seconds", type=float, default=120.0)
    parser.add_argument("--node-delay", type=float, default=6.0)
    parser.add_argument("--no-reset", action="store_true")
    parser.add_argument("--outdir", default="backups")
    args = parser.parse_args()

    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    outdir = Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    gw_log = outdir / f"gw_join_capture_{stamp}.log"
    node_log = outdir / f"nodeA_join_capture_{stamp}.log"

    gw = serial.Serial(args.gateway, 115200, timeout=0.2)
    if not args.no_reset:
        hard_reset(gw)
    print(f"gateway {'attached' if args.no_reset else 'reset'} "
          f"via {args.gateway} -> {gw_log}")
    stop = threading.Event()
    gw_thread = threading.Thread(target=pump, args=(gw, gw_log, stop), daemon=True)
    gw_thread.start()

    time.sleep(args.node_delay)
    node = serial.Serial(args.node, 115200, timeout=0.2)
    if not args.no_reset:
        hard_reset(node)
    print(f"node {'attached' if args.no_reset else 'reset'} "
          f"via {args.node} -> {node_log}")
    node_thread = threading.Thread(target=pump, args=(node, node_log, stop), daemon=True)
    node_thread.start()

    time.sleep(args.seconds)
    stop.set()
    gw_thread.join(timeout=3)
    node_thread.join(timeout=3)
    print("capture done")


if __name__ == "__main__":
    main()
