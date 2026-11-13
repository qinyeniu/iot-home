"""Exercise a gateway relay through MQTT while capturing its serial log."""

from __future__ import annotations

import json
import os
import sys
import threading
import time
import uuid
from pathlib import Path

import paho.mqtt.client as mqtt
import serial


host = os.environ["IOT_CLOUD_MQTT_HOST"]
port = int(os.environ["IOT_CLOUD_MQTT_PORT"])
username = os.environ["IOT_CLOUD_MQTT_USERNAME"]
password = os.environ["IOT_CLOUD_MQTT_PASSWORD"]
use_tls = os.environ["IOT_CLOUD_MQTT_TLS"] == "true"
serial_port = os.environ["IOT_CLOUD_SERIAL_PORT"]
gateway_id = os.environ["IOT_CLOUD_GATEWAY_ID"]
node_id = os.environ["IOT_CLOUD_NODE_ID"]
timeout_seconds = float(os.environ["IOT_CLOUD_TIMEOUT"])
serial_log_path = Path(os.environ["IOT_CLOUD_SERIAL_LOG"])

command_topic = f"iot-home/{gateway_id}/nodes/{node_id}/cmd"
ack_topic = f"iot-home/{gateway_id}/nodes/{node_id}/cmd_ack"
telemetry_topic = f"iot-home/{gateway_id}/nodes/{node_id}/telemetry"


def emit(key: str, value: object) -> None:
    print(f"{key}={value}", flush=True)


class SerialCapture:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.stop_event = threading.Event()
        self.thread: threading.Thread | None = None
        self.error: str | None = None
        self._lock = threading.Lock()
        self._text = ""

    def start(self) -> None:
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self) -> None:
        try:
            with serial.Serial(
                port=serial_port,
                baudrate=115200,
                timeout=0.2,
            ) as connection, self.path.open("w", encoding="utf-8") as log:
                connection.dtr = False
                connection.rts = False
                while not self.stop_event.is_set():
                    data = connection.read(4096)
                    if not data:
                        continue
                    text = data.decode("utf-8", errors="replace")
                    log.write(text)
                    log.flush()
                    with self._lock:
                        self._text = (self._text + text)[-16000:]
        except (OSError, serial.SerialException) as error:
            self.error = f"{type(error).__name__}: {error}"

    def text(self) -> str:
        with self._lock:
            return self._text

    def stop(self) -> None:
        self.stop_event.set()
        if self.thread is not None:
            self.thread.join(timeout=3)


class MqttHarness:
    def __init__(self) -> None:
        self.connected = threading.Event()
        self.on_ack = threading.Event()
        self.off_ack = threading.Event()
        self.on_telemetry = threading.Event()
        self.off_telemetry = threading.Event()
        self.connect_failure: str | None = None
        self.ack_errors: list[str] = []
        self.telemetry_seen: list[object] = []
        self.request_ids: dict[str, str] = {}
        self.client = mqtt.Client(
            mqtt.CallbackAPIVersion.VERSION2,
            client_id=f"iot-home-cloud-control-{os.getpid()}",
            clean_session=True,
        )
        self.client.username_pw_set(username, password)
        if use_tls:
            self.client.tls_set()
        self.client.on_connect = self._on_connect
        self.client.on_message = self._on_message

    def _on_connect(self, client, userdata, flags, reason_code, properties) -> None:
        del userdata, flags, properties
        if getattr(reason_code, "is_failure", reason_code != 0):
            self.connect_failure = str(reason_code)
        else:
            client.subscribe([
                (ack_topic, 1),
                (telemetry_topic, 1),
            ])
            self.connected.set()

    def _on_message(self, client, userdata, message) -> None:
        del client, userdata
        try:
            payload = json.loads(message.payload.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError):
            return

        data = payload.get("data")
        if not isinstance(data, dict):
            return

        if message.topic == ack_topic:
            request_id = data.get("request_id")
            command = data.get("command")
            status = data.get("status")
            expected = self.request_ids.get(str(command))
            if request_id != expected:
                return
            if status != "success":
                self.ack_errors.append(
                    f"command={command} request_id={request_id} status={status}"
                )
            if command == "on":
                self.on_ack.set()
            elif command == "off":
                self.off_ack.set()
            return

        if message.topic == telemetry_topic and "on_off" in data:
            value = data["on_off"]
            self.telemetry_seen.append(value)
            if value == 1:
                self.on_telemetry.set()
            elif value == 0:
                self.off_telemetry.set()

    def publish_command(self, command: str) -> str:
        request_id = f"e2e-{command}-{uuid.uuid4().hex[:12]}"
        self.request_ids[command] = request_id
        payload = json.dumps(
            {"command": command, "request_id": request_id},
            separators=(",", ":"),
        )
        info = self.client.publish(command_topic, payload, qos=1)
        info.wait_for_publish(timeout=5)
        if info.rc != mqtt.MQTT_ERR_SUCCESS:
            raise RuntimeError(f"publish failed for {command}: rc={info.rc}")
        return request_id


