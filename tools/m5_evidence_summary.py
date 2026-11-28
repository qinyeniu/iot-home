"""M5 evidence aggregator.

汇总 M5 硬件验收证据：主机测试/覆盖率/cppcheck 门禁日志、5 次冷启动、
六个传感器各 2 次断线/重插。缺项、轮数不足、存在失败轮次或 panic 记录
时返回非 0，避免把"部分通过"当成 M5 签字证据。

对于共用同一根 I2C 总线的 aht21/bh1750/bmp280/ens160/mpu，允许用一份
`m5-bus-replug-*` 总线级证据覆盖五个传感器（被拔的是总线，五个同时离线），
但该证据不得覆盖独立 UART 的雷达。

`selftest` 完全使用临时目录中的合成证据，不需要硬件、串口或网络。

用法：

    python tools/m5_evidence_summary.py selftest
    python tools/m5_evidence_summary.py summarize --evidence-dir backups `
        --driver-check-log backups/m5-driver-checks.log

也可以显式指定证据文件，避免目录中存在多次重测时选错：

    python tools/m5_evidence_summary.py summarize `
        --cold-start backups/m5-cold-start-.../cold-start.json `
        --replug aht21=backups/m5-replug-aht21-.../replug-aht21.json
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import tempfile
from dataclasses import dataclass, field
from datetime import datetime
from pathlib import Path
from typing import Any, Optional

COLD_START_CYCLES = 5
REPLUG_CYCLES = 2

SENSOR_KEYS = ("aht21", "bh1750", "bmp280", "mpu", "ens160", "radar")
BUS_SENSOR_KEYS = ("aht21", "bh1750", "bmp280", "ens160", "mpu")
SENSOR_LABELS = {
    "aht21": "AHT20/AHT21",
    "bh1750": "BH1750",
    "bmp280": "BMP280",
    "mpu": "MPU6500/MPU6050",
    "ens160": "ENS160",
    "radar": "LD2410C",
}

COLD_START_DIR_RE = re.compile(r"^m5-cold-start-(?P<stamp>\d{8}-\d{6})$")
BUS_REPLUG_DIR_RE = re.compile(r"^m5-bus-replug-(?P<stamp>\d{8}-\d{6})$")
REPLUG_DIR_RE = re.compile(
    r"^m5-replug-(?P<sensor>[a-z0-9_]+)-(?P<stamp>\d{8}-\d{6})$")

DRIVER_PASS_TOKEN = "ALL DRIVER CHECKS PASSED"


@dataclass
class Finding:
    level: str
    code: str
    message: str

    def to_dict(self) -> dict:
        return {"level": self.level, "code": self.code,
                "message": self.message}


@dataclass
class RunEvidence:
    kind: str
    path: str
    cycles_requested: Optional[int]
    total: int
    passed: int
    sensor: Optional[str] = None
    baseline_read_ok: Optional[int] = None
    coverage: str = "sensor"
    superseded: list[str] = field(default_factory=list)

    def to_dict(self) -> dict:
        return {
            "kind": self.kind,
            "path": self.path,
            "sensor": self.sensor,
            "cycles_requested": self.cycles_requested,
            "total": self.total,
            "passed": self.passed,
            "baseline_read_ok": self.baseline_read_ok,
            "coverage": self.coverage,
            "superseded": self.superseded,
        }


def _as_int(value: Any) -> Optional[int]:
    if isinstance(value, bool) or not isinstance(value, int):
        return None
    return value


def _check_cycles(results: Any, expected: int, label: str,
                  findings: list[Finding]) -> tuple[int, int]:
    if not isinstance(results, list) or not results:
        findings.append(Finding(
            "ERROR", "cycles_missing", f"{label}：缺少 results 或为空"))
        return 0, 0

    numbers: list[int] = []
    passed = 0
    failed: list[str] = []
    malformed = 0

    for item in results:
        if not isinstance(item, dict):
            malformed += 1
            continue
        cycle = _as_int(item.get("cycle"))
        status = item.get("status")
        if cycle is None or cycle < 1 or not isinstance(status, str):
            malformed += 1
            continue
        numbers.append(cycle)
        if status == "PASS":
            passed += 1
        else:
            failed.append(f"第{cycle}轮={status}")
        panic = item.get("panic")
        if isinstance(panic, list) and panic:
            findings.append(Finding(
                "ERROR", "panic_recorded",
                f"{label} 第{cycle}轮记录了 panic/复位标记："
                f"{str(panic[0])[:120]}"))

    if malformed:
        findings.append(Finding(
            "ERROR", "cycle_malformed",
            f"{label} 有 {malformed} 条记录缺少合法 cycle/status"))

    duplicates = sorted({n for n in numbers if numbers.count(n) > 1})
    if duplicates:
        findings.append(Finding(
            "ERROR", "cycle_duplicate",
            f"{label} 轮次重复：{duplicates[:10]}"))

    if numbers and sorted(numbers) != list(range(1, len(numbers) + 1)):
        findings.append(Finding(
            "ERROR", "cycle_gap",
            f"{label} 轮次不连续（应为 1..{len(numbers)}）："
            f"{sorted(numbers)[:10]}"))

    if len(numbers) != expected:
        findings.append(Finding(
            "ERROR", "cycle_count",
            f"{label} 仅 {len(numbers)}/{expected} 轮，证据不足"))

    if failed:
        findings.append(Finding(
            "ERROR", "cycle_failed",
            f"{label} 失败轮次：{'; '.join(failed[:8])}"
            + ("..." if len(failed) > 8 else "")))

    return len(numbers), passed


def _check_cold_start_detail(results: list, label: str,
                             findings: list[Finding]) -> None:
    for item in results:
        if not isinstance(item, dict) or item.get("status") != "PASS":
            continue
        cycle = item.get("cycle")
        if item.get("boot_seen") is not True:
            findings.append(Finding(
                "ERROR", "cold_boot_missing",
                f"{label} 第{cycle}轮标记 PASS 但未记录启动标记"))
        if item.get("ready_seen") is not True:
            findings.append(Finding(
                "ERROR", "cold_ready_missing",
                f"{label} 第{cycle}轮标记 PASS 但未记录传感器就绪"))


def _load_payload(path: Path, findings: list[Finding]) -> Optional[dict]:
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as exc:
        findings.append(Finding(
            "ERROR", "evidence_unreadable", f"{path} 无法读取：{exc}"))
        return None
    try:
        payload = json.loads(text)
    except json.JSONDecodeError as exc:
        findings.append(Finding(
            "ERROR", "evidence_invalid_json", f"{path} 不是合法 JSON：{exc}"))
        return None
    if not isinstance(payload, dict):
        findings.append(Finding(
            "ERROR", "evidence_invalid_json", f"{path} 顶层不是对象"))
        return None
    return payload


def load_cold_start(path: Path, expected: int,
                    findings: list[Finding]) -> Optional[RunEvidence]:
    payload = _load_payload(path, findings)
    if payload is None:
        return None
    label = "冷启动"
    total, passed = _check_cycles(payload.get("results"), expected, label,
                                  findings)
    results = payload.get("results")
    if isinstance(results, list):
        _check_cold_start_detail(results, label, findings)
    return RunEvidence(
        kind="cold-start",
        path=str(path),
        cycles_requested=_as_int(payload.get("cycles_requested")),
        total=total,
        passed=passed,
    )


def load_replug(path: Path, sensor: str, expected: int,
                findings: list[Finding]) -> Optional[RunEvidence]:
    payload = _load_payload(path, findings)
    if payload is None:
        return None
    label = f"{SENSOR_LABELS[sensor]} 重插"
    recorded = payload.get("sensor")
    if recorded != sensor:
        findings.append(Finding(
            "ERROR", "replug_sensor_mismatch",
            f"{path} 记录 sensor={recorded!r}，期望 {sensor!r}"))
    total, passed = _check_cycles(payload.get("results"), expected, label,
                                  findings)
    return RunEvidence(
        kind="sensor-replug",
        path=str(path),
        sensor=sensor,
        cycles_requested=_as_int(payload.get("cycles_requested")),
        total=total,
        passed=passed,
        baseline_read_ok=_as_int(payload.get("baseline_read_ok")),
    )


def load_bus_replug(path: Path, expected: int,
                    findings: list[Finding]) -> Optional[RunEvidence]:
    """校验 I2C 总线级断线/重插证据。

    总线级证据必须满足：轮数足够、每轮 PASS、每轮 recovered 覆盖五个 I2C
    传感器、且至少一轮真正观察到离线。雷达走独立 UART，不在覆盖范围内。
    """
    payload = _load_payload(path, findings)
    if payload is None:
        return None
    label = "I2C 总线重插"
    requested = _as_int(payload.get("cycles_requested"))
    if requested != expected:
        findings.append(Finding(
            "ERROR", "bus_replug_cycles_requested",
            f"{path} 记录 cycles_requested={requested!r}，期望 {expected}"))
    total, passed = _check_cycles(payload.get("results"), expected, label,
                                  findings)

    results = payload.get("results")
    offline_any = False
    if isinstance(results, list):
        for item in results:
            if not isinstance(item, dict) or item.get("status") != "PASS":
                continue
            cycle = item.get("cycle")
            recovered = item.get("recovered")
            recovered_set = (set(recovered)
                             if isinstance(recovered, list) else set())
            missing = [key for key in BUS_SENSOR_KEYS
                       if key not in recovered_set]
            if missing:
                findings.append(Finding(
                    "ERROR", "bus_replug_recovered_missing",
                    f"{label} 第{cycle}轮恢复记录缺少：{', '.join(missing)}"))
            offline = item.get("offline_seen")
            if isinstance(offline, list) and offline:
                offline_any = True

    if total and not offline_any:
        findings.append(Finding(
            "ERROR", "bus_replug_offline_missing",
            f"{label} 从未观察到传感器离线，无法证明总线确实断开过"))

    return RunEvidence(
        kind="bus-replug",
        path=str(path),
        cycles_requested=requested,
        total=total,
        passed=passed,
        coverage="bus-level",
    )


def load_driver_log(path: Optional[Path],
                    findings: list[Finding]) -> Optional[dict]:
    if path is None:
        findings.append(Finding(
            "ERROR", "driver_checks_missing",
            "缺少 run_driver_checks.ps1 的完整日志"))
        return None
    if not path.is_file():
        findings.append(Finding(
            "ERROR", "driver_checks_missing", f"门禁日志不存在：{path}"))
        return None
    text = path.read_text(encoding="utf-8", errors="replace")
    failed = [line.strip() for line in text.splitlines()
              if line.strip().startswith("FAILED:")]
    passed = DRIVER_PASS_TOKEN in text
    if failed:
        findings.append(Finding(
            "ERROR", "driver_checks_failed",
            "门禁日志包含失败项：" + "; ".join(failed[:5])))
    elif not passed:
        findings.append(Finding(
            "ERROR", "driver_checks_incomplete",
            f"门禁日志未出现 {DRIVER_PASS_TOKEN}"))
    return {
        "path": str(path),
        "passed": passed and not failed,
        "failed_lines": failed[:10],
    }


def summarize_from_paths(
    cold_start: Optional[Path],
    replug: dict[str, Path],
    driver_log: Optional[Path],
    bus_replug: Optional[Path] = None,
    *,
    cold_cycles: int = COLD_START_CYCLES,
    replug_cycles: int = REPLUG_CYCLES,
    superseded: Optional[dict[str, list[str]]] = None,
    fail_on_superseded: bool = False,
) -> tuple[dict, int]:
    findings: list[Finding] = []
    superseded = superseded or {}

    cold_record: Optional[RunEvidence] = None
    if cold_start is None:
        findings.append(Finding(
            "ERROR", "cold_start_missing", "缺少冷启动证据"))
    else:
        cold_record = load_cold_start(cold_start, cold_cycles, findings)
        if cold_record is not None:
            cold_record.superseded = list(superseded.get("cold_start", []))

    bus_record: Optional[RunEvidence] = None
    if bus_replug is not None:
        bus_record = load_bus_replug(bus_replug, replug_cycles, findings)

    replug_records: dict[str, RunEvidence] = {}
    for sensor in SENSOR_KEYS:
        path = replug.get(sensor)
        if path is None:
            if sensor in BUS_SENSOR_KEYS and bus_record is not None:
                replug_records[sensor] = RunEvidence(
                    kind=bus_record.kind,
                    path=bus_record.path,
                    cycles_requested=bus_record.cycles_requested,
                    total=bus_record.total,
                    passed=bus_record.passed,
                    sensor=sensor,
                    baseline_read_ok=bus_record.baseline_read_ok,
                    coverage="bus-level",
                    superseded=list(superseded.get(sensor, [])),
                )
            else:
                findings.append(Finding(
                    "ERROR", "replug_missing",
                    f"缺少 {SENSOR_LABELS[sensor]}（{sensor}）重插证据"))
            continue
        record = load_replug(path, sensor, replug_cycles, findings)
        if record is not None:
            record.superseded = list(superseded.get(sensor, []))
            replug_records[sensor] = record

    driver_record = load_driver_log(driver_log, findings)

    if fail_on_superseded:
        for key, paths in superseded.items():
            if not paths:
                continue
            name = SENSOR_LABELS.get(key, "冷启动")
            findings.append(Finding(
                "ERROR", "superseded_evidence",
                f"{name} 存在 {len(paths)} 份被忽略的旧证据，请显式指定："
                + "; ".join(paths[:3])))

    errors = sum(1 for finding in findings if finding.level == "ERROR")
    warnings = sum(1 for finding in findings if finding.level == "WARN")
    ready = (errors == 0
             and cold_record is not None
             and len(replug_records) == len(SENSOR_KEYS)
             and driver_record is not None
             and driver_record["passed"])

    payload = {
        "generated_at": datetime.now().isoformat(timespec="seconds"),
        "ready_for_signoff": ready,
        "requirements": {
            "cold_start_cycles": cold_cycles,
            "replug_cycles": replug_cycles,
            "sensors": list(SENSOR_KEYS),
            "driver_checks": DRIVER_PASS_TOKEN,
        },
        "cold_start": cold_record.to_dict() if cold_record else None,
        "bus_replug": bus_record.to_dict() if bus_record else None,
        "replug": {key: record.to_dict()
                   for key, record in replug_records.items()},
        "driver_checks": driver_record,
        "summary": {"errors": errors, "warnings": warnings},
        "findings": [finding.to_dict() for finding in findings],
    }
    return payload, 0 if ready else 1


def _candidate_key(path: Path, stamp: str) -> tuple[str, float]:
    try:
        mtime = path.stat().st_mtime
    except OSError:
        mtime = 0.0
    return stamp, mtime


def _is_full_cold_start(path: Path) -> bool:
    """判断冷启动证据是否达到要求轮数且全部 PASS（用于优先选取）。"""
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return False
    if not isinstance(payload, dict):
        return False
    results = payload.get("results")
    if not isinstance(results, list) or len(results) < COLD_START_CYCLES:
        return False
    return all(isinstance(item, dict) and item.get("status") == "PASS"
               for item in results)


def scan_evidence(root: Path) -> tuple[
        Optional[Path], dict[str, Path], Optional[Path],
        dict[str, list[str]], list[str]]:
    """按目录时间戳选取每类证据；冷启动优先选取满 5 轮全 PASS 的一份。"""
    cold_candidates: list[tuple[tuple[str, float], Path]] = []
    replug_candidates: dict[str, list[tuple[tuple[str, float], Path]]] = {
        key: [] for key in SENSOR_KEYS}
    bus_candidates: list[tuple[tuple[str, float], Path]] = []
    unrecognized: list[str] = []

    if not root.is_dir():
        return None, {}, None, {}, []

    for child in sorted(root.glob("m5-cold-start-*")):
        if not child.is_dir():
            continue
        payload = child / "cold-start.json"
        if not payload.is_file():
            unrecognized.append(f"{child}（缺少 cold-start.json）")
            continue
        match = COLD_START_DIR_RE.match(child.name)
        stamp = match.group("stamp") if match else ""
        cold_candidates.append((_candidate_key(payload, stamp), payload))

    for child in sorted(root.glob("m5-replug-*")):
        if not child.is_dir():
            continue
        match = REPLUG_DIR_RE.match(child.name)
        if not match:
            unrecognized.append(f"{child}（目录名不符合 m5-replug-<sensor>-<时间>）")
            continue
        sensor = match.group("sensor")
        if sensor not in replug_candidates:
            unrecognized.append(f"{child}（未知传感器 {sensor}）")
            continue
        payload = child / f"replug-{sensor}.json"
        if not payload.is_file():
            matches = sorted(child.glob("replug-*.json"))
            if not matches:
                unrecognized.append(f"{child}（缺少 replug-{sensor}.json）")
                continue
            payload = matches[-1]
        replug_candidates[sensor].append(
            (_candidate_key(payload, match.group("stamp")), payload))

    for child in sorted(root.glob("m5-bus-replug-*")):
        if not child.is_dir():
            continue
        match = BUS_REPLUG_DIR_RE.match(child.name)
        if not match:
            unrecognized.append(
                f"{child}（目录名不符合 m5-bus-replug-<时间>）")
            continue
        payload = child / "bus-replug.json"
        if not payload.is_file():
            unrecognized.append(f"{child}（缺少 bus-replug.json）")
            continue
        bus_candidates.append(
            (_candidate_key(payload, match.group("stamp")), payload))

    superseded: dict[str, list[str]] = {}
    cold_start: Optional[Path] = None
    if cold_candidates:
        cold_candidates.sort(key=lambda item: item[0])
        qualified = [item for item in cold_candidates
                     if _is_full_cold_start(item[1])]
        chosen = (qualified or cold_candidates)[-1]
        cold_start = chosen[1]
        superseded["cold_start"] = [str(item[1])
                                    for item in cold_candidates
                                    if item[1] != cold_start]

    replug: dict[str, Path] = {}
    for sensor, candidates in replug_candidates.items():
        if not candidates:
            continue
        candidates.sort(key=lambda item: item[0])
        replug[sensor] = candidates[-1][1]
        if len(candidates) > 1:
            superseded[sensor] = [str(item[1]) for item in candidates[:-1]]

    bus_replug: Optional[Path] = None
    if bus_candidates:
        bus_candidates.sort(key=lambda item: item[0])
        bus_replug = bus_candidates[-1][1]
        superseded["bus_replug"] = [str(item[1])
                                    for item in bus_candidates[:-1]]

    return cold_start, replug, bus_replug, superseded, unrecognized


def _parse_replug_args(entries: list[str],
                       findings: list[Finding]) -> dict[str, Path]:
    paths: dict[str, Path] = {}
    for entry in entries:
        if "=" not in entry:
            findings.append(Finding(
                "ERROR", "replug_argument",
                f"--replug 需要 sensor=path 形式：{entry}"))
            continue
        sensor, raw_path = entry.split("=", 1)
        sensor = sensor.strip()
        if sensor not in SENSOR_KEYS:
            findings.append(Finding(
                "ERROR", "replug_argument",
                f"未知传感器 {sensor!r}，可选：{', '.join(SENSOR_KEYS)}"))
            continue
        if sensor in paths:
            findings.append(Finding(
                "ERROR", "replug_duplicate_argument",
                f"传感器 {sensor} 重复指定"))
            continue
        paths[sensor] = Path(raw_path.strip())
    return paths


def render_markdown(payload: dict) -> str:
    lines = [
        "# M5 证据汇总",
        "",
        f"生成时间：{payload['generated_at']}",
        "",
        "## 结论",
        "",
        ("**证据完整，可以进入签字评审**"
         if payload["ready_for_signoff"]
         else "**未就绪，存在阻断项**"),
        "",
        "## 门禁",
        "",
    ]
    driver = payload.get("driver_checks")
    if driver is None:
        lines.append("- 门禁日志：缺失")
    else:
        lines.append(f"- 门禁日志：{'PASS' if driver['passed'] else 'FAIL'} "
                     f"({driver['path']})")

    lines.extend(["", "## 冷启动", "",
                  "| 要求 | 实际 | PASS | 证据 |",
                  "|---:|---:|---:|---|"])
    cold = payload.get("cold_start")
    if cold is None:
        lines.append(
            f"| {payload['requirements']['cold_start_cycles']} | - | - | 缺失 |")
    else:
        lines.append(
            f"| {payload['requirements']['cold_start_cycles']} | "
            f"{cold['total']} | {cold['passed']} | {cold['path']} |")

    lines.extend(["", "## 传感器断线/重插", "",
                  "| 传感器 | 要求 | 实际 | PASS | 覆盖 | 证据 |",
                  "|---|---:|---:|---:|---|---|"])
    for sensor in SENSOR_KEYS:
        label = SENSOR_LABELS[sensor]
        record = payload["replug"].get(sensor)
        if record is None:
            lines.append(
                f"| {label} | {payload['requirements']['replug_cycles']} | "
                f"- | - | - | 缺失 |")
        else:
            coverage = ("总线级" if record.get("coverage") == "bus-level"
                        else "单传感器")
            lines.append(
                f"| {label} | {payload['requirements']['replug_cycles']} | "
                f"{record['total']} | {record['passed']} | {coverage} | "
                f"{record['path']} |")

    bus = payload.get("bus_replug")
    if bus is not None:
        lines.extend(["", "## I2C 总线级证据", "",
                      f"- 轮数：{bus['total']}/{bus['cycles_requested']}，"
                      f"PASS {bus['passed']}",
                      f"- 路径：{bus['path']}"])

    lines.extend(["", "## 阻断项", ""])
    if not payload["findings"]:
        lines.append("无。")
    else:
        lines.extend(["| 级别 | 代码 | 说明 |", "|---|---|---|"])
        for finding in payload["findings"]:
            message = finding["message"].replace("|", "/")
            lines.append(
                f"| {finding['level']} | {finding['code']} | {message} |")

    return "\n".join(lines) + "\n"


def write_reports(payload: dict, out_dir: Path) -> tuple[Path, Path]:
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    directory = out_dir / f"m5-evidence-summary-{stamp}"
    directory.mkdir(parents=True, exist_ok=True)
    json_path = directory / "summary.json"
    md_path = directory / "summary.md"
    json_path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8")
    md_path.write_text(render_markdown(payload), encoding="utf-8")
    return json_path, md_path


def run_summarize(args: argparse.Namespace) -> int:
    findings: list[Finding] = []
    root = Path(args.evidence_dir)
    explicit_selection = bool(
        args.cold_start or args.replug or args.bus_replug)
    if not root.is_dir() and not explicit_selection:
        findings.append(Finding(
            "ERROR", "evidence_dir_missing",
            f"证据目录不存在：{root}"))
    (scanned_cold, scanned_replug, scanned_bus,
     superseded, unrecognized) = scan_evidence(root)
    for item in unrecognized:
        findings.append(Finding(
            "WARN", "unrecognized_evidence", f"已忽略：{item}"))

    if args.cold_start:
        cold_start: Optional[Path] = Path(args.cold_start)
    else:
        cold_start = scanned_cold

    if args.replug:
        replug = _parse_replug_args(args.replug, findings)
    else:
        replug = scanned_replug

    if args.bus_replug:
        bus_replug: Optional[Path] = Path(args.bus_replug)
    else:
        bus_replug = scanned_bus

    driver_log = Path(args.driver_check_log) if args.driver_check_log else None

    payload, code = summarize_from_paths(
        cold_start,
        replug,
        driver_log,
        bus_replug,
        cold_cycles=args.cold_cycles,
        replug_cycles=args.replug_cycles,
        superseded={} if explicit_selection else superseded,
        fail_on_superseded=args.fail_on_superseded,
    )
    payload["findings"] = [finding.to_dict() for finding
                           in findings] + payload["findings"]
    payload["summary"]["warnings"] += sum(
        1 for finding in findings if finding.level == "WARN")

    json_path, md_path = write_reports(payload, Path(args.out_dir))

    verdict = "就绪" if payload["ready_for_signoff"] else "未就绪"
    print(f"M5 证据汇总：{verdict}"
          f"（阻断 {payload['summary']['errors']} 项，"
          f"警告 {payload['summary']['warnings']} 项）")
    print(f"JSON：{json_path}")
    print(f"Markdown：{md_path}")
    for finding in payload["findings"]:
        if finding["level"] == "ERROR":
            print(f"- [{finding['code']}] {finding['message']}")
    return code


def _write_synthetic_set(
    root: Path,
    *,
    cold_cycles: int = COLD_START_CYCLES,
    replug_cycles: int = REPLUG_CYCLES,
    cold_fail_cycle: Optional[int] = None,
    cold_panic_cycle: Optional[int] = None,
    cold_boot_missing: bool = False,
    duplicate_cold_cycle: bool = False,
    replug_fail_sensor: Optional[str] = None,
    skip_sensor: Optional[str] = None,
    skip_sensors: tuple[str, ...] = (),
    replug_sensor_field: Optional[str] = None,
    driver_log: bool = True,
) -> dict:
    root.mkdir(parents=True, exist_ok=True)

    cold_dir = root / "m5-cold-start-20260101-000000"
    cold_dir.mkdir()
    cold_results: list[dict] = []
    for cycle in range(1, cold_cycles + 1):
        cold_results.append({
            "cycle": cycle,
            "status": "FAIL" if cycle == cold_fail_cycle else "PASS",
            "detail": "synthetic",
            "duration_s": 1.0,
            "boot_seen": not (cold_boot_missing and cycle == 1),
            "ready_seen": True,
            "panic": (["synthetic panic"] if cycle == cold_panic_cycle
                      else []),
            "evidence": [],
        })
    if duplicate_cold_cycle and len(cold_results) >= 2:
        cold_results[-1] = dict(cold_results[-2])
    cold_path = cold_dir / "cold-start.json"
    cold_path.write_text(json.dumps({
        "port": "COM_TEST",
        "cycles_requested": cold_cycles,
        "results": cold_results,
    }), encoding="utf-8")

    replug_paths: dict[str, Path] = {}
    for sensor in SENSOR_KEYS:
        if sensor == skip_sensor or sensor in skip_sensors:
            continue
        sensor_dir = root / f"m5-replug-{sensor}-20260101-000000"
        sensor_dir.mkdir()
        results: list[dict] = []
        for cycle in range(1, replug_cycles + 1):
            failed = (sensor == replug_fail_sensor
                      and cycle == replug_cycles)
            results.append({
                "cycle": cycle,
                "status": "FAIL" if failed else "PASS",
                "detail": "synthetic",
                "duration_s": 1.0,
                "boot_seen": False,
                "ready_seen": not failed,
                "panic": [],
                "evidence": [],
            })
        path = sensor_dir / f"replug-{sensor}.json"
        path.write_text(json.dumps({
            "port": "COM_TEST",
            "sensor": (replug_sensor_field
                       if replug_sensor_field is not None else sensor),
            "cycles_requested": replug_cycles,
            "baseline_read_ok": 10,
            "results": results,
        }), encoding="utf-8")
        replug_paths[sensor] = path

    log_path = None
    if driver_log:
        log_path = root / "driver-checks.log"
        log_path.write_text("=== build ===\n" + DRIVER_PASS_TOKEN + "\n",
                            encoding="utf-8")

    return {
        "root": root,
        "cold": cold_path,
        "replug": replug_paths,
        "driver": log_path,
    }


def _write_synthetic_bus_replug(
    root: Path,
    *,
    cycles: int = REPLUG_CYCLES,
    offline_missing: bool = False,
    recovered_missing: Optional[str] = None,
) -> Path:
    root.mkdir(parents=True, exist_ok=True)
    directory = root / "m5-bus-replug-20260101-000000"
    directory.mkdir()
    results: list[dict] = []
    for cycle in range(1, cycles + 1):
        recovered = [key for key in BUS_SENSOR_KEYS
                     if key != recovered_missing]
        results.append({
            "cycle": cycle,
            "status": "PASS",
            "detail": "synthetic",
            "duration_s": 1.0,
            "boot_seen": False,
            "ready_seen": True,
            "panic": [],
            "evidence": [],
            "recovered": recovered,
            "offline_seen": ([] if offline_missing
                             else list(BUS_SENSOR_KEYS)),
        })
    path = directory / "bus-replug.json"
    path.write_text(json.dumps({
        "port": "COM_TEST",
        "bus": "I2C synthetic",
        "cycles_requested": cycles,
        "baseline_read_ok": {key: 1 for key in BUS_SENSOR_KEYS},
        "results": results,
    }), encoding="utf-8")
    return path


def run_selftest() -> int:
    checks = 0

    def check(condition: bool, label: str) -> None:
        nonlocal checks
        if not condition:
            raise SystemExit(f"SELFTEST FAILED: {label}")
        checks += 1

    def summarize(case: dict, **kwargs) -> tuple[dict, int]:
        superseded = kwargs.pop("superseded", None)
        bus = kwargs.pop("bus_replug", None)
        return summarize_from_paths(
            case["cold"], case["replug"], case["driver"], bus,
            superseded=superseded, **kwargs)

    def codes(payload: dict) -> set[str]:
        return {finding["code"] for finding in payload["findings"]}

    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)

        good = _write_synthetic_set(base / "good")
        payload, code = summarize(good)
        check(code == 0, "完整证据应通过")
        check(payload["ready_for_signoff"] is True, "complete ready")
        check(payload["summary"]["errors"] == 0, "complete no errors")
        check(payload["cold_start"]["total"] == COLD_START_CYCLES,
              "cold total matches requirement")
        check(len(payload["replug"]) == 6, "six replug sensors")
        markdown = render_markdown(payload)
        check("可以进入签字评审" in markdown, "markdown verdict")
        check("AHT20/AHT21" in markdown, "markdown sensor label")

        missing = _write_synthetic_set(base / "missing", skip_sensor="ens160")
        payload, code = summarize(missing)
        check(code == 1, "缺少传感器应失败")
        check("replug_missing" in codes(payload), "missing sensor code")
        check(payload["ready_for_signoff"] is False, "missing not ready")

        short = _write_synthetic_set(
            base / "short", cold_cycles=COLD_START_CYCLES - 1)
        payload, code = summarize(short)
        check(code == 1, "冷启动少一轮应失败")
        check("cycle_count" in codes(payload), "short cold count")

        short_replug = _write_synthetic_set(
            base / "short-replug", replug_cycles=REPLUG_CYCLES - 1)
        payload, code = summarize(short_replug)
        check(code == 1, "重插少一轮应失败")
        check("cycle_count" in codes(payload), "short replug count")

        failed = _write_synthetic_set(
            base / "failed", cold_fail_cycle=3)
        payload, code = summarize(failed)
        check(code == 1, "失败轮次应失败")
        check("cycle_failed" in codes(payload), "failed cycle code")

        panicked = _write_synthetic_set(
            base / "panic", cold_panic_cycle=3)
        payload, code = summarize(panicked)
        check(code == 1, "panic 记录应失败")
        check("panic_recorded" in codes(payload), "panic code")

        duplicate = _write_synthetic_set(
            base / "duplicate", duplicate_cold_cycle=True)
        payload, code = summarize(duplicate)
        check(code == 1, "重复轮次应失败")
        check("cycle_duplicate" in codes(payload), "duplicate cycle code")

        no_boot = _write_synthetic_set(
            base / "no-boot", cold_boot_missing=True)
        payload, code = summarize(no_boot)
        check(code == 1, "PASS 但缺少启动标记应失败")
        check("cold_boot_missing" in codes(payload), "cold boot code")

        mismatched = _write_synthetic_set(
            base / "mismatch", replug_sensor_field="bmp280")
        payload, code = summarize(mismatched)
        check(code == 1, "传感器字段不匹配应失败")
        check("replug_sensor_mismatch" in codes(payload),
              "sensor mismatch code")

        no_driver = _write_synthetic_set(base / "no-driver", driver_log=False)
        payload, code = summarize(no_driver)
        check(code == 1, "缺少门禁日志应失败")
        check("driver_checks_missing" in codes(payload), "driver missing code")

        bad_driver = _write_synthetic_set(base / "bad-driver")
        bad_driver["driver"].write_text(
            "=== node A ===\nFAILED: node_a_build (exit=1)\n",
            encoding="utf-8")
        payload, code = summarize(bad_driver)
        check(code == 1, "门禁日志有 FAILED 应失败")
        check("driver_checks_failed" in codes(payload), "driver failed code")

        incomplete_driver = _write_synthetic_set(base / "incomplete-driver")
        incomplete_driver["driver"].write_text(
            "=== node A ===\nrunning tests...\n", encoding="utf-8")
        payload, code = summarize(incomplete_driver)
        check(code == 1, "门禁日志未完成应失败")
        check("driver_checks_incomplete" in codes(payload),
              "driver incomplete code")

        superseded = _write_synthetic_set(base / "superseded")
        payload, code = summarize(
            superseded,
            superseded={"aht21": ["backups/m5-replug-aht21-old.json"]})
        check(code == 0, "superseded 默认只告警")
        check(payload["replug"]["aht21"]["superseded"],
              "superseded recorded")
        payload, code = summarize(
            superseded,
            superseded={"aht21": ["backups/m5-replug-aht21-old.json"]},
            fail_on_superseded=True)
        check(code == 1, "strict superseded 应失败")
        check("superseded_evidence" in codes(payload), "superseded code")

        scan_root = base / "scan"
        older = _write_synthetic_set(
            scan_root, driver_log=True,
            replug_fail_sensor="aht21")
        older_cold = older["cold"]
        older_dir = older_cold.parent
        older_dir.rename(scan_root / "m5-cold-start-20251231-000000")
        for sensor in SENSOR_KEYS:
            path = older["replug"][sensor]
            path.parent.rename(
                scan_root / f"m5-replug-{sensor}-20251231-000000")
        newer = _write_synthetic_set(scan_root)
        scan_bus = _write_synthetic_bus_replug(scan_root)
        (scanned_cold, scanned_replug, scanned_bus,
         scanned_superseded, unrecognized) = scan_evidence(scan_root)
        check(scanned_cold == newer["cold"], "scan picks newest cold start")
        check(all(scanned_replug[key] == newer["replug"][key]
                  for key in SENSOR_KEYS), "scan picks newest replug")
        check(scanned_bus == scan_bus, "scan picks bus replug")
        check(len(scanned_superseded.get("aht21", [])) == 1,
              "scan records superseded")
        check(unrecognized == [], "scan no unrecognized")

        prefer_root = base / "prefer"
        full = _write_synthetic_set(prefer_root)
        full["cold"].parent.rename(
            prefer_root / "m5-cold-start-20251231-000000")
        partial = _write_synthetic_set(base / "prefer-partial",
                                       cold_cycles=1)
        partial["cold"].parent.rename(
            prefer_root / "m5-cold-start-20260101-000000")
        pref_cold, _, _, pref_superseded, _ = scan_evidence(prefer_root)
        check(pref_cold is not None and _is_full_cold_start(pref_cold),
              "scan prefers full 5-cycle cold start over newer 1-cycle")
        check(pref_superseded.get("cold_start") == [
            str(prefer_root / "m5-cold-start-20260101-000000"
                / "cold-start.json")],
            "scan records partial cold start as superseded")

        bus_case = _write_synthetic_set(
            base / "bus", skip_sensors=BUS_SENSOR_KEYS)
        bus_path = _write_synthetic_bus_replug(base / "bus")
        payload, code = summarize(bus_case, bus_replug=bus_path)
        check(code == 0, "bus-level evidence covers five I2C sensors")
        check(len(payload["replug"]) == 6, "bus-level keeps six sensors")
        check(all(payload["replug"][key]["coverage"] == "bus-level"
                  for key in BUS_SENSOR_KEYS), "bus coverage flagged")
        check(payload["replug"]["radar"]["coverage"] == "sensor",
              "bus-level does not cover radar")
        check(payload["bus_replug"]["passed"] == REPLUG_CYCLES,
              "bus evidence recorded")
        markdown = render_markdown(payload)
        check("总线级" in markdown, "markdown bus coverage")

        bus_no_radar = _write_synthetic_set(
            base / "bus-no-radar",
            skip_sensors=BUS_SENSOR_KEYS + ("radar",))
        payload, code = summarize(
            bus_no_radar, bus_replug=bus_path)
        check(code == 1, "bus-level cannot replace radar")
        check("replug_missing" in codes(payload), "radar still required")
        check("radar" not in payload["replug"], "radar not bus-covered")

        bus_offline = _write_synthetic_set(
            base / "bus-offline", skip_sensors=BUS_SENSOR_KEYS)
        no_offline = _write_synthetic_bus_replug(
            base / "bus-offline", offline_missing=True)
        payload, code = summarize(
            bus_offline, bus_replug=no_offline)
        check(code == 1, "bus evidence without offline should fail")
        check("bus_replug_offline_missing" in codes(payload),
              "bus offline code")

        bus_gap = _write_synthetic_set(
            base / "bus-gap", skip_sensors=BUS_SENSOR_KEYS)
        gap_path = _write_synthetic_bus_replug(
            base / "bus-gap", recovered_missing="ens160")
        payload, code = summarize(bus_gap, bus_replug=gap_path)
        check(code == 1, "bus evidence missing recovered sensor should fail")
        check("bus_replug_recovered_missing" in codes(payload),
              "bus recovered code")

        empty_root = base / "empty"
        empty_root.mkdir()
        empty_cold, empty_replug, empty_bus, _, _ = scan_evidence(empty_root)
        check(empty_cold is None and empty_replug == {} and empty_bus is None,
              "empty scan")

        payload, code = summarize_from_paths(
            None, {}, None,
            cold_cycles=COLD_START_CYCLES, replug_cycles=REPLUG_CYCLES)
        check(code == 1, "完全无证据应失败")
        check(payload["summary"]["errors"] >= 6, "empty evidence errors")

        broken = base / "broken" / "cold-start.json"
        broken.parent.mkdir()
        broken.write_text("{not json", encoding="utf-8")
        payload, code = summarize_from_paths(
            broken, {}, None,
            cold_cycles=COLD_START_CYCLES, replug_cycles=REPLUG_CYCLES)
        check("evidence_invalid_json" in codes(payload), "invalid json code")

        out = base / "out"
        payload, _ = summarize(good)
        json_path, md_path = write_reports(payload, out)
        check(json_path.is_file() and md_path.is_file(), "reports written")
        reloaded = json.loads(json_path.read_text(encoding="utf-8"))
        check(reloaded["ready_for_signoff"] is True, "report json ready")

    print(f"SELFTEST PASSED ({checks} checks)")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="M5 evidence aggregator（冷启动/重插/门禁日志）")
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("selftest", help="用合成证据自检，不需要硬件")

    summarize = sub.add_parser("summarize", help="汇总并校验 M5 证据")
    summarize.add_argument("--evidence-dir", default="backups",
                           help="包含 m5-cold-start-*/m5-replug-* 的目录")
    summarize.add_argument("--cold-start", help="显式指定 cold-start.json")
    summarize.add_argument("--replug", action="append", default=[],
                           metavar="SENSOR=PATH",
                           help="显式指定某传感器重插 JSON，可重复")
    summarize.add_argument("--bus-replug",
                           help="显式指定 I2C 总线级重插 JSON（覆盖 5 个 "
                                "I2C 传感器，不覆盖雷达）")
    summarize.add_argument("--driver-check-log",
                           help="run_driver_checks.ps1 的完整输出日志")
    summarize.add_argument("--cold-cycles", type=int, default=COLD_START_CYCLES)
    summarize.add_argument("--replug-cycles", type=int, default=REPLUG_CYCLES)
    summarize.add_argument("--out-dir", default="backups")
    summarize.add_argument("--fail-on-superseded", action="store_true",
                           help="目录中存在同传感器多份证据时判为错误")
    summarize.set_defaults(func=run_summarize)
    return parser


def main(argv: Optional[list[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.command == "selftest":
        return run_selftest()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
