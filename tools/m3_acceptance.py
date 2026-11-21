"""M3 actuator acceptance driver.

Publishes gateway/node commands over MQTT and records command
acknowledgements. Credentials are read from server/.env but never printed.

Usage:
    python tools/m3_acceptance.py permit
    python tools/m3_acceptance.py matrix --node zb-c49d
"""

import json
import random
import sys
import time

import paho.mqtt.client as mqtt


ENV_PATH = "server/.env"


def load_config():
    values = {}
    with open(ENV_PATH, "r", encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if "=" in line and not line.startswith("#"):
                key, value = line.split("=", 1)
                values[key.strip()] = value.strip().strip('"').strip("'")
    return values


CFG = load_config()
PREFIX = CFG.get("MQTT_TOPIC_PREFIX", "iot-home")
GATEWAY_TOPIC = f"{PREFIX}/gw-001/nodes/gw-001/cmd"
NODE = "zb-c49d"

acks = []


def on_connect(client, userdata, flags, rc, props=None):
    print(f"CONNECT rc={rc}", flush=True)
    client.subscribe(f"{PREFIX}/gw-001/nodes/+/cmd_ack", 1)


def on_message(client, userdata, msg):
    text = msg.payload.decode("utf-8", errors="replace")
    acks.append(f"{msg.topic} {text}")
    print(f"ACK {msg.topic} {text}", flush=True)


def make_client():
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=f"iot-home-m3-{random.randint(1000, 9999)}",
    )
    client.username_pw_set(CFG.get("MQTT_USER", ""),
                           CFG.get("MQTT_PASSWORD", ""))
    client.on_connect = on_connect
    client.on_message = on_message
    client.connect("8.163.110.27", 1883, 30)
    client.loop_start()
    time.sleep(2)
    return client


def publish(client, topic, payload):
    wire = json.dumps(payload, separators=(",", ":"))
    client.publish(topic, wire, qos=1)
    return wire


def run_permit():
    client = make_client()
    wire = publish(client, GATEWAY_TOPIC, {"command": "permit_join"})
    print(f"PUBLISH permit_join: {wire}", flush=True)
    time.sleep(5)
    client.loop_stop()
    client.disconnect()


def run_matrix(node):
    topic = f"{PREFIX}/gw-001/nodes/{node}/cmd"
    client = make_client()
    started = time.time()
    seq = 0

    def send(payload, delay):
        nonlocal seq
        seq += 1
        body = dict(payload)
        body["request_id"] = f"m3-{seq}-{int(time.time() * 1000)}"
        publish(client, topic, body)
        time.sleep(delay)

    # Relay: 500 transitions, 250 full on/off cycles.
    for _ in range(250):
        send({"command": "relay", "value": 1}, 0.35)
        send({"command": "relay", "value": 0}, 0.35)

    # Buzzer: 100 on/off transitions.
    for _ in range(100):
        send({"command": "buzzer", "value": 1}, 0.20)
        send({"command": "buzzer", "value": 0}, 0.20)

    # Fan: 100 transitions through forward/stop.
    for _ in range(100):
        send({"command": "fan", "mode": 1}, 0.30)
        send({"command": "fan", "mode": 0}, 0.30)

    # Servo: 100 moves across three safe positions.
    for i in range(100):
        pulse = (1000, 2000, 1500)[i % 3]
        send({"command": "servo", "pulse_us": pulse}, 0.30)

    # WS2812: 100 frames.
    colors = (0xFF0000, 0x00FF00, 0x0000FF, 0x000000)
    for i in range(100):
        send({"command": "ws2812", "rgb": colors[i % 4]}, 0.20)

    # Leave everything in the safe default state.
    for payload in (
        {"command": "relay", "value": 0},
        {"command": "buzzer", "value": 0},
        {"command": "fan", "mode": 0},
        {"command": "servo", "pulse_us": 1500},
        {"command": "ws2812", "rgb": 0x000000},
    ):
        send(payload, 0.30)

    time.sleep(6)
    client.loop_stop()
    client.disconnect()

    success = sum(1 for line in acks if '"status":"success"' in line)
    failed = sum(1 for line in acks if '"status":"failed"' in line)
    elapsed = time.time() - started
    print(f"SUMMARY published={seq} acks={len(acks)} success={success} "
          f"failed={failed} elapsed_s={elapsed:.1f}", flush=True)
    with open("backups/m3-acceptance-last.log", "w", encoding="utf-8") as out:
        out.write("\n".join(acks))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    if sys.argv[1] == "permit":
        run_permit()
        return 0
    if sys.argv[1] == "matrix":
        node = NODE
        if "--node" in sys.argv:
            node = sys.argv[sys.argv.index("--node") + 1]
        run_matrix(node)
        return 0
    print(__doc__)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
