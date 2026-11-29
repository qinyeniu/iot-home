"""统一通讯协议 v1.0 信封解析。

协议文档：docs/IOT_SYSTEM_ARCHITECTURE_2026-10-28.md §5.3

统一信封：
    {"proto": "1.0", "message_id": "...", "type": "...", "ts": "...", "data": {...}}

兼容策略：
- 新格式（type + data）优先；
- 旧固件/旧消息使用顶层字段（如 {"status": "online"}、{"command": "on"}），
  此时 type 由调用方从 topic 推断，本模块只负责把 payload 归一化为
  ``(type, data, message_id, ts)``。
"""

import logging
from datetime import datetime
from typing import Any, Optional, Tuple

logger = logging.getLogger(__name__)

# 协议版本常量（当前 v1.0）
PROTOCOL_VERSION = "1.0"

# 已知消息类型枚举（§5.4）。未知 type 不应视为坏消息，而是按兼容策略忽略。
KNOWN_TYPES = frozenset({
    "telemetry",
    "status",
    "cmd",
    "cmd_ack",
    "rule_set",
    "rule_get",
    "rule_list",
    "rule_ack",
    "rule_event",
    "alert",
    "config_set",
    "config_ack",
    "discovery",
    "ota_notify",
    "ota_progress",
})


def parse_envelope(
    payload: dict[str, Any],
    fallback_type: Optional[str] = None,
) -> Tuple[Optional[str], dict[str, Any], Optional[str], Optional[datetime]]:
    """解析统一信封，兼容旧顶层字段消息。

    返回 ``(type, data, message_id, ts)``：
    - type：信封内的 ``type``，缺失时用 ``fallback_type``（可能为 None）；
    - data：信封内的 ``data``（必须是 dict）；旧消息没有 ``data`` 时返回
      去掉信封保留字段后的顶层字段副本；
    - message_id：信封或顶层的 ``message_id``；
    - ts：信封或顶层的 ``ts``，解析失败返回 None（调用方决定是否报错）。
    """
    if not isinstance(payload, dict):
        return None, {}, None, None

    # 信封字段
    env_type = payload.get("type")
    env_data = payload.get("data")
    message_id = payload.get("message_id")
    ts_raw = payload.get("ts")

    # data 必须是对象；若缺失（旧消息），把顶层字段除信封保留字段外作为 data。
    data: dict[str, Any]
    if isinstance(env_data, dict):
        data = env_data
    else:
        data = {
            key: value
            for key, value in payload.items()
            if key not in {"proto", "message_id", "type", "ts", "seq"}
        }

    # type 归一化
    msg_type: Optional[str]
    if isinstance(env_type, str) and env_type:
        msg_type = env_type
    else:
        msg_type = fallback_type

    # ts 解析（ISO8601，允许带时区；失败返回 None）
    ts: Optional[datetime] = None
    if isinstance(ts_raw, str) and ts_raw:
        try:
            ts = datetime.fromisoformat(ts_raw)
            if ts.tzinfo is not None:
                ts = ts.astimezone().replace(tzinfo=None)
        except (TypeError, ValueError):
            logger.warning("信封 ts 解析失败: %r", ts_raw)
            ts = None

    return msg_type, data, message_id, ts


def validate_message_id(message_id: Any) -> Optional[str]:
    """校验 message_id；None 表示旧消息缺省（允许），非法则返回 None 并告警。"""
    if message_id is None:
        return None
    if isinstance(message_id, str) and message_id:
        return message_id
    logger.warning("忽略非法 message_id: %r", message_id)
    return None
