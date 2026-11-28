"""M3 actuator acceptance driver.

Publishes gateway/node commands over MQTT and records command
acknowledgements.

Credentials come only from environment variables and are never printed.
Nothing is read from server/.env.

Required environment variables:
    MQTT_USER, MQTT_PASSWORD

Optional environment variables:
    MQTT_TOPIC_PREFIX (default: iot-home)
    MQTT_HOST         (default: 8.163.110.27)
    MQTT_PORT         (default: 1883)

Usage:
    $env:MQTT_USER = "..."; $env:MQTT_PASSWORD = "..."
    python tools/m3_acceptance.py permit
    python tools/m3_acceptance.py matrix --node zb-9f70 [--skip-fan]
    python tools/m3_acceptance.py fan --node zb-9f70 [--cycles 100]
    python tools/m3_acceptance.py relay --node zb-9f70 [--cycles 50]
    python tools/m3_acceptance.py selftest
"""

import json
import os
import random
import sys
import time
from datetime import datetime

import paho.mqtt.client as mqtt


DEFAULT_NODE = "zb-9f70"
REQUIRED_ENV = ("MQTT_USER", "MQTT_PASSWORD")


def load_config():
    """Collect connection settings from the environment, never from disk."""
    missing = [key for key in REQUIRED_ENV if not os.environ.get(key)]
    if missing:
        print("missing environment variable(s): " + ", ".join(missing),
              flush=True)
        print("set them in the shell; this tool does not read server/.env",
              flush=True)
        return None
    raw_port = os.environ.get("MQTT_PORT", "1883")
    try:
        port = int(raw_port)
    except ValueError:
        print("MQTT_PORT must be an integer", flush=True)
        return None
    return {
        "username": os.environ["MQTT_USER"],
        "password": os.environ["MQTT_PASSWORD"],
        "prefix": os.environ.get("MQTT_TOPIC_PREFIX", "iot-home"),
        "host": os.environ.get("MQTT_HOST", "8.163.110.27"),
        "port": port,
    }

acks = []


def on_connect(client, userdata, flags, rc, props=None):
    print(f"CONNECT rc={rc}", flush=True)
    client.subscribe(userdata, 1)


def on_message(client, userdata, msg):
    text = msg.payload.decode("utf-8", errors="replace")
    acks.append(f"{msg.topic} {text}")
    print(f"ACK {msg.topic} {text}", flush=True)


def gateway_topic(cfg):
    return f"{cfg['prefix']}/gw-001/nodes/gw-001/cmd"


def node_topic(cfg, node):
    return f"{cfg['prefix']}/gw-001/nodes/{node}/cmd"


def ack_topic(cfg):
    return f"{cfg['prefix']}/gw-001/nodes/+/cmd_ack"


def make_client(cfg):
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=f"iot-home-m3-{random.randint(1000, 9999)}",
        userdata=ack_topic(cfg),
    )
    client.username_pw_set(cfg["username"], cfg["password"])
    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(cfg["host"], cfg["port"], 30)
    client.loop_start()
    time.sleep(2)
    return client


def publish(client, topic, payload):
    wire = json.dumps(payload, separators=(",", ":"))
    client.publish(topic, wire, qos=1)
    return wire


def relay_plan(cycles):
    """Return an on/off pair per cycle, ending in the safe OFF state."""
    if isinstance(cycles, bool) or not isinstance(cycles, int) or cycles <= 0:
        raise ValueError("cycles must be a positive integer")
    return [{"command": "relay", "value": value}
            for _ in range(cycles) for value in (1, 0)]


def summarize_acks(ack_lines):
    success = sum(1 for line in ack_lines if '"status":"success"' in line)
    failed = sum(1 for line in ack_lines if '"status":"failed"' in line)
    return success, failed


def run_permit(cfg):
    client = make_client(cfg)
    wire = publish(client, gateway_topic(cfg), {"command": "permit_join"})
    print(f"PUBLISH permit_join: {wire}", flush=True)
    time.sleep(5)
    client.loop_stop()
    client.disconnect()


def run_fan(cfg, node, cycles=100, delay=0.35):
    """Exercise only the fan so a weak supply shows up as a brownout."""
    topic = node_topic(cfg, node)
    acks.clear()
    client = make_client(cfg)
    started = time.time()
    seq = 0
    last_seq = 0

    def send(payload):
        nonlocal seq
        seq += 1
        body = dict(payload)
        body["request_id"] = f"m3-fan-{seq}-{int(time.time() * 1000)}"
        publish(client, topic, body)
        time.sleep(delay)

    for i in range(cycles):
        send({"command": "fan", "mode": 1})
        send({"command": "fan", "mode": 0})
        if (i + 1) % 10 == 0:
            print(f"progress cycles={i + 1} published={seq} "
                  f"acks={len(acks)}", flush=True)
            last_seq = seq

    # Leave the bench in the safe default state.
    for payload in (
        {"command": "fan", "mode": 0},
        {"command": "relay", "value": 0},
        {"command": "buzzer", "value": 0},
        {"command": "servo", "pulse_us": 1500},
        {"command": "ws2812", "rgb": 0x000000},
    ):
        send(payload)

    time.sleep(5)
    client.loop_stop()
    client.disconnect()

    success, failed = summarize_acks(acks)
    elapsed = time.time() - started
    print(f"SUMMARY published={seq} acks={len(acks)} success={success} "
          f"failed={failed} cycles={cycles} elapsed_s={elapsed:.1f} "
          f"last_progress={last_seq}", flush=True)
    with open("backups/m3-fan-last.log", "w", encoding="utf-8") as out:
        out.write("\n".join(acks))


