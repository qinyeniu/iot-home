import unittest

from app.services.topics import (
    device_command_topic,
    gateway_rule_topic,
    split_device_id,
)


class TopicHelperTests(unittest.TestCase):
    def test_current_multipart_device_id(self):
        self.assertEqual(split_device_id("gw-001-zb-2b6a"), ("gw-001", "zb-2b6a"))
        self.assertEqual(
            device_command_topic("iot-home", "gw-001-combined-01"),
            "iot-home/gw-001/nodes/combined-01/cmd",
        )

    def test_legacy_device_id(self):
        self.assertEqual(split_device_id("sensor-01"), ("gw-001", "sensor-01"))
        self.assertEqual(split_device_id("switch-01"), ("gw-001", "switch-01"))
        self.assertEqual(
            split_device_id("combined-01"), ("gw-001", "combined-01")
        )
        self.assertEqual(
            device_command_topic("iot-home", "sensor-01"),
            "iot-home/gw-001/nodes/sensor-01/cmd",
        )

    def test_invalid_device_id(self):
        for bad in ("", "gw001", "only-one-piece"):
            with self.subTest(bad=bad):
                self.assertIsNone(split_device_id(bad))
                self.assertIsNone(device_command_topic("iot-home", bad))

    def test_gateway_rule_topic(self):
        self.assertEqual(
            gateway_rule_topic("iot-home", "gw-001", "gw-001-rule-0006"),
            "iot-home/gw-001/rule/set/gw-001-rule-0006",
        )

    def test_gateway_rule_topic_rejects_invalid_parts(self):
        for gateway_id in ("", "invalid", "gw-x"):
            with self.subTest(gateway_id=gateway_id):
                self.assertIsNone(
                    gateway_rule_topic("iot-home", gateway_id, "r-001")
                )
        for rule_id in ("", "a/b", "a+b", "a#b", "a b", "x" * 81):
            with self.subTest(rule_id=rule_id):
                self.assertIsNone(
                    gateway_rule_topic("iot-home", "gw-001", rule_id)
                )


if __name__ == "__main__":
    unittest.main()
