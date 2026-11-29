"""规则下发载荷测试：字段裁剪与固件 512 B 缓冲区约束。"""

import json
import unittest
from unittest import mock

from app.services.rule_dispatch import (
    FIRMWARE_RULE_FIELDS,
    build_rule_set_payload,
    publish_rule_set,
)

FIRMWARE_MAX_JSON_LEN = 512


def _rule(action_count: int = 1) -> dict:
    return {
        "rule_id": "r-001",
        "version": 1,
        "enabled": True,
        "priority": 0,
        "scope": "gateway",
        "target": "zb-941c",
        "name": "高温开风扇",
        "created_at": "2026-11-29T00:00:00",
        "updated_at": "2026-11-29T00:00:00",
        "conditions": {
            "all": [
                {
                    "type": "metric",
                    "device": "zb-941c",
                    "metric": "temp",
                    "operator": ">",
                    "value": 30,
                }
            ]
        },
        "actions": [
            {
                "type": "command",
                "device": "zb-9f70",
                "command": "on",
                "payload": {},
            }
            for _ in range(action_count)
        ],
    }


def _firmware_json_len(rule: dict) -> int:
    trimmed = {k: rule[k] for k in FIRMWARE_RULE_FIELDS if k in rule}
    return len(
        json.dumps(trimmed, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    )


class BuildRuleSetPayloadTests(unittest.TestCase):
    def test_strips_fields_not_used_by_firmware(self):
        payload = json.loads(build_rule_set_payload("upsert", _rule()))
        sent = payload["data"]["rule"]

        self.assertEqual(set(sent), set(FIRMWARE_RULE_FIELDS))
        self.assertNotIn("name", sent)
        self.assertNotIn("created_at", sent)

    def test_four_action_rule_is_within_firmware_limit(self):
        rule = _rule(action_count=4)
        self.assertLessEqual(_firmware_json_len(rule), FIRMWARE_MAX_JSON_LEN)

        build_rule_set_payload("upsert", rule)

    def test_oversized_rule_is_rejected(self):
        rule = _rule(action_count=8)
        self.assertGreater(_firmware_json_len(rule), FIRMWARE_MAX_JSON_LEN)

        with self.assertRaises(ValueError):
            build_rule_set_payload("upsert", rule)

    def test_normalizes_condition_aliases(self):
        payload = json.loads(build_rule_set_payload("upsert", _rule()))
        condition = payload["data"]["rule"]["conditions"]["all"][0]

        self.assertEqual(condition["metric"], "temperature")
        self.assertEqual(condition["operator"], "gt")


class PublishRuleSetTests(unittest.IsolatedAsyncioTestCase):
    async def test_oversized_rule_is_not_published(self):
        client = mock.AsyncMock()

        published = await publish_rule_set(
            "gw-001", "upsert", _rule(action_count=8), client=client
        )

        self.assertFalse(published)
        client.publish.assert_not_awaited()
