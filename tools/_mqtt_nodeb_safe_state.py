import json
import random
import sys
import time

import paho.mqtt.client as mqtt

ENV_PATH = "server/.env"
creds = {}
with open(ENV_PATH, "r", encoding="utf-8") as f:
    for line in f:
        line = line.strip()
        if "=" in line:
            k, v = line.split("=", 1)
            creds[k.strip()] = v.strip().strip('"').strip("'")

PREFIX = creds.get("MQTT_TOPIC_PREFIX", "iot-home")
USER = creds.get("MQTT_USER", "")
PASS = creds.get("MQTT_PASSWORD", "")
NODE = sys.argv[1] if len(sys.argv) > 1 else "zb-c49d"
TOPIC = f"{PREFIX}/gw-001/nodes/{NODE}/cmd"
acks = []


def on_connect(client, userdata, flags, rc, props=None):
    print(f"CONNECT rc={rc}", flush=True)
    if rc == 0:
        client.subscribe(PREFIX + "/#", qos=1)


def on_message(client, userdata, msg):
    if msg.topic.endswith(f"/nodes/{NODE}/cmd_ack"):
        text = msg.payload.decode("utf-8", errors="replace")
        acks.append(text)
        print(f"ACK {text}", flush=True)


client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2,
    client_id=f"iot-home-safe-{random.randint(1000, 9999)}",
)
client.username_pw_set(USER, PASS)
client.on_connect = on_connect
client.on_message = on_message
client.connect("8.163.110.27", 1883, 30)
client.loop_start()
time.sleep(2)

safe_commands = [
    {"command": "off"},
    {"command": "buzzer", "value": 0},
    {"command": "fan", "mode": 0},
    {"command": "ws2812", "rgb": 0},
]
if "--include-servo" in sys.argv:
    safe_commands.insert(3, {"command": "servo", "pulse_us": 1500})
for round_index in range(3):
    for item in safe_commands:
        payload = dict(item)
        payload["request_id"] = f"safe-{round_index}-{payload['command']}-{int(time.time())}"
        wire = json.dumps(payload, separators=(",", ":"))
        client.publish(TOPIC, wire, qos=1)
        print(f"PUBLISH {wire}", flush=True)
        time.sleep(2)

time.sleep(8)
client.loop_stop()
client.disconnect()
print(f"SUMMARY safe_acks={len(acks)}", flush=True)
