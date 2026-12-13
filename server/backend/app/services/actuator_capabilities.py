"""执行器能力目录与证据推导。

能力目录只描述协议契约，不把“命令已接受”伪装成物理确认。
设备是否具备某项能力由近期遥测或已接受命令作为证据推导。
"""

from copy import deepcopy
from typing import Iterable

ACTUATOR_COMMANDS = {
    "on": "relay",
    "off": "relay",
    "toggle": "relay",
    "relay": "relay",
    "buzzer": "buzzer",
    "fan": "fan",
    "servo": "servo",
    "ws2812": "ws2812",
}

ACTUATOR_CATALOG = {
    "relay": {
        "commands": ("off", "on", "relay", "toggle"),
        "confirmation": "physical",
        "params": {},
    },
    "buzzer": {
        "commands": ("buzzer",),
        "confirmation": "accepted",
        "params": {"value": {"min": 0, "max": 1, "safe": 0}},
    },
    "fan": {
        "commands": ("fan",),
        "confirmation": "accepted",
        "params": {"mode": {"min": 0, "max": 2, "safe": 0}},
    },
    "servo": {
        "commands": ("servo",),
        "confirmation": "accepted",
        "params": {
            "pulse_us": {"min": 500, "max": 2500, "safe": 1500}
        },
    },
    "ws2812": {
        "commands": ("ws2812",),
        "confirmation": "accepted",
        "params": {"rgb": {"min": 0, "max": 0xFFFFFF, "safe": 0}},
    },
}


def actuator_for_command(command: str) -> str | None:
    """返回命令所属执行器；未知命令返回 None。"""
    return ACTUATOR_COMMANDS.get(command)


def build_actuator_capabilities(
    metrics: Iterable[str],
    commands: Iterable[str],
) -> dict[str, dict]:
    """根据近期指标和已接受命令构建执行器能力快照。"""
    metric_set = set(metrics)
    command_set = set(commands)

    result: dict[str, dict] = {}
    for name, spec in ACTUATOR_CATALOG.items():
        evidence: set[str] = set()
        if name == "relay" and "on_off" in metric_set:
            evidence.add("on_off")
        for command in command_set:
            if actuator_for_command(command) == name:
                evidence.add(command)

        result[name] = {
            "supported": bool(evidence),
            "commands": list(spec["commands"]),
            "confirmation": spec["confirmation"],
            "params": deepcopy(spec["params"]),
            "evidence": sorted(evidence),
        }
    return result
