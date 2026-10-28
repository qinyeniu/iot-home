"""规则下发通道：配置变更后发布 MQTT ``rule/set`` 给网关。

协议文档 §5.5 rule_set：
    {"proto": "1.0", "message_id": "cloud-...", "type": "rule_set", "ts": "...",
     "data": {"op": "upsert", "rule": {...}}}

- QoS1：保证至少一次送达；
- retained：新订阅者（网关重连）立即拿到当前规则快照；
- op 枚举：upsert / delete / enable / disable。
"""

import json
import logging
import uuid
from datetime import datetime
from typing import Any, Optional

from app.config import settings
from app.services.topics import gateway_rule_set_topic

logger = logging.getLogger(__name__)

# 规则操作枚举
RULE_OP_UPSERT = "upsert"
RULE_OP_DELETE = "delete"
RULE_OP_ENABLE = "enable"
RULE_OP_DISABLE = "disable"


def _new_message_id() -> str:
    return f"cloud-{datetime.now().strftime('%Y%m%d')}-{uuid.uuid4().hex[:12]}"


def build_rule_set_payload(op: str, rule: dict[str, Any]) -> bytes:
    """构建统一信封的 rule_set 消息。"""
    envelope = {
        "proto": "1.0",
        "message_id": _new_message_id(),
        "type": "rule_set",
        "ts": datetime.now().isoformat(),
        "data": {
            "op": op,
            "rule": rule,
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
    topic = gateway_rule_set_topic(settings.MQTT_TOPIC_PREFIX, gateway_id)
    if topic is None:
        logger.error("无效的网关ID: %s", gateway_id)
        return False

    if client is None:
        from app.services.mqtt import mqtt_service

        client = mqtt_service.client
    if client is None:
        logger.error("MQTT 客户端未连接，规则未下发: %s", gateway_id)
        return False

    payload = build_rule_set_payload(op, rule)
    try:
        await client.publish(topic, payload, qos=1, retain=True)
        logger.info("规则已下发: %s op=%s rule=%s -> %s",
                    gateway_id, op, rule.get("rule_id", "?"), topic)
        return True
    except Exception:
        logger.exception("规则下发失败: %s op=%s rule=%s",
                         gateway_id, op, rule.get("rule_id", "?"))
        return False
