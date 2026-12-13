"""执行器能力目录测试。"""

import unittest

from app.services.actuator_capabilities import (
    actuator_for_command,
    build_actuator_capabilities,
)


class ActuatorCapabilitiesTests(unittest.TestCase):
    def test_all_rule_commands_map_to_an_actuator(self):
        expected = {
            "on": "relay",
            "off": "relay",
            "toggle": "relay",
            "relay": "relay",
            "buzzer": "buzzer",
            "fan": "fan",
            "servo": "servo",
            "ws2812": "ws2812",
        }
        self.assertEqual(
            {command: actuator_for_command(command) for command in expected},
            expected,
        )
        self.assertIsNone(actuator_for_command("unknown"))

    def test_catalog_declares_confirmation_semantics(self):
        caps = build_actuator_capabilities([], [])

        self.assertEqual(
            set(caps),
            {"relay", "buzzer", "fan", "servo", "ws2812"},
        )
        self.assertEqual(caps["relay"]["confirmation"], "physical")
        for name in ("buzzer", "fan", "servo", "ws2812"):
            self.assertEqual(caps[name]["confirmation"], "accepted")
            self.assertFalse(caps[name]["supported"])

    def test_relay_is_supported_by_on_off_metric(self):
        caps = build_actuator_capabilities(
            ["temperature", "on_off"],
            [],
        )

        self.assertTrue(caps["relay"]["supported"])
        self.assertEqual(caps["relay"]["evidence"], ["on_off"])
        self.assertFalse(caps["fan"]["supported"])

    def test_aux_actuators_require_accepted_command_evidence(self):
        caps = build_actuator_capabilities(
            [],
            ["fan", "fan", "buzzer", "unknown"],
        )

        self.assertTrue(caps["fan"]["supported"])
        self.assertEqual(caps["fan"]["evidence"], ["fan"])
        self.assertTrue(caps["buzzer"]["supported"])
        self.assertFalse(caps["ws2812"]["supported"])

    def test_servo_contract_has_bounds_and_safe_default(self):
        caps = build_actuator_capabilities([], [])
        pulse = caps["servo"]["params"]["pulse_us"]

        self.assertEqual(pulse["min"], 500)
        self.assertEqual(pulse["max"], 2500)
        self.assertEqual(pulse["safe"], 1500)


if __name__ == "__main__":
    unittest.main()
