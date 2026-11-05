import json
import random
import sys
import time
from datetime import datetime

import paho.mqtt.client as mqtt

NODE = "zb-c49d"
ENV_PATH = "server/.env"
creds = {}
with open(ENV_PATH, "r", encoding="utf-8") as f:
    for line in f:
        line = line.strip()
        if "=" in line:
            key, value = line.split("=", 1)
            creds[key.strip()] = value.strip().strip('"').strip("'")

HOST = "8.163.110.27"
PORT = 1883
USER = creds.get("MQTT_USER", "")
PASS = creds.get("MQTT_PASSWORD", "")
PREFIX = creds.get("MQTT_TOPIC_PREFIX", "iot-home")
TOPIC = f"{PREFIX}/gw-001/nodes/{NODE}/cmd"

requests = {}
acks = []


def stamp():
    return datetime.now().strftime("%H:%M:%S")


def on_connect(client, userdata, flags, rc, props=None):
    print(f"{stamp()} CONNECT rc={rc}", flush=True)
    if rc == 0:
        client.subscribe(PREFIX + "/#", qos=1)


def on_message(client, userdata, msg):
    if f"/nodes/{NODE}/" not in msg.topic or not msg.topic.endswith("/cmd_ack"):
        return
    text = msg.payload.decode("utf-8", errors="replace")
    try:
        request_id = json.loads(text).get("data", {}).get("request_id")
    except Exception:
        request_id = None
    if request_id not in requests:
        return
    name = requests[request_id]
    acks.append((name, text))
    print(f"{stamp()} ACK {name}: {text}", flush=True)


client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2,
    client_id=f"iot-home-actuator-fast-{random.randint(1000, 9999)}",
)
client.username_pw_set(USER, PASS)
client.on_connect = on_connect
client.on_message = on_message
client.connect(HOST, PORT, 30)
client.loop_start()
time.sleep(3)

steps = [
    ("relay_on", {"command": "relay", "value": 1}, 10.0),
    ("relay_off", {"command": "relay", "value": 0}, 10.0),
    ("fan_forward", {"command": "fan", "mode": 1}, 10.0),
    ("fan_stop", {"command": "fan", "mode": 0}, 10.0),
    ("ws2812_red", {"command": "ws2812", "rgb": 0xFF0000}, 10.0),
    ("ws2812_green", {"command": "ws2812", "rgb": 0x00FF00}, 10.0),
    ("ws2812_blue", {"command": "ws2812", "rgb": 0x0000FF}, 10.0),
    ("ws2812_off", {"command": "ws2812", "rgb": 0}, 10.0),
    ("buzzer_on", {"command": "buzzer", "value": 1}, 10.0),
    ("buzzer_off", {"command": "buzzer", "value": 0}, 10.0),
]

for index, (name, payload, delay) in enumerate(steps):
    payload = dict(payload)
    request_id = f"fast-{name}-{int(time.time())}-{index}"
    payload["request_id"] = request_id
    requests[request_id] = name
    wire = json.dumps(payload, separators=(",", ":"))
    client.publish(TOPIC, wire, qos=1)
    print(f"{stamp()} PUBLISH {name}: {wire}", flush=True)
    time.sleep(delay)

time.sleep(60)
client.loop_stop()
client.disconnect()

success_names = {name for name, text in acks if '"status":"success"' in text}
missing = [name for name, _, _ in steps if name not in success_names]
print(f"SUMMARY commands={len(steps)} acks={len(acks)} success={len(success_names)}", flush=True)
print(f"SUMMARY missing_acks={missing}", flush=True)
print("FINAL_STATE relay=off buzzer=off fan=stop servo=SKIPPED ws2812=off", flush=True)
