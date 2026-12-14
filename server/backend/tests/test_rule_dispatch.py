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

    def test_null_fields_are_stripped_for_delay_chain(self):
        rule = _rule()
        rule["rule_id"] = "gw-001-rule-0006"
        rule["target"] = "gw-001"
        rule["priority"] = 10
        rule["conditions"]["all"][0].update(
            {
                "start": None,
                "end": None,
                "timezone": None,
                "duration_sec": None,
            }
        )
        rule["actions"] = [
            {
                "type": "command",
                "device": "zb-9f70",
                "command": "on",
                "payload": {},
                "delay_ms": None,
            },
            {
                "type": "delay",
                "device": None,
                "command": None,
                "payload": {},
                "delay_ms": 60000,
            },
            {
                "type": "command",
                "device": "zb-9f70",
                "command": "off",
                "payload": {},
                "delay_ms": None,
            },
        ]
        self.assertGreater(_firmware_json_len(rule), FIRMWARE_MAX_JSON_LEN)

        payload = json.loads(build_rule_set_payload("upsert", rule))
        sent = payload["data"]["rule"]
        serialized = json.dumps(
            sent, ensure_ascii=False, separators=(",", ":")
        ).encode("utf-8")

        self.assertLessEqual(len(serialized), FIRMWARE_MAX_JSON_LEN)
        self.assertNotIn("null", serialized.decode("utf-8"))
        self.assertEqual(sent["actions"][1]["delay_ms"], 60000)

    def test_historical_invalid_conditions_are_passed_through(self):
        rule = _rule()
        rule["conditions"] = {"all": []}

        payload = json.loads(build_rule_set_payload("upsert", rule))

        self.assertEqual(
            payload["data"]["rule"]["conditions"], {"all": []}
        )


class PublishRuleSetTests(unittest.IsolatedAsyncioTestCase):
    async def test_oversized_rule_is_not_published(self):
        client = mock.AsyncMock()

        published = await publish_rule_set(
            "gw-001", "upsert", _rule(action_count=8), client=client
        )

        self.assertFalse(published)
        client.publish.assert_not_awaited()

    async def test_invalid_gateway_id_is_not_published(self):
        client = mock.AsyncMock()

        published = await publish_rule_set(
            "invalid", "upsert", _rule(), client=client
        )

        self.assertFalse(published)
        client.publish.assert_not_awaited()

    async def test_missing_client_is_not_published(self):
        with mock.patch(
            "app.services.mqtt.mqtt_service.client", None
        ):
            published = await publish_rule_set(
                "gw-001", "upsert", _rule()
            )

        self.assertFalse(published)

    async def test_publish_exception_returns_false(self):
        client = mock.AsyncMock()
        client.publish.side_effect = RuntimeError("mqtt down")

        published = await publish_rule_set(
            "gw-001", "upsert", _rule(), client=client
        )

        self.assertFalse(published)

    async def test_publish_uses_qos1_and_retain(self):
        client = mock.AsyncMock()

        published = await publish_rule_set(
            "gw-001", "upsert", _rule(), client=client
        )

        self.assertTrue(published)
        client.publish.assert_awaited_once()
        args, kwargs = client.publish.call_args
        self.assertEqual(args[0], "iot-home/gw-001/rule/set/r-001")
        self.assertEqual(kwargs["qos"], 1)
        self.assertTrue(kwargs["retain"])

    async def test_delete_publishes_retained_tombstone_on_rule_topic(self):
        client = mock.AsyncMock()

        published = await publish_rule_set(
            "gw-001", "delete", _rule(), client=client
        )

        self.assertTrue(published)
        args, kwargs = client.publish.call_args
        self.assertEqual(args[0], "iot-home/gw-001/rule/set/r-001")
        self.assertTrue(kwargs["retain"])
        payload = json.loads(args[1])
        self.assertEqual(payload["data"]["op"], "delete")
        self.assertEqual(payload["data"]["rule"]["rule_id"], "r-001")

    async def test_invalid_rule_id_is_not_published(self):
        for bad_rule_id in ("", "a/b", "a+b", "a#b", "a b", "x" * 81):
            with self.subTest(rule_id=bad_rule_id):
                rule = _rule()
                rule["rule_id"] = bad_rule_id
                client = mock.AsyncMock()

                published = await publish_rule_set(
                    "gw-001", "upsert", rule, client=client
                )

                self.assertFalse(published)
                client.publish.assert_not_awaited()
