"""规则条件规范化：保证云端存储与网关固件解释一致。"""

import re
from typing import Any

NODE_ID_PATTERN = re.compile(r"^zb-[0-9a-fA-F]{4}$")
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


class RuleSchemaError(ValueError):
    """规则结构不符合固件执行能力。"""


def _node_id(value: Any, label: str) -> str:
    if not isinstance(value, str) or not NODE_ID_PATTERN.fullmatch(value):
        raise RuleSchemaError(f"{label} 需要合法节点ID（zb-XXXX）")
    return value


def normalize_condition(condition: Any, index: int = 1) -> dict[str, Any]:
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
            condition.get("device"), f"条件 {index} device"
        )
        return normalized

    normalized["device"] = _node_id(
        condition.get("device"), f"条件 {index} device"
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


def normalize_conditions(conditions: Any) -> dict[str, Any]:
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
            normalize_condition(condition, index)
            for index, condition in enumerate(group, start=1)
        ]
    }
