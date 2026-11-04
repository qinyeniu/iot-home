import json
import random
import time

import paho.mqtt.client as mqtt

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

STALE_NODES = ("zb-1557", "zb-162a", "zb-2b6a")
TOPICS = [
    f"{PREFIX}/gw-001/nodes/{node}/{suffix}"
    for node in STALE_NODES
    for suffix in ("status", "rf_policy")
]


def on_connect(client, userdata, flags, rc, props=None):
    print(f"CONNECT rc={rc}", flush=True)
    if rc != 0:
        return
    for topic in TOPICS:
        info = client.publish(topic, payload=b"", qos=1, retain=True)
        info.wait_for_publish(timeout=5)
        print(f"CLEAR {topic}", flush=True)
    client.disconnect()


client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2,
    client_id=f"iot-home-clear-{random.randint(1000, 9999)}",
)
client.username_pw_set(USER, PASS)
client.on_connect = on_connect
client.connect(HOST, PORT, 30)
client.loop_forever(timeout=10)
time.sleep(1)
print("DONE", flush=True)
