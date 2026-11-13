import os
import socket
import sys
import threading

import paho.mqtt.client as mqtt


host = os.environ["IOT_MQTT_PATH_HOST"]
port = int(os.environ["IOT_MQTT_PATH_PORT"])
username = os.environ["IOT_MQTT_PATH_USERNAME"]
password = os.environ["IOT_MQTT_PATH_PASSWORD"]
use_tls = os.environ["IOT_MQTT_PATH_TLS"] == "true"
timeout_seconds = int(os.environ["IOT_MQTT_PATH_TIMEOUT"])

print(f"mqtt_probe_host={host}")
print(f"mqtt_probe_port={port}")
print(f"mqtt_probe_tls={str(use_tls).lower()}")

try:
    connection = socket.create_connection((host, port), timeout=8)
    connection.close()
except OSError as error:
    print("tcp_reachable=false")
    print(f"tcp_error={type(error).__name__}")
    print("mqtt_connect=skipped_tcp_failed")
    sys.exit(2)

print("tcp_reachable=true")
result = {}
finished = threading.Event()


def on_connect(client, userdata, flags, reason_code, properties):
    result["reason"] = str(reason_code)
    result["failed"] = bool(
        getattr(reason_code, "is_failure", reason_code != 0))
    finished.set()


def on_disconnect(client, userdata, flags, reason_code, properties):
    result.setdefault("disconnect", str(reason_code))


try:
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=f"iot-home-path-probe-{os.getpid()}",
        clean_session=True,
    )
    client.username_pw_set(username, password)
    if use_tls:
        client.tls_set()
    client.on_connect = on_connect
    client.on_disconnect = on_disconnect
    client.connect(host, port, keepalive=10)
    client.loop_start()
    completed = finished.wait(timeout_seconds)
    client.disconnect()
    client.loop_stop()
except Exception as error:
    print(f"mqtt_error={type(error).__name__}")
    print("mqtt_connect=failed")
    sys.exit(3)

if not completed:
    print("mqtt_connect=timeout")
    sys.exit(4)

print(f"mqtt_reason={result.get('reason', '')}")
print(f"mqtt_expiry_or_connect_failed={str(result.get('failed', True)).lower()}")
print(f"mqtt_disconnect={result.get('disconnect', '')}")
if result.get("failed", True):
    print("mqtt_connect=failed")
    sys.exit(5)

print("mqtt_connect=success")