def run_relay(cfg, node, cycles=50, delay=0.35):
    """Cycle the relay `cycles` times; ACK count proves the command path."""
    topic = node_topic(cfg, node)
    plan = relay_plan(cycles)
    acks.clear()
    client = make_client(cfg)
    started = time.time()
    seq = 0
    last_seq = 0

    for index, payload in enumerate(plan, start=1):
        seq += 1
        body = dict(payload)
        body["request_id"] = f"m3-relay-{seq}-{int(time.time() * 1000)}"
        publish(client, topic, body)
        time.sleep(delay)
        if index % 20 == 0:
            print(f"progress transitions={index}/{len(plan)} "
                  f"acks={len(acks)}", flush=True)
            last_seq = seq

    time.sleep(6)
    client.loop_stop()
    client.disconnect()

    success, failed = summarize_acks(acks)
    elapsed = time.time() - started
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    out_dir = os.path.join("backups", f"m3-relay-{stamp}")
    os.makedirs(out_dir, exist_ok=True)
    payload = {
        "node": node,
        "cycles_requested": cycles,
        "transitions_expected": len(plan),
        "published": seq,
        "acks": len(acks),
        "success": success,
        "failed": failed,
        "elapsed_s": elapsed,
        "last_progress_transition": last_seq,
        "generated_at": stamp,
        "ack_lines": list(acks),
    }
    json_path = os.path.join(out_dir, "relay.json")
    with open(json_path, "w", encoding="utf-8") as out:
        json.dump(payload, out, ensure_ascii=False, indent=2)
        out.write("\n")
    with open("backups/m3-relay-last.log", "w", encoding="utf-8") as out:
        out.write("\n".join(acks))
    print(f"SUMMARY published={seq} acks={len(acks)} success={success} "
          f"failed={failed} cycles={cycles} elapsed_s={elapsed:.1f} "
          f"last_progress={last_seq}", flush=True)
    print(f"EVIDENCE {json_path}", flush=True)
    return 0 if (success >= len(plan) and failed == 0) else 1


def run_matrix(cfg, node, skip_fan=False):
    topic = node_topic(cfg, node)
    acks.clear()
    client = make_client(cfg)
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

    # Fan: 100 transitions through forward/stop. Skipped when the bench supply
    # cannot survive motor inrush (brownout detector resets the node).
    if not skip_fan:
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

    success, failed = summarize_acks(acks)
    elapsed = time.time() - started
    print(f"SUMMARY published={seq} acks={len(acks)} success={success} "
          f"failed={failed} elapsed_s={elapsed:.1f}", flush=True)
    with open("backups/m3-acceptance-last.log", "w", encoding="utf-8") as out:
        out.write("\n".join(acks))


def run_selftest():
    checks = 0

    def check(condition, label):
        nonlocal checks
        if not condition:
            raise SystemExit(f"SELFTEST FAILED: {label}")
        checks += 1

    plan = relay_plan(50)
    check(len(plan) == 100, "50 cycles means 100 transitions")
    check([item["value"] for item in plan[:4]] == [1, 0, 1, 0],
          "relay plan starts with on/off pair")
    check(plan[-1]["value"] == 0, "relay plan ends OFF")
    check(all(item["command"] == "relay" for item in plan),
          "relay plan only contains relay commands")

    for bad in (0, -1, True, 1.5, "5"):
        try:
            relay_plan(bad)
        except ValueError:
            checks += 1
        else:
            raise SystemExit(f"SELFTEST FAILED: accepted bad cycles {bad!r}")

    ok = ['{"status":"success"}', '{"status":"success"}']
    mixed = ok + ['{"status":"failed"}']
    check(summarize_acks(ok) == (2, 0), "all-success ack count")
    check(summarize_acks(mixed) == (2, 1), "mixed ack count")
    check(summarize_acks([]) == (0, 0), "empty ack count")

    print(f"SELFTEST PASSED ({checks} checks)")
    return 0


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    if sys.argv[1] == "selftest":
        return run_selftest()
    cfg = load_config()
    if cfg is None:
        return 2
    if sys.argv[1] == "permit":
        run_permit(cfg)
        return 0
    if sys.argv[1] == "matrix":
        node = DEFAULT_NODE
        if "--node" in sys.argv:
            node = sys.argv[sys.argv.index("--node") + 1]
        run_matrix(cfg, node, skip_fan="--skip-fan" in sys.argv)
        return 0
    if sys.argv[1] == "fan":
        node = DEFAULT_NODE
        if "--node" in sys.argv:
            node = sys.argv[sys.argv.index("--node") + 1]
        cycles = 100
        if "--cycles" in sys.argv:
            try:
                cycles = int(sys.argv[sys.argv.index("--cycles") + 1])
            except (IndexError, ValueError):
                print("--cycles needs a positive integer", flush=True)
                return 2
            if cycles <= 0:
                print("--cycles needs a positive integer", flush=True)
                return 2
        run_fan(cfg, node, cycles=cycles)
        return 0
    if sys.argv[1] == "relay":
        node = DEFAULT_NODE
        if "--node" in sys.argv:
            node = sys.argv[sys.argv.index("--node") + 1]
        cycles = 50
        if "--cycles" in sys.argv:
            try:
                cycles = int(sys.argv[sys.argv.index("--cycles") + 1])
            except (IndexError, ValueError):
                print("--cycles needs a positive integer", flush=True)
                return 2
            if cycles <= 0:
                print("--cycles needs a positive integer", flush=True)
                return 2
        return run_relay(cfg, node, cycles=cycles)
    print(__doc__)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
