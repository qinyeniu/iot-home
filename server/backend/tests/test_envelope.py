"""统一信封解析测试。"""

import unittest
from datetime import datetime

from app.services.envelope import KNOWN_TYPES, parse_envelope, validate_message_id


class ParseEnvelopeTests(unittest.TestCase):
    def test_full_envelope(self):
        payload = {
            "proto": "1.0",
            "message_id": "gw-001-20261028-abc",
            "type": "alert",
            "ts": "2026-10-28T10:00:00.000+08:00",
            "data": {"alert_id": "gw-001-alert-0001", "level": "warn"},
        }
        msg_type, data, message_id, ts = parse_envelope(payload)
        self.assertEqual(msg_type, "alert")
        self.assertEqual(data["alert_id"], "gw-001-alert-0001")
        self.assertEqual(message_id, "gw-001-20261028-abc")
        self.assertIsNotNone(ts)
        self.assertEqual(ts.tzinfo, None)  # 已归一化为 naive

    def test_legacy_top_level_fields(self):
        payload = {"status": "online", "message_id": "old-1", "ts": "2026-10-28T00:00:00"}
        msg_type, data, message_id, ts = parse_envelope(payload, fallback_type="status")
        self.assertEqual(msg_type, "status")
        self.assertEqual(data["status"], "online")
        self.assertEqual(message_id, "old-1")
        self.assertIsNotNone(ts)

    def test_missing_type_uses_fallback(self):
        payload = {"data": {"on_off": 1}}
        msg_type, data, _, _ = parse_envelope(payload, fallback_type="telemetry")
        self.assertEqual(msg_type, "telemetry")
        self.assertEqual(data["on_off"], 1)

    def test_data_not_dict_falls_back_to_top_level(self):
        payload = {"type": "cmd", "data": "not-a-dict", "command": "on"}
        msg_type, data, _, _ = parse_envelope(payload)
        self.assertEqual(msg_type, "cmd")
        self.assertEqual(data["command"], "on")

    def test_invalid_ts_returns_none(self):
        payload = {"ts": "not-a-date", "data": {}}
        _, _, _, ts = parse_envelope(payload, fallback_type="status")
        self.assertIsNone(ts)

    def test_known_types(self):
        for t in ("telemetry", "cmd_ack", "alert", "discovery", "rule_ack"):
            self.assertIn(t, KNOWN_TYPES)


class ValidateMessageIdTests(unittest.TestCase):
    def test_valid(self):
        self.assertEqual(validate_message_id("gw-001-x"), "gw-001-x")

    def test_none_ok(self):
        self.assertIsNone(validate_message_id(None))

    def test_non_string(self):
        self.assertIsNone(validate_message_id(123))


if __name__ == "__main__":
    unittest.main()
