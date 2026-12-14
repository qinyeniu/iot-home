"""规则下发通道：配置变更后发布逐规则 MQTT ``rule/set/<rule_id>``。

协议文档 §5.5 rule_set：
    {"proto": "1.0", "message_id": "cloud-...", "type": "rule_set", "ts": "...",
     "data": {"op": "upsert", "rule": {...}}}

- QoS1：保证至少一次送达；
- retained：每条规则独立保留最新状态，删除保留墓碑；
- 网关重连时逐条收到当前规则，不再被其他规则的 upsert 覆盖；
- op 枚举：upsert / delete / enable / disable。
"""

import json
import logging
import uuid
from datetime import datetime
from typing import Any, Optional

from app.config import settings
from app.services.rule_schema import RuleSchemaError, normalize_conditions
from app.services.topics import gateway_rule_topic

logger = logging.getLogger(__name__)

# 规则操作枚举
RULE_OP_UPSERT = "upsert"
RULE_OP_DELETE = "delete"
RULE_OP_ENABLE = "enable"
RULE_OP_DISABLE = "disable"


def _new_message_id() -> str:
    return f"cloud-{datetime.now().strftime('%Y%m%d')}-{uuid.uuid4().hex[:12]}"


# 固件 iot_rule_engine 的 JSON 缓冲区上限（IOT_RULE_MAX_JSON_LEN=512）。
# 下发时只保留固件解析必需字段，去掉 created_at/updated_at/name 等冗余字段，
# 避免 rule 对象序列化后超过 512 字节导致固件解析失败。
FIRMWARE_RULE_MAX_JSON_LEN = 512

FIRMWARE_RULE_FIELDS = (
    "rule_id",
    "version",
    "enabled",
    "priority",
    "scope",
    "target",
    "conditions",
    "actions",
)


def _strip_none(value: Any) -> Any:
    """递归删除 None 字段，避免固件 512 B 缓冲区被无效字段占用。"""
    if isinstance(value, dict):
        return {
            key: _strip_none(item)
            for key, item in value.items()
            if item is not None
        }
    if isinstance(value, list):
        return [_strip_none(item) for item in value]
    return value


def _firmware_rule(rule: dict[str, Any]) -> dict[str, Any]:
    """从完整规则对象提取固件所需字段，确保 JSON 长度在固件缓冲区上限内。"""
    firmware_rule = {k: rule[k] for k in FIRMWARE_RULE_FIELDS if k in rule}
    try:
        firmware_rule["conditions"] = normalize_conditions(
            firmware_rule.get("conditions")
        )
    except RuleSchemaError:
        # 历史规则可能带旧字段；保留原样交给网关按自身能力处理。
        pass
    return _strip_none(firmware_rule)


def _firmware_rule_json(rule: dict[str, Any]) -> bytes:
    """按固件 ``cJSON_PrintUnformatted`` 的口径序列化裁剪后的规则。"""
    return json.dumps(
        _firmware_rule(rule), ensure_ascii=False, separators=(",", ":")
    ).encode("utf-8")


def validate_rule_fits_firmware(rule: dict[str, Any]) -> int:
    """校验规则裁剪后的 JSON 不超过固件缓冲区，返回字节数。"""
    firmware_rule = _firmware_rule_json(rule)
    if len(firmware_rule) > FIRMWARE_RULE_MAX_JSON_LEN:
        raise ValueError(
            "rule JSON %d B exceeds firmware limit %d B (rule_id=%s)"
            % (
                len(firmware_rule),
                FIRMWARE_RULE_MAX_JSON_LEN,
                rule.get("rule_id", "?"),
            )
        )
    return len(firmware_rule)


def build_rule_set_payload(op: str, rule: dict[str, Any]) -> bytes:
    """构建统一信封的 rule_set 消息（rule 仅含固件必需字段）。"""
    validate_rule_fits_firmware(rule)

    envelope = {
        "proto": "1.0",
        "message_id": _new_message_id(),
        "type": "rule_set",
        "ts": datetime.now().isoformat(),
        "data": {
            "op": op,
            "rule": _firmware_rule(rule),
        },
    }
    return json.dumps(envelope, ensure_ascii=False, default=str).encode("utf-8")


async def publish_rule_set(
    gateway_id: str,
    op: str,
    rule: dict[str, Any],
    client: Optional[Any] = None,
) -> bool:
    """发布规则到指定网关。

    ``client`` 为 aiomqtt 客户端（通常传 ``mqtt_service.client``），
    便于测试注入；为 None 时从 ``app.services.mqtt`` 动态导入避免循环依赖。
    """
    rule_id = rule.get("rule_id") if isinstance(rule, dict) else None
    topic = gateway_rule_topic(
        settings.MQTT_TOPIC_PREFIX, gateway_id, rule_id
    )
    if topic is None:
        logger.error("无效的网关ID或规则ID: %s / %s", gateway_id, rule_id)
        return False

    if client is None:
        from app.services.mqtt import mqtt_service

        client = mqtt_service.client
    if client is None:
        logger.error("MQTT 客户端未连接，规则未下发: %s", gateway_id)
        return False

    try:
        payload = build_rule_set_payload(op, rule)
    except ValueError as exc:
        logger.error("规则未下发: %s op=%s: %s", gateway_id, op, exc)
        return False

    try:
        await client.publish(topic, payload, qos=1, retain=True)
        logger.info("规则已下发: %s op=%s rule=%s -> %s",
                    gateway_id, op, rule_id, topic)
        return True
    except Exception:
        logger.exception("规则下发失败: %s op=%s rule=%s",
                         gateway_id, op, rule_id)
        return False

