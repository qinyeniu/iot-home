"""M5 cold-start and sensor-replug acceptance recorder.

This tool only opens a serial port when one of the hardware subcommands is
used. `selftest` runs entirely on synthetic log lines and is safe without
hardware.

Typical usage (after the user is physically ready):

    python tools/m5_acceptance_serial.py selftest
    python tools/m5_acceptance_serial.py cold-start --port COM5 --cycles 5
    python tools/m5_acceptance_serial.py sensor-replug --port COM5 \
        --sensor aht21 --cycles 2

The tool never flashes, erases NVS, or changes Wi-Fi settings. Opening an
ESP32 USB-Serial/JTAG port may still reset the board; DTR/RTS are kept
inactive after open.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import time
from dataclasses import asdict, dataclass, field
from datetime import datetime
from pathlib import Path
from typing import Callable, Optional

try:
    import serial
except ImportError:  # pragma: no cover - exercised only on missing pyserial
    serial = None


BOOT_PATTERNS = (
    re.compile(r"ESP-ROM:esp32c6"),
    re.compile(r"boot:\s*ESP-IDF"),
    re.compile(r"app_init:\s*Project name:"),
)

PANIC_PATTERNS = (
    re.compile(r"Guru Meditation"),
    re.compile(r"Stack protection fault"),
    re.compile(r"assert failed", re.IGNORECASE),
    re.compile(r"Task watchdog got triggered"),
    re.compile(r"Brownout detector was triggered"),
    re.compile(r"abort\(\) was called"),
)

META_RE = re.compile(r"META:\s*(\{.*\})")
HEALTH_RE = re.compile(r"HEALTH heap=(\d+) min=(\d+) stack=(\d+)(.*)$")
HEALTH_FIELD_RE = re.compile(
    r"([a-z0-9_]+)=(-?\d+)/(-?\d+)/(-?\d+)/(-?\d+)/(-?\d+)/(-?\d+)/(-?\d+)")

SENSOR_KEYS = ("aht21", "bh1750", "bmp280", "ens160", "mpu", "radar")

# 拔 I2C 总线（SDA=IO2 / SCL=IO3）只会影响这五个传感器；
# LD2410C 走 UART，必须单独用 sensor-replug 验证。
BUS_I2C_SENSOR_KEYS = ("aht21", "bh1750", "bmp280", "ens160", "mpu")

SENSOR_RECOVERY_PATTERNS = {
    "aht21": (
        re.compile(r"AHT21:\s*driver recovered"),
        re.compile(r"AHT20 setup recovered"),
        re.compile(r"AHT20:\s*readings recovered"),
    ),
    "bh1750": (
        re.compile(r"BH1750:\s*driver recovered"),
        re.compile(r"BH1750 setup recovered"),
        re.compile(r"BH1750:\s*readings recovered"),
    ),
    "bmp280": (re.compile(r"BMP280 driver recovered"),),
    "mpu": (re.compile(r"IMU driver recovered"),),
    "ens160": (re.compile(r"ENS160 driver recovered"),),
    "radar": (re.compile(r"LD2410C driver recovered"),),
}

SENSOR_LABELS = {
    "aht21": "AHT20/AHT21",
    "bh1750": "BH1750",
    "bmp280": "BMP280",
    "mpu": "MPU6500/MPU6050",
    "ens160": "ENS160",
    "radar": "LD2410C",
}

# 冷启动判定：六个生产驱动都完成初始化即可通过，不再空等 180 s 采样周期。
# ENS160 预热和雷达首帧由 24 h 长测/断线重插覆盖，不属于“启动是否成功”。
DRIVER_READY_PATTERNS = {
    "aht21": (
        re.compile(r"AHT21:\s*driver ready"),
        re.compile(r"AHT20 initial setup: OK"),
    ),
    "bh1750": (
        re.compile(r"BH1750:\s*driver ready"),
        re.compile(r"BH1750 initial setup: OK"),
    ),
    "bmp280": (re.compile(r"BMP280 setup OK"),),
    "ens160": (re.compile(r"ENS160 setup OK"),),
    "mpu": (re.compile(r"IMU setup OK"),),
    "radar": (re.compile(r"LD2410C setup OK"),),
}


@dataclass
class Health:
    online: int
    last_error: int
    consecutive_failures: int
    read_ok: int
    read_fail: int
    invalid_samples: int
    recover_attempts: int


@dataclass
class CycleResult:
    cycle: int
    status: str
    detail: str = ""
    duration_s: float = 0.0
    boot_seen: bool = False
    ready_seen: bool = False
    panic: list[str] = field(default_factory=list)
    evidence: list[str] = field(default_factory=list)
    recovered: list[str] = field(default_factory=list)
    offline_seen: list[str] = field(default_factory=list)


def _matches(patterns: tuple[re.Pattern[str], ...], line: str) -> bool:
    return any(pattern.search(line) for pattern in patterns)


def is_boot(line: str) -> bool:
    return _matches(BOOT_PATTERNS, line)


def is_panic(line: str) -> bool:
    return _matches(PANIC_PATTERNS, line)


def parse_meta(line: str) -> Optional[dict]:
    match = META_RE.search(line)
    if not match:
        return None
    try:
        data = json.loads(match.group(1))
    except json.JSONDecodeError:
        return None
    return data if isinstance(data, dict) else None


def is_fresh_meta(line: str) -> bool:
    """判断 META 是否来自刚启动的会话（uptime 小于 10 秒）。"""
    meta = parse_meta(line)
    if not isinstance(meta, dict):
        return False
    up_ms = meta.get("up_ms")
    return isinstance(up_ms, int) and 0 <= up_ms <= 10000


RADAR_VALID_BIT = 1 << 5


def meta_channel_valid(line: str, bit: int) -> bool:
    """META valid 位图里指定通道是否有效。"""
    meta = parse_meta(line)
    if not isinstance(meta, dict):
        return False
    valid = meta.get("valid")
    return isinstance(valid, int) and (valid & bit) != 0


def parse_health(line: str) -> dict[str, Health]:
    match = HEALTH_RE.search(line)
    if not match:
        return {}
    sensors: dict[str, Health] = {}
    for field_match in HEALTH_FIELD_RE.finditer(match.group(4)):
        values = [int(value) for value in field_match.groups()[1:]]
        if len(values) != 7:
            continue
        sensors[field_match.group(1)] = Health(*values)
    return sensors


def all_sensors_online(sensors: dict[str, Health]) -> bool:
    return all(
        key in sensors and sensors[key].online == 1
        for key in SENSOR_KEYS
    )


def is_ready_meta(data: Optional[dict]) -> bool:
    if not data:
        return False
    try:
        valid = int(data.get("valid", 0))
        err_mask = int(data.get("err_mask", -1))
    except (TypeError, ValueError):
        return False
    return valid >= 63 and err_mask == 0


def sensor_recovery_match(sensor: str, line: str) -> bool:
    return _matches(SENSOR_RECOVERY_PATTERNS[sensor], line)


class BusRecoveryTracker:
    """跟踪一次 I2C 总线断线后五个传感器是否全部恢复。"""

    def __init__(self, baseline: Optional[dict[str, int]]) -> None:
        self.baseline = baseline or {}
        self.pending: set[str] = set(BUS_I2C_SENSOR_KEYS)
        self.offline_seen: set[str] = set()
        self.evidence: list[str] = []

    def feed(self, line: str) -> bool:
        for sensor in BUS_I2C_SENSOR_KEYS:
            if sensor in self.pending and sensor_recovery_match(sensor, line):
                self.pending.discard(sensor)
                self.evidence.append(f"{sensor}: {line}")
        sensors = parse_health(line)
        if not sensors:
            return not self.pending
        for sensor, health in sensors.items():
            if sensor not in self.pending:
                continue
            if health.online == 0:
                self.offline_seen.add(sensor)
                continue
            baseline = self.baseline.get(sensor)
            recovered = (health.read_ok > baseline
                         if baseline is not None
                         else health.read_ok > 0)
            if recovered:
                self.pending.discard(sensor)
                self.evidence.append(f"{sensor}: {line}")
        return not self.pending

    @property
    def recovered(self) -> list[str]:
        return [s for s in BUS_I2C_SENSOR_KEYS if s not in self.pending]


class SerialSession:
    def __init__(self, port: str, baud: int, log_path: Path,
                 verbose: bool = False) -> None:
        self.port = port
        self.baud = baud
        self.log_path = log_path
        self.verbose = verbose
        self._serial = None
        self._buffer = ""
        self._raw = None

    def open(self) -> None:
        if serial is None:
            raise RuntimeError("pyserial is not installed")
        self.log_path.parent.mkdir(parents=True, exist_ok=True)
        self._raw = self.log_path.open("ab")
        try:
            self._serial = serial.Serial(
                port=self.port,
                baudrate=self.baud,
                timeout=0.2,
                write_timeout=0.2,
            )
        except (serial.SerialException, OSError):
            self._raw.close()
            self._raw = None
            raise
        try:
            self._serial.dtr = False
            self._serial.rts = False
        except (AttributeError, OSError):
            pass
        # 丢弃重连前驱动缓冲里的旧数据，避免把旧启动行当成新冷启动。
        try:
            self._serial.reset_input_buffer()
        except (AttributeError, OSError, serial.SerialException):
            pass

    def close(self) -> None:
        if self._serial is not None:
            try:
                self._serial.close()
            except (serial.SerialException, OSError):
                pass
            self._serial = None
        if self._raw is not None:
            try:
                self._raw.flush()
                self._raw.close()
            except OSError:
                pass
            self._raw = None
        self._buffer = ""

    def ensure_open(self) -> bool:
        if self._serial is not None and self._serial.is_open:
            return True
        self.close()
        try:
            self.open()
            return True
        except (RuntimeError, serial.SerialException, OSError):
            return False

    def readline(self) -> Optional[str]:
        if self._serial is None or not self._serial.is_open:
            return None
        # 一次 read(4096) 可能带回多行；先把缓冲区里已有的完整行消费掉，
        # 否则设备静默后剩余行会一直留在缓冲区，直到下一次新数据到达。
        if "\n" in self._buffer:
            line, self._buffer = self._buffer.split("\n", 1)
            line = line.rstrip("\r")
            if self.verbose:
                print(f"[serial] {line}", flush=True)
            return line
        try:
            data = self._serial.read(4096)
        except (serial.SerialException, OSError):
            self.close()
            return None
        if not data:
            return None
        if self._raw is not None:
            self._raw.write(data)
            self._raw.flush()
        self._buffer += data.decode("utf-8", errors="replace")
        if "\n" not in self._buffer:
            return None
        line, self._buffer = self._buffer.split("\n", 1)
        line = line.rstrip("\r")
        if self.verbose:
            print(f"[serial] {line}", flush=True)
        return line

    def flush_input(self) -> None:
        """丢弃断线窗口积压的旧数据，避免把断线前的 HEALTH 当恢复。"""
        self._buffer = ""
        if self._serial is not None and self._serial.is_open:
            try:
                self._serial.reset_input_buffer()
            except (AttributeError, OSError, serial.SerialException):
                pass


def wait_for_line(
    session: SerialSession,
    timeout_s: float,
    predicate: Callable[[str], bool],
) -> tuple[str, str, list[str]]:
    """Wait for a line matching predicate.

    Returns (state, line, panic_lines), where state is "ok", "panic" or
    "timeout".
    """
    deadline = time.monotonic() + timeout_s
    panics: list[str] = []
    while time.monotonic() < deadline:
        if not session.ensure_open():
            time.sleep(0.3)
            continue
        line = session.readline()
        if line is None:
            continue
        if is_panic(line):
            panics.append(line)
            return "panic", line, panics
        if predicate(line):
            return "ok", line, panics
    return "timeout", "", panics


def wait_for_port_absent(port: str, timeout_s: float) -> bool:
    """等待串口从系统中消失，用于确认用户真的断了电。

    打开 USB-Serial/JTAG 串口本身可能触发一次复位。如果只等启动标记，
    这次复位会被误当成一次冷启动，证据不成立。
    """
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            probe = serial.Serial(port, 115200, timeout=0)
        except serial.SerialException as exc:
            message = str(exc).lower()
            if ("could not open port" in message
                    or "file not found" in message
                    or "cannot find" in message
                    or "系统找不到" in message):
                return True
            time.sleep(0.3)
        else:
            probe.close()
            time.sleep(0.3)
    return False


def drain_for(
    session: SerialSession,
    seconds: float,
    on_line: Callable[[str], None],
) -> None:
    """在固定窗口内持续消费串口，避免缓冲区堆积。"""
    deadline = time.monotonic() + seconds
    next_report = 0.0
    while time.monotonic() < deadline:
        if not session.ensure_open():
            time.sleep(0.3)
            continue
        line = session.readline()
        if line is not None:
            on_line(line)
        now = time.monotonic()
        if now >= next_report:
            print(f"  断线剩余 {deadline - now:.0f}s", end="\r", flush=True)
            next_report = now + 5.0
    print(" " * 30, end="\r", flush=True)


def _write_json(path: Path, payload: dict) -> None:
    path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )


def _write_markdown(path: Path, title: str, rows: list[CycleResult],
                    extra: str = "") -> None:
    lines = [
        f"# {title}",
        "",
        f"生成时间：{datetime.now().isoformat(timespec='seconds')}",
        "",
    ]
    if extra:
        lines.extend([extra, ""])
    lines.extend([
        "| 轮次 | 结果 | 用时(s) | 说明 |",
        "|---:|---|---:|---|",
    ])
    for row in rows:
        detail = row.detail.replace("|", "/")
        lines.append(
            f"| {row.cycle} | {row.status} | {row.duration_s:.2f} | {detail} |")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def _new_run_dir(base: Path, kind: str) -> Path:
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    path = base / f"m5-{kind}-{stamp}"
    path.mkdir(parents=True, exist_ok=False)
    return path


def run_cold_start(args: argparse.Namespace) -> int:
    run_dir = _new_run_dir(Path(args.out_dir), "cold-start")
    log_path = run_dir / "serial.log"
    json_path = run_dir / "cold-start.json"
    md_path = run_dir / "cold-start.md"
    session = SerialSession(args.port, args.baud, log_path, args.verbose)
    results: list[CycleResult] = []
    failures = 0

    print(f"输出目录：{run_dir}")
    print("冷启动判定：看到启动标记 + 六个驱动初始化完成，"
          "且窗口内无 panic/断言/看门狗/Brownout。")

    try:
        for cycle in range(1, args.cycles + 1):
            print(f"\n[{cycle}/{args.cycles}] 请拔掉节点电源（USB），"
                  f"等待工具确认断电...",
                  flush=True)
            session.close()
            if not wait_for_port_absent(args.port, args.power_off_timeout):
                result = CycleResult(
                    cycle=cycle,
                    status="FAIL",
                    detail="未检测到断电：串口一直存在，冷启动证据不成立",
                )
                results.append(result)
                failures += 1
                _write_json(json_path, {
                    "port": args.port,
                    "cycles_requested": args.cycles,
                    "results": [asdict(r) for r in results],
                })
                _write_markdown(md_path, "M5 冷启动验收", results)
                if not args.keep_going:
                    break
                continue
            print("  已确认断电；请插回 USB 上电。"
                  f"正在等待启动（{args.boot_timeout}s 超时）...",
                  flush=True)
            boot_state, boot_line, boot_panics = wait_for_line(
                session, args.boot_timeout,
                lambda current: is_boot(current) or is_fresh_meta(current))
            if boot_state != "ok":
                result = CycleResult(
                    cycle=cycle,
                    status="FAIL",
                    detail=f"启动标记未出现（{boot_state}）",
                    panic=boot_panics,
                )
                results.append(result)
                failures += 1
                _write_json(json_path, {"results": [asdict(r) for r in results]})
                _write_markdown(md_path, "M5 冷启动验收", results)
                if not args.keep_going:
                    break
                continue

            started = time.monotonic()
            print(f"  已看到启动标记：{boot_line}")
            print(f"  等待六个驱动初始化（{args.ready_timeout}s 超时）...",
                  flush=True)
            seen_drivers: set[str] = set()
            driver_lines: list[str] = []

            def ready_predicate(line: str) -> bool:
                if is_ready_meta(parse_meta(line)):
                    return True
                for name, patterns in DRIVER_READY_PATTERNS.items():
                    if name not in seen_drivers and _matches(patterns, line):
                        seen_drivers.add(name)
                        driver_lines.append(line)
                return len(seen_drivers) == len(DRIVER_READY_PATTERNS)

            ready_state, ready_line, ready_panics = wait_for_line(
                session, args.ready_timeout, ready_predicate)
            duration = time.monotonic() - started
            panics = boot_panics + ready_panics
            if ready_state == "ok" and not panics:
                status = "PASS"
                if len(seen_drivers) == len(DRIVER_READY_PATTERNS):
                    detail = (f"六个驱动初始化完成："
                              f"{', '.join(sorted(seen_drivers))}")
                else:
                    detail = ready_line
            elif panics:
                status = "FAIL"
                detail = "检测到 panic/复位标记"
            else:
                status = "FAIL"
                detail = "传感器就绪超时"

            result = CycleResult(
                cycle=cycle,
                status=status,
                detail=detail,
                duration_s=duration,
                boot_seen=True,
                ready_seen=(ready_state == "ok"),
                panic=panics,
                evidence=([boot_line] + driver_lines
                          + ([ready_line] if ready_line else [])),
            )
            results.append(result)
            if status != "PASS":
                failures += 1
            _write_json(json_path, {
                "port": args.port,
                "cycles_requested": args.cycles,
                "results": [asdict(r) for r in results],
            })
            _write_markdown(md_path, "M5 冷启动验收", results)
            print(f"  {status} 用时 {duration:.2f}s")
            if status != "PASS" and not args.keep_going:
                break
    finally:
        session.close()

    passed = sum(1 for result in results if result.status == "PASS")
    print(f"\n冷启动完成：{passed}/{len(results)} PASS，"
          f"输出 {json_path}")
    return 0 if failures == 0 and len(results) == args.cycles else 1


def run_bus_replug(args: argparse.Namespace) -> int:
    run_dir = _new_run_dir(Path(args.out_dir), "bus-replug")
    log_path = run_dir / "serial.log"
    json_path = run_dir / "bus-replug.json"
    md_path = run_dir / "bus-replug.md"
    session = SerialSession(args.port, args.baud, log_path, args.verbose)
    results: list[CycleResult] = []
    failures = 0
    baseline: Optional[dict[str, int]] = None

    print(f"输出目录：{run_dir}")
    print("总线：I2C SDA=IO2（只拔 SDA 即可）；覆盖五个 I2C 传感器；"
          "LD2410C 走 UART，不在此项。")

    try:
        print("等待 HEALTH 基线（最多 210s）...", flush=True)
        state, line, panics = wait_for_line(
            session, 210.0, lambda current: bool(parse_health(current)))
        if state == "ok":
            sensors = parse_health(line)
            baseline = {
                name: sensors[name].read_ok
                for name in BUS_I2C_SENSOR_KEYS if name in sensors
            }
            print(f"基线 read_ok={baseline}")
        else:
            print("未取得 HEALTH 基线，将用恢复日志/read_ok>0 判定。")
        if panics:
            print("基线窗口检测到 panic，停止。", file=sys.stderr)
            return 1

        for cycle in range(1, args.cycles + 1):
            input(
                f"\n[{cycle}/{args.cycles}] 请保持节点 USB 供电，只拔下 "
                f"I2C 总线 SDA=IO2（SCL 可不动；不要拔 VCC/GND），"
                f"然后按 Enter 开始断线窗口..."
            )
            tracker = BusRecoveryTracker(baseline)
            print(f"  断线保持 {args.disconnect_seconds:.0f}s ...", flush=True)
            drain_for(session, args.disconnect_seconds, tracker.feed)

            input("请插回 IO2（SDA），然后按 Enter 开始恢复计时...")
            session.flush_input()
            tracker.pending = set(BUS_I2C_SENSOR_KEYS)
            started = time.monotonic()
            state, line, panics = wait_for_line(
                session, args.recovery_timeout, tracker.feed)
            duration = time.monotonic() - started

            if state == "ok" and not panics:
                status = "PASS"
                detail = (
                    f"五路 I2C 全部恢复：{', '.join(tracker.recovered)}；"
                    f"断线期间离线："
                    f"{', '.join(sorted(tracker.offline_seen)) or '未捕获'}"
                )
            elif panics:
                status = "FAIL"
                detail = "恢复窗口检测到 panic/复位标记"
            else:
                status = "FAIL"
                detail = "I2C 总线恢复超时"

            result = CycleResult(
                cycle=cycle,
                status=status,
                detail=detail,
                duration_s=duration,
                ready_seen=(state == "ok"),
                panic=panics,
                evidence=tracker.evidence[-8:],
                recovered=tracker.recovered,
                offline_seen=sorted(tracker.offline_seen),
            )
            results.append(result)
            if status != "PASS":
                failures += 1
            _write_json(json_path, {
                "port": args.port,
                "bus": "I2C SDA=IO2 SCL=IO3",
                "cycles_requested": args.cycles,
                "baseline_read_ok": baseline,
                "results": [asdict(r) for r in results],
            })
            _write_markdown(
                md_path,
                "M5 I2C 总线级断线/重插验收",
                results,
                extra=(f"断开时长：{args.disconnect_seconds:.0f}s；"
                       f"覆盖：{', '.join(BUS_I2C_SENSOR_KEYS)}；"
                       f"基线 read_ok：{baseline}"),
            )
            print(f"  {status} 恢复用时 {duration:.2f}s")
            if status != "PASS" and not args.keep_going:
                break
    finally:
        session.close()

    passed = sum(1 for result in results if result.status == "PASS")
    print(f"\nI2C 总线重插完成：{passed}/{len(results)} PASS，"
          f"输出 {json_path}")
    return 0 if failures == 0 and len(results) == args.cycles else 1


def run_sensor_replug(args: argparse.Namespace) -> int:
    sensor = args.sensor
    if sensor not in SENSOR_RECOVERY_PATTERNS:
        print(f"不支持的传感器：{sensor}", file=sys.stderr)
        return 2

    run_dir = _new_run_dir(Path(args.out_dir), f"replug-{sensor}")
    log_path = run_dir / "serial.log"
    json_path = run_dir / f"replug-{sensor}.json"
    md_path = run_dir / f"replug-{sensor}.md"
    session = SerialSession(args.port, args.baud, log_path, args.verbose)
    results: list[CycleResult] = []
    failures = 0
    baseline: Optional[int] = None

    print(f"输出目录：{run_dir}")
    print(f"传感器：{SENSOR_LABELS[sensor]}")

    try:
        print("等待有效基线（雷达认 META valid，最多 240s）...",
              flush=True)

        def baseline_ready(current: str) -> bool:
            if sensor == "radar" and meta_channel_valid(
                    current, RADAR_VALID_BIT):
                return True
            sensors = parse_health(current)
            return sensor in sensors and sensors[sensor].read_ok > 0

        state, line, panics = wait_for_line(
            session, 240.0, baseline_ready)
        if state == "ok":
            sensors = parse_health(line)
            baseline = (sensors[sensor].read_ok
                        if sensor in sensors else None)
            print(f"基线 read_ok={baseline}；{line}")
        else:
            print("未取得有效基线，停止，"
                  "避免把断线前的旧累计值当成恢复。", file=sys.stderr)
            return 1
        if panics:
            print("基线窗口检测到 panic，停止。", file=sys.stderr)
            return 1

        for cycle in range(1, args.cycles + 1):
            input(f"\n[{cycle}/{args.cycles}] 请拔下 {SENSOR_LABELS[sensor]}，"
                  f"然后按 Enter 开始断线窗口...")
            print(f"  断线保持 {args.disconnect_seconds:.0f}s ...", flush=True)
            drain_for(session, args.disconnect_seconds, lambda line: None)

            input(f"请重新插回 {SENSOR_LABELS[sensor]}，然后按 Enter 开始计时...")
            session.flush_input()
            started = time.monotonic()
            failure_evidence: list[str] = []

            def recovery_predicate(current: str) -> bool:
                if sensor == "radar" and meta_channel_valid(
                        current, RADAR_VALID_BIT):
                    failure_evidence.append(current)
                    return True
                if sensor_recovery_match(sensor, current):
                    failure_evidence.append(current)
                    return True
                sensors = parse_health(current)
                if not sensors or sensor not in sensors:
                    return False
                health = sensors[sensor]
                if baseline is None:
                    return False
                elif health.online == 1 and health.read_ok > baseline:
                    failure_evidence.append(current)
                    return True
                return False

            state, line, panics = wait_for_line(
                session, args.recovery_timeout, recovery_predicate)
            duration = time.monotonic() - started
            if state == "ok" and not panics:
                status = "PASS"
                detail = line
            elif panics:
                status = "FAIL"
                detail = "恢复窗口检测到 panic/复位标记"
            else:
                status = "FAIL"
                detail = "恢复超时"
            result = CycleResult(
                cycle=cycle,
                status=status,
                detail=detail,
                duration_s=duration,
                ready_seen=(state == "ok"),
                panic=panics,
                evidence=failure_evidence[-3:],
            )
            results.append(result)
            if status != "PASS":
                failures += 1
            _write_json(json_path, {
                "port": args.port,
                "sensor": sensor,
                "cycles_requested": args.cycles,
                "baseline_read_ok": baseline,
                "results": [asdict(r) for r in results],
            })
            _write_markdown(
                md_path,
                f"M5 {SENSOR_LABELS[sensor]} 断线/重插验收",
                results,
                extra=f"断开时长：{args.disconnect_seconds:.0f}s；"
                      f"基线 read_ok：{baseline}",
            )
            print(f"  {status} 恢复用时 {duration:.2f}s")
            if status != "PASS" and not args.keep_going:
                break
    finally:
        session.close()

    passed = sum(1 for result in results if result.status == "PASS")
    print(f"\n{SENSOR_LABELS[sensor]} 重插完成：{passed}/{len(results)} PASS，"
          f"输出 {json_path}")
    return 0 if failures == 0 and len(results) == args.cycles else 1


def run_selftest() -> int:
    checks = 0

    def check(condition: bool, label: str) -> None:
        nonlocal checks
        if not condition:
            raise SystemExit(f"SELFTEST FAILED: {label}")
        checks += 1

    boot = "ESP-ROM:esp32c6-20220919"
    meta = ('I (948709) zb-sensor: META: {"v":1,"seq":8,"up_ms":948477,'
            '"valid":63,"err_mask":0,"err":"OK"}')
    health = (
        "I (1146669) zb-sensor: HEALTH heap=336000 min=335740 stack=2392 "
        "aht21=1/0/0/10/0/0/0 bh1750=1/0/0/10/0/0/0 "
        "bmp280=1/0/0/10/0/0/0 ens160=1/0/0/10/0/0/0 "
        "mpu=1/0/0/10/0/0/0 radar=1/0/0/2281/0/0/0")

    check(is_boot(boot), "boot marker")
    check(is_ready_meta(parse_meta(meta)), "META ready")
    fresh_meta = ('I (5707) zb-sensor: META: {"v":1,"seq":1,'
                  '"up_ms":5477,"valid":23,"err_mask":40,'
                  '"err":"NOT_READY"}')
    check(is_fresh_meta(fresh_meta), "META fresh")
    check(not is_fresh_meta(
        'I (218628) zb-sensor: META: {"up_ms":218398,"valid":63}'),
        "META not fresh")
    check(not is_fresh_meta("no meta here"), "META missing")
    check(not is_ready_meta({"valid": 31, "err_mask": 0}), "META invalid")
    check(not is_ready_meta({"valid": 63, "err_mask": 1}), "META err_mask")
    sensors = parse_health(health)
    check(set(sensors) == set(SENSOR_KEYS), "HEALTH keys")
    check(all_sensors_online(sensors), "HEALTH online")
    check(sensors["aht21"].read_ok == 10, "HEALTH read_ok")
    check(is_panic("Guru Meditation Error: Stack protection fault"), "panic")
    check(not is_panic("rst:0x1 (POWERON),boot:0x6b (SPI_FAST_FLASH_BOOT)"),
          "normal reset reason is not panic")
    for name, patterns in SENSOR_RECOVERY_PATTERNS.items():
        sample = {
            "aht21": "AHT20: readings recovered after 1 failed round(s)",
            "bh1750": "BH1750: readings recovered after 1 failed round(s)",
            "bmp280": "BMP280 driver recovered",
            "mpu": "IMU driver recovered",
            "ens160": "ENS160 driver recovered",
            "radar": "LD2410C driver recovered",
        }[name]
        check(_matches(patterns, sample), f"recovery {name}")
    driver_samples = {
        "aht21": "I (5287) zb-sensor: AHT21: driver ready (addr=0x38)",
        "bh1750": "I (5287) zb-sensor: BH1750: driver ready (addr=0x23)",
        "bmp280": "I (5557) zb-sensor: BMP280 setup OK",
        "ens160": "I (5577) zb-sensor: ENS160 setup OK",
        "mpu": "I (5707) zb-sensor: IMU setup OK (MPU6500/MPU6050)",
        "radar": "I (5707) zb-sensor: LD2410C setup OK",
    }
    for name, patterns in DRIVER_READY_PATTERNS.items():
        check(_matches(patterns, driver_samples[name]), f"driver ready {name}")

    class _SilentSerial:
        is_open = True

        def read(self, _size: int) -> bytes:
            return b""

    buffered = SerialSession.__new__(SerialSession)
    buffered.port = "TEST"
    buffered.baud = 115200
    buffered.log_path = Path("unused")
    buffered.verbose = False
    buffered._serial = _SilentSerial()
    buffered._buffer = "line1\nline2\nline3\n"
    buffered._raw = None
    check(buffered.readline() == "line1", "buffered readline 1")
    check(buffered.readline() == "line2", "buffered readline 2")
    check(buffered.readline() == "line3", "buffered readline 3")
    buffered._buffer = "stale\n"
    buffered.flush_input()
    check(buffered._buffer == "", "flush input clears buffer")
    check(meta_channel_valid('META: {"valid": 63}', RADAR_VALID_BIT),
          "meta radar valid")
    check(not meta_channel_valid('META: {"valid": 31}', RADAR_VALID_BIT),
          "meta radar invalid")

    bus_tracker = BusRecoveryTracker({
        name: 10 for name in BUS_I2C_SENSOR_KEYS
    })
    bus_recovery_lines = (
        "AHT21: driver recovered",
        "BH1750: driver recovered",
        "BMP280 driver recovered",
        "ENS160 driver recovered",
        "IMU driver recovered",
    )
    for index, sample in enumerate(bus_recovery_lines):
        finished = bus_tracker.feed(sample)
        check(finished == (index == len(bus_recovery_lines) - 1),
              f"bus recovery step {index + 1}")
    check(bus_tracker.pending == set(), "bus recovery pending empty")

    health_tracker = BusRecoveryTracker({
        name: 5 for name in BUS_I2C_SENSOR_KEYS
    })
    health_line = (
        "I (1) zb-sensor: HEALTH heap=1 min=1 stack=1 "
        "aht21=1/0/0/6/0/0/0 bh1750=1/0/0/6/0/0/0 "
        "bmp280=1/0/0/6/0/0/0 ens160=1/0/0/6/0/0/0 "
        "mpu=1/0/0/6/0/0/0"
    )
    check(health_tracker.feed(health_line), "bus health recovery")

    offline_tracker = BusRecoveryTracker({})
    offline_line = (
        "I (1) zb-sensor: HEALTH heap=1 min=1 stack=1 "
        "aht21=0/8/1/5/0/0/0"
    )
    check(not offline_tracker.feed(offline_line), "bus offline pending")
    check(offline_tracker.offline_seen == {"aht21"}, "bus offline seen")
    print(f"SELFTEST PASSED ({checks} checks)")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="M5 cold-start and sensor-replug acceptance recorder")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("selftest", help="run parser self-test without hardware")

    cold = sub.add_parser("cold-start", help="record cold-start cycles")
    cold.add_argument("--port", required=True, help="serial port, e.g. COM5")
    cold.add_argument("--baud", type=int, default=115200)
    cold.add_argument("--cycles", type=int, default=5)
    cold.add_argument("--boot-timeout", type=float, default=90.0)
    # 驱动初始化在启动后约 6 s 完成；不再等 180 s 采样周期。
    cold.add_argument("--ready-timeout", type=float, default=60.0)
    cold.add_argument("--power-off-timeout", type=float, default=120.0,
                      help="等待串口消失（确认真正断电）的超时")
    cold.add_argument("--out-dir", default="backups")
    cold.add_argument("--keep-going", action="store_true",
                      help="continue after a failed cycle")
    cold.add_argument("--verbose", action="store_true")
    cold.set_defaults(func=run_cold_start)

    replug = sub.add_parser("sensor-replug",
                            help="record one sensor disconnect/reconnect cycles")
    replug.add_argument("--port", required=True, help="serial port, e.g. COM5")
    replug.add_argument("--baud", type=int, default=115200)
    replug.add_argument("--sensor", required=True,
                        choices=sorted(SENSOR_RECOVERY_PATTERNS))
    replug.add_argument("--cycles", type=int, default=2)
    replug.add_argument("--disconnect-seconds", type=float, default=190.0,
                        help="must exceed the 3-minute sensor sample interval")
    replug.add_argument("--recovery-timeout", type=float, default=240.0)
    replug.add_argument("--out-dir", default="backups")
    replug.add_argument("--keep-going", action="store_true")
    replug.add_argument("--verbose", action="store_true")
    replug.set_defaults(func=run_sensor_replug)

    bus = sub.add_parser(
        "bus-replug",
        help="record I2C bus disconnect/reconnect for five sensors")
    bus.add_argument("--port", required=True, help="serial port, e.g. COM5")
    bus.add_argument("--baud", type=int, default=115200)
    bus.add_argument("--cycles", type=int, default=2)
    bus.add_argument("--disconnect-seconds", type=float, default=190.0,
                     help="must exceed the 3-minute sensor sample interval")
    # 固件要连续 3 次采样失败才重建 I2C，180 s × 3 = 540 s，
    # 再加重建和重新初始化，恢复窗口必须覆盖最坏情况。
    bus.add_argument("--recovery-timeout", type=float, default=700.0,
                     help="covers 3 x 180 s failure streak + bus rebuild")
    bus.add_argument("--out-dir", default="backups")
    bus.add_argument("--keep-going", action="store_true")
    bus.add_argument("--verbose", action="store_true")
    bus.set_defaults(func=run_bus_replug)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    if args.command == "selftest":
        return run_selftest()
    if serial is None:
        print("pyserial is not installed; run: python -m pip install pyserial",
              file=sys.stderr)
        return 2
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
