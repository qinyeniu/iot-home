#!/usr/bin/env python3
"""Read-only public API latency and availability sampler."""

from __future__ import annotations

import argparse
import json
import statistics
import time
import urllib.request
from datetime import datetime, timezone
from pathlib import Path


DEFAULT_DEVICES = ("gw-001-zb-c49d", "gw-001-gw-001")


def fetch(url: str, timeout: float) -> dict:
    started = time.perf_counter()
    request = urllib.request.Request(url, headers={"Accept": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            status = response.status
            payload = json.loads(response.read().decode("utf-8"))
        return {
            "ok": 200 <= status < 300,
            "status": status,
            "latency_ms": round((time.perf_counter() - started) * 1000, 3),
            "payload": payload,
        }
    except Exception as error:
        return {
            "ok": False,
            "status": getattr(error, "code", None),
            "latency_ms": round((time.perf_counter() - started) * 1000, 3),
            "error": f"{type(error).__name__}: {error}",
        }


def sample(base_url: str, timeout: float, ids: tuple[str, ...], seq: int) -> dict:
    health = fetch(f"{base_url}/api/health", timeout)
    devices = fetch(f"{base_url}/api/devices", timeout)
    health_status = (health.get("payload") or {}).get("status")
    items = devices.get("payload") if isinstance(devices.get("payload"), list) else []
    by_id = {str(item.get("id")): item for item in items if isinstance(item, dict)}
    critical = {
        device_id: bool(by_id.get(device_id, {}).get("status") == "online")
        for device_id in ids
    }
    return {
        "timestamp": datetime.now(timezone.utc).isoformat(),
        "sequence": seq,
        "health_ok": bool(health.get("ok")) and health_status == "healthy",
        "devices_ok": bool(devices.get("ok")),
        "health_latency_ms": health.get("latency_ms"),
        "devices_latency_ms": devices.get("latency_ms"),
        "device_count": len(items),
        "critical_online": critical,
        "health_error": health.get("error"),
        "devices_error": devices.get("error"),
    }


def p95(values: list[float]) -> float | None:
    if not values:
        return None
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, round((len(ordered) - 1) * 0.95))]


def summarize(rows: list[dict], ids: tuple[str, ...], base_url: str) -> dict:
    count = len(rows)
    health_latency = [float(row["health_latency_ms"]) for row in rows]
    device_latency = [float(row["devices_latency_ms"]) for row in rows]
    health_rate = sum(bool(row["health_ok"]) for row in rows) / count if count else 0
    device_rate = sum(bool(row["devices_ok"]) for row in rows) / count if count else 0
    online_rate = {
        device_id: (
            sum(bool(row["critical_online"].get(device_id)) for row in rows) / count
            if count
            else 0
        )
        for device_id in ids
    }
    verdict = (
        "PASS"
        if count
        and health_rate >= 0.99
        and device_rate >= 0.95
        and all(rate >= 0.95 for rate in online_rate.values())
        else "FAIL"
    )
    return {
        "base_url": base_url,
        "sample_count": count,
        "started_at": rows[0]["timestamp"] if rows else None,
        "finished_at": datetime.now(timezone.utc).isoformat(),
        "health_success_rate": round(health_rate, 4),
        "devices_success_rate": round(device_rate, 4),
        "critical_online_rate": {
            key: round(value, 4) for key, value in online_rate.items()
        },
        "health_latency_ms": {
            "median": (
                round(statistics.median(health_latency), 3)
                if health_latency
                else None
            ),
            "p95": p95(health_latency),
            "max": max(health_latency) if health_latency else None,
        },
        "devices_latency_ms": {
            "median": (
                round(statistics.median(device_latency), 3)
                if device_latency
                else None
            ),
            "p95": p95(device_latency),
            "max": max(device_latency) if device_latency else None,
        },
        "verdict": verdict,
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base-url", default="http://8.163.110.27:8000")
    parser.add_argument("--duration-seconds", type=float, default=14400)
    parser.add_argument("--interval-seconds", type=float, default=300)
    parser.add_argument("--timeout-seconds", type=float, default=30)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--critical-device", action="append", default=[])
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.duration_seconds <= 0 or args.interval_seconds <= 0:
        raise SystemExit("duration and interval must be positive")
    if args.timeout_seconds <= 0:
        raise SystemExit("timeout must be positive")

    ids = tuple(args.critical_device or DEFAULT_DEVICES)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    rows = []
    deadline = time.monotonic() + args.duration_seconds
    samples_path = args.output_dir / "api-samples.jsonl"
    with samples_path.open("w", encoding="utf-8") as output:
        while True:
            row = sample(args.base_url, args.timeout_seconds, ids, len(rows) + 1)
            rows.append(row)
            output.write(json.dumps(row, ensure_ascii=False) + "\n")
            output.flush()
            print(
                f"{row['timestamp']} health={row['health_ok']} "
                f"devices={row['devices_ok']} latency_ms="
                f"{row['health_latency_ms']}/{row['devices_latency_ms']}",
                flush=True,
            )
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            time.sleep(min(args.interval_seconds, remaining))

    summary = summarize(rows, ids, args.base_url)
    (args.output_dir / "api-summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    return 0 if summary["verdict"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
