"""Two-board 802.15.4 PHY A/B test using the rf_cli firmware."""

import argparse
import threading
import time
from pathlib import Path

import serial

BEACON_REQ = b"tx 3 8 1 255 255 255 255 7\r\n"


class Reader(threading.Thread):
    def __init__(self, ser: serial.Serial, name: str):
        super().__init__(daemon=True)
        self.ser = ser
        self.name = name
        self.stop = threading.Event()
        self.buf = bytearray()

    def run(self) -> None:
        while not self.stop.is_set():
            data = self.ser.read(self.ser.in_waiting or 1)
            if data:
                self.buf.extend(data)

    def text(self) -> str:
        return self.buf.decode("utf-8", "replace")


def cmd(ser: serial.Serial, line: str, wait: float) -> None:
    ser.write(line.encode() + b"\r\n")
    ser.flush()
    time.sleep(wait)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--tx", default="COM6")
    parser.add_argument("--rx", default="COM7")
    parser.add_argument("--outdir", default="backups")
    parser.add_argument("--frames", type=int, default=10)
    parser.add_argument("--interval", type=float, default=0.4)
    parser.add_argument("--power", type=int, default=20)
    args = parser.parse_args()

    tx = serial.Serial(args.tx, 115200, timeout=0.2)
    rx = serial.Serial(args.rx, 115200, timeout=0.2)
    time.sleep(1.5)

    rx_reader = Reader(rx, "rx")
    rx_reader.start()
    tx_reader = Reader(tx, "tx")
    tx_reader.start()

    cmd(tx, "channel -s 26", 0.3)
    cmd(tx, f"txpower -s {args.power}", 0.3)
    cmd(rx, "channel -s 26", 0.3)
    cmd(rx, "promisc -e", 0.3)
    cmd(rx, "rx -r 1", 0.5)

    for _ in range(args.frames):
        tx.write(BEACON_REQ)
        tx.flush()
        time.sleep(args.interval)

    time.sleep(0.8)
    rx_reader.stop.set()
    tx_reader.stop.set()
    rx_reader.join(timeout=2)
    tx_reader.join(timeout=2)

    stamp = time.strftime("%Y%m%d-%H%M%S")
    outdir = Path(args.outdir)
    out = outdir / f"rf_ab_{args.tx}_tx_{args.rx}_rx_{stamp}.log"
    out.write_text(rx_reader.text(), encoding="utf-8")
    tx_out = outdir / f"rf_ab_{args.tx}_tx_{args.rx}_rx_{stamp}.tx.log"
    tx_out.write_text(tx_reader.text(), encoding="utf-8")
    print(f"rx_frames={rx_reader.text().count('Rx Done')} "
          f"tx_done={tx_reader.text().count('Tx Done')} log={out}")
    tx.close()
    rx.close()


if __name__ == "__main__":
    main()