serial_capture = SerialCapture(serial_log_path)
harness: MqttHarness | None = None
exit_code = 1

try:
    emit("serial_port", serial_port)
    emit("serial_log", serial_log_path)
    serial_capture.start()

    boot_deadline = time.monotonic() + timeout_seconds + 60
    serial_ready = False
    while time.monotonic() < boot_deadline:
        if serial_capture.error:
            raise RuntimeError(f"serial capture failed: {serial_capture.error}")
        if "MQTT connected" in serial_capture.text():
            serial_ready = True
            break
        time.sleep(0.5)
    emit("gateway_mqtt_ready_seen", str(serial_ready).lower())
    if not serial_ready:
        raise RuntimeError("gateway did not report MQTT connected on serial")

    harness = MqttHarness()
    emit("mqtt_host", host)
    emit("mqtt_port", port)
    harness.client.connect(host, port, keepalive=15)
    harness.client.loop_start()
    if not harness.connected.wait(timeout_seconds):
        reason = harness.connect_failure or "timeout"
        raise RuntimeError(f"MQTT connection failed: {reason}")
    emit("mqtt_connect", "success")
    time.sleep(2)

    harness.on_telemetry.clear()
    harness.off_telemetry.clear()
    on_request = harness.publish_command("on")
    emit("on_request_id", on_request)
    on_ok = harness.on_ack.wait(timeout_seconds)
    on_telemetry_ok = harness.on_telemetry.wait(timeout_seconds)

    time.sleep(1)
    harness.off_telemetry.clear()
    off_request = harness.publish_command("off")
    emit("off_request_id", off_request)
    off_ok = harness.off_ack.wait(timeout_seconds)
    off_telemetry_ok = harness.off_telemetry.wait(timeout_seconds)

    time.sleep(2)
    serial_text = serial_capture.text()
    serial_markers = {
        "on_forwarded": f"CMD fwd: node=0x{node_id.removeprefix('zb-')} cmd=on" in serial_text,
        "off_forwarded": f"CMD fwd: node=0x{node_id.removeprefix('zb-')} cmd=off" in serial_text,
        "on_report_seen": "cluster=0x0006 value=1" in serial_text,
        "off_report_seen": "cluster=0x0006 value=0" in serial_text,
        "gateway_ready_seen": "Gateway ready!" in serial_text,
    }

    emit("on_ack", str(on_ok).lower())
    emit("on_telemetry", str(on_telemetry_ok).lower())
    emit("off_ack", str(off_ok).lower())
    emit("off_telemetry", str(off_telemetry_ok).lower())
    emit("ack_errors", json.dumps(harness.ack_errors, separators=(",", ":")))
    emit("telemetry_values", json.dumps(harness.telemetry_seen))
    emit("serial_evidence", json.dumps(serial_markers, separators=(",", ":")))

    passed = (
        on_ok
        and on_telemetry_ok
        and off_ok
        and off_telemetry_ok
        and not harness.ack_errors
    )
    emit("RESULT", "PASS" if passed else "FAIL")
    exit_code = 0 if passed else 1
except Exception as error:
    emit("error", f"{type(error).__name__}: {error}")
    emit("RESULT", "FAIL")
finally:
    if harness is not None:
        try:
            harness.client.disconnect()
        except Exception:
            pass
        harness.client.loop_stop()
        password = ""
    serial_capture.stop()
    if serial_capture.error:
        emit("serial_error", serial_capture.error)

sys.exit(exit_code)
