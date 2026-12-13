"""规则条件规范化：保证云端存储与网关固件解释一致。"""

import re
from typing import Any

SHORT_NODE_ID_PATTERN = re.compile(r"^zb-([0-9a-fA-F]{4})$")
FULL_NODE_ID_PATTERN = re.compile(
    r"^[A-Za-z0-9_]+(?:-[A-Za-z0-9_]+)*-zb-([0-9a-fA-F]{4})$"
)
MAX_CONDITIONS_PER_GROUP = 16

METRIC_ALIASES = {
    "temperature": "temperature",
    "temp": "temperature",
    "humidity": "humidity",
    "hum": "humidity",
    "lux": "lux",
    "pressure": "pressure",
    "eco2": "eco2",
    "eco2_ppm": "eco2",
    "tvoc": "tvoc",
    "tvoc_ppb": "tvoc",
    "occupancy": "occupancy",
    "radar_presence": "radar_presence",
    "radar": "radar_presence",
    "on_off": "on_off",
    "onoff": "on_off",
}

OPERATOR_ALIASES = {
    "eq": "eq",
    "==": "eq",
    "=": "eq",
    "ne": "ne",
    "!=": "ne",
    "<>": "ne",
    "gt": "gt",
    ">": "gt",
    "ge": "ge",
    ">=": "ge",
    "lt": "lt",
    "<": "lt",
    "le": "le",
    "<=": "le",
}

SUPPORTED_CONDITION_TYPES = frozenset({"metric", "device_status"})

ACTUATOR_COMMANDS = frozenset(
    {"relay", "buzzer", "fan", "servo", "ws2812"}
)


class RuleSchemaError(ValueError):
    """规则结构不符合固件执行能力。"""


def normalize_node_id(
    value: Any,
    label: str = "节点ID",
    gateway_id: str | None = None,
) -> str:
    """接受 ``zb-XXXX`` 与 ``<gateway>-zb-XXXX``，统一返回短 ID。"""
    if isinstance(value, str):
        text = value.strip()
        match = SHORT_NODE_ID_PATTERN.fullmatch(text)
        if match is None:
            match = FULL_NODE_ID_PATTERN.fullmatch(text)
        if match is not None:
            normalized = f"zb-{match.group(1).lower()}"
            if gateway_id is not None and text.lower() != normalized:
                prefix = f"{gateway_id.strip().lower()}-"
                if not text.lower().startswith(prefix):
                    raise RuleSchemaError(
                        f"{label} 不属于网关 {gateway_id}"
                    )
            return normalized
    raise RuleSchemaError(
        f"{label} 需要合法节点ID（zb-XXXX 或 gw-XXX-zb-XXXX）"
    )


def _node_id(
    value: Any,
    label: str,
    gateway_id: str | None = None,
) -> str:
    return normalize_node_id(value, label, gateway_id)


def normalize_condition(
    condition: Any,
    index: int = 1,
    gateway_id: str | None = None,
) -> dict[str, Any]:
    """规范化单个条件；无法被固件执行时抛 ``RuleSchemaError``。"""
    if not isinstance(condition, dict):
        raise RuleSchemaError(f"条件 {index} 必须是对象")

    condition_type = condition.get("type", "metric")
    if condition_type not in SUPPORTED_CONDITION_TYPES:
        raise RuleSchemaError(
            f"条件 {index} 类型暂不支持: {condition_type}"
        )

    normalized = dict(condition)
    normalized["type"] = condition_type
    if condition_type == "device_status":
        normalized["device"] = _node_id(
            condition.get("device"),
            f"条件 {index} device",
            gateway_id,
        )
        return normalized

    normalized["device"] = _node_id(
        condition.get("device"),
        f"条件 {index} device",
        gateway_id,
    )
    metric = condition.get("metric")
    if not isinstance(metric, str):
        raise RuleSchemaError(f"条件 {index} 缺少 metric")
    canonical_metric = METRIC_ALIASES.get(metric.strip().lower())
    if canonical_metric is None:
        raise RuleSchemaError(f"条件 {index} metric 不支持: {metric}")
    normalized["metric"] = canonical_metric

    operator = condition.get("operator") or "eq"
    if not isinstance(operator, str):
        raise RuleSchemaError(f"条件 {index} operator 必须是字符串")
    canonical_operator = OPERATOR_ALIASES.get(operator.strip().lower())
    if canonical_operator is None:
        raise RuleSchemaError(f"条件 {index} operator 不支持: {operator}")
    normalized["operator"] = canonical_operator

    value = condition.get("value")
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise RuleSchemaError(f"条件 {index} value 必须是数值")
    normalized["value"] = value
    return normalized


def normalize_conditions(
    conditions: Any,
    gateway_id: str | None = None,
) -> dict[str, Any]:
    """规范化条件组；只允许一个非空 all 或 any。"""
    if not isinstance(conditions, dict):
        raise RuleSchemaError("conditions 必须是对象")

    groups = [
        (key, conditions.get(key))
        for key in ("all", "any")
        if conditions.get(key) is not None
    ]
    if len(groups) != 1:
        raise RuleSchemaError("conditions 必须且只能包含 all 或 any 之一")

    key, group = groups[0]
    if not isinstance(group, list) or not group:
        raise RuleSchemaError(f"conditions.{key} 至少需要一个条件")
    if len(group) > MAX_CONDITIONS_PER_GROUP:
        raise RuleSchemaError(
            f"conditions.{key} 不能超过 {MAX_CONDITIONS_PER_GROUP} 个条件"
        )

    return {
        key: [
            normalize_condition(condition, index, gateway_id)
            for index, condition in enumerate(group, start=1)
        ]
    }


def _is_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _int_field(
    payload: dict[str, Any],
    key: str,
    low: int,
    high: int,
    label: str,
) -> None:
    value = payload.get(key)
    if not _is_int(value) or not low <= value <= high:
        raise RuleSchemaError(
            f"{label} 的 {key} 必须是 {low}-{high} 的整数"
        )


def normalize_action_payload(
    command: str, payload: Any, index: int = 1
) -> dict[str, Any]:
    """校验节点 B 执行器动作的 payload；非执行器命令原样返回。

    校验范围与网关 ``gateway_encode_nodeb_payload()`` 保持一致，
    但比固件更严格：固件把任意非零 relay/buzzer 值视为 1，
    云端只接受明确的 0/1，避免配置含义含糊。
    """
    if payload is None:
        payload = {}
    if not isinstance(payload, dict):
        raise RuleSchemaError(f"动作 {index} 的 payload 必须是对象")
    if command not in ACTUATOR_COMMANDS:
        return payload

    label = f"动作 {index}（{command}）"
    if command == "relay":
        if "value" in payload:
            value = payload.get("value")
            if _is_int(value) and value in (0, 1):
                return payload
            raise RuleSchemaError(
                f"{label} 的 value 必须是 0 或 1，不能回退到 state"
            )
        state = payload.get("state")
        if state in ("on", "off"):
            return payload
        raise RuleSchemaError(
            f"{label} 需要 value=0/1 或 state=on/off"
        )
    if command == "buzzer":
        _int_field(payload, "value", 0, 1, label)
    elif command == "fan":
        _int_field(payload, "mode", 0, 2, label)
    elif command == "servo":
        _int_field(payload, "pulse_us", 500, 2500, label)
    else:  # ws2812
        if "rgb" in payload:
            _int_field(payload, "rgb", 0, 0xFFFFFF, label)
        else:
            for channel in ("r", "g", "b"):
                _int_field(payload, channel, 0, 255, label)
    return payload
