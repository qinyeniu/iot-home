import importlib.util
import sys
from pathlib import Path


MODULE_PATH = Path(__file__).resolve().parent / "api_stability_monitor.py"
spec = importlib.util.spec_from_file_location("api_stability_monitor", MODULE_PATH)
monitor = importlib.util.module_from_spec(spec)
sys.modules["api_stability_monitor"] = monitor
spec.loader.exec_module(monitor)


def row(sequence: int, health_ok: bool = True, devices_ok: bool = True,
        online: bool = True) -> dict:
    return {
        "timestamp": f"2026-11-14T00:00:{sequence:02d}+00:00",
        "sequence": sequence,
        "health_ok": health_ok,
        "devices_ok": devices_ok,
        "health_latency_ms": 100.0,
        "devices_latency_ms": 200.0,
        "device_count": 9 if devices_ok else 0,
        "critical_online": {
            "gw-001-zb-c49d": online and devices_ok,
            "gw-001-gw-001": online and devices_ok,
        },
        "health_error": None,
        "devices_error": None,
    }


def test_summary_passes_when_health_devices_and_critical_nodes_are_up():
    summary = monitor.summarize(
        [row(1), row(2)], monitor.DEFAULT_DEVICES, "http://example.test"
    )

    assert summary["verdict"] == "PASS"
    assert summary["health_success_rate"] == 1.0
    assert summary["devices_success_rate"] == 1.0
    assert summary["devices_latency_ms"]["p95"] == 200.0


def test_summary_fails_when_critical_device_is_offline():
    summary = monitor.summarize(
        [row(1), row(2, online=False)], monitor.DEFAULT_DEVICES, "http://example.test"
    )

    assert summary["verdict"] == "FAIL"
    assert summary["critical_online_rate"]["gw-001-zb-c49d"] == 0.5


def test_sample_keeps_status_and_latency_without_credentials(monkeypatch):
    responses = iter([
        {"ok": True, "status": 200, "latency_ms": 90.0, "payload": {"status": "healthy"}},
        {
            "ok": True,
            "status": 200,
            "latency_ms": 180.0,
            "payload": [{"id": "gw-001-zb-c49d", "status": "online"}],
        },
    ])
    monkeypatch.setattr(monitor, "fetch", lambda *_args: next(responses))

    result = monitor.sample(
        "http://example.test", 30.0, monitor.DEFAULT_DEVICES, seq=1
    )

    assert result["health_ok"] is True
    assert result["devices_ok"] is True
    assert result["critical_online"] == {
        "gw-001-zb-c49d": True,
        "gw-001-gw-001": False,
    }
