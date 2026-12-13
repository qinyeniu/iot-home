"""Helpers for MQTT topic and device identifier conventions."""

import re
from typing import Optional, Tuple

_RULE_ID_RE = re.compile(r"^[A-Za-z0-9_-]{1,80}$")


def split_device_id(device_id: str) -> Optional[Tuple[str, str]]:
    """Return ``(gateway_id, node_id)`` for a persisted device identifier.

    Current identifiers look like ``gw-001-zb-2b6a``. The legacy
    ``sensor-01`` form is retained for older local demos and maps to the
    single default gateway ``gw-001``.
    """
    if not isinstance(device_id, str) or not device_id:
        return None

    parts = device_id.split("-", 2)
    if len(parts) == 3 and parts[0] == "gw" and parts[1].isdigit() and parts[2]:
        gateway_id = f"{parts[0]}-{parts[1]}"
        node_id = parts[2]
        return gateway_id, node_id

    legacy = device_id.split("-", 1)
    if len(legacy) == 2 and legacy[0] in {"sensor", "switch", "combined"}:
        return "gw-001", device_id

    return None


def device_command_topic(topic_prefix: str, device_id: str) -> Optional[str]:
    """Build a gateway command topic, or return ``None`` for a bad ID."""
    target = split_device_id(device_id)
    if target is None:
        return None
    gateway_id, node_id = target
    return f"{topic_prefix}/{gateway_id}/nodes/{node_id}/cmd"


def gateway_rule_set_topic(topic_prefix: str, gateway_id: str) -> Optional[str]:
    """Build the legacy single ``rule/set`` topic for a gateway.

    Returns ``None`` when the gateway id does not follow the ``gw-{NNN}``
    convention. New publishes must use :func:`gateway_rule_topic`.
    """
    if not isinstance(gateway_id, str) or not gateway_id:
        return None
    parts = gateway_id.split("-")
    if len(parts) != 2 or parts[0] != "gw" or not parts[1].isdigit():
        return None
    return f"{topic_prefix}/{gateway_id}/rule/set"


def gateway_rule_topic(
    topic_prefix: str, gateway_id: str, rule_id: str
) -> Optional[str]:
    """Build the retained per-rule topic for one gateway rule.

    The rule id becomes one MQTT topic level, so only characters that are
    safe in a topic level are accepted.
    """
    base = gateway_rule_set_topic(topic_prefix, gateway_id)
    if base is None or not isinstance(rule_id, str) or not _RULE_ID_RE.fullmatch(
        rule_id
    ):
        return None
    return f"{base}/{rule_id}"


def gateway_rule_ack_topic(topic_prefix: str, gateway_id: str) -> Optional[str]:
    """Build the ``rule/ack`` topic for a gateway (gateway -> cloud)."""
    if not isinstance(gateway_id, str) or not gateway_id:
        return None
    parts = gateway_id.split("-")
    if len(parts) != 2 or parts[0] != "gw" or not parts[1].isdigit():
        return None
    return f"{topic_prefix}/{gateway_id}/rule/ack"
