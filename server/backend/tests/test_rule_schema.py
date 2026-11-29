"""规则条件规范化单元测试。"""

import unittest

from app.services.rule_schema import (
    MAX_CONDITIONS_PER_GROUP,
    RuleSchemaError,
    normalize_action_payload,
    normalize_condition,
    normalize_conditions,
    normalize_node_id,
)


def _metric(**overrides):
    condition = {
        "type": "metric",
        "device": "zb-941c",
        "metric": "temperature",
        "operator": "gt",
        "value": 30,
    }
    condition.update(overrides)
    return condition


class NormalizeConditionTests(unittest.TestCase):
    def test_non_object_condition_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(1)

    def test_unsupported_condition_type_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition({"type": "time_window"})

    def test_device_status_is_accepted(self):
        result = normalize_condition(
            {"type": "device_status", "device": "zb-941c"}
        )
        self.assertEqual(result["type"], "device_status")
        self.assertEqual(result["device"], "zb-941c")

    def test_invalid_device_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(device="gw-001"))

    def test_missing_metric_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(metric=None))

    def test_unknown_metric_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(metric="bogus"))

    def test_non_string_operator_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(operator=1))

    def test_unknown_operator_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(operator="~"))

    def test_bool_value_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(value=True))

    def test_string_value_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_condition(_metric(value="30"))

    def test_missing_operator_defaults_to_eq(self):
        condition = _metric()
        condition.pop("operator")
        self.assertEqual(normalize_condition(condition)["operator"], "eq")

    def test_metric_and_operator_are_case_normalized(self):
        result = normalize_condition(
            _metric(metric=" Temp ", operator="GE")
        )
        self.assertEqual(result["metric"], "temperature")
        self.assertEqual(result["operator"], "ge")

    def test_full_device_id_is_normalized(self):
        result = normalize_condition(_metric(device="gw-001-zb-941C"))
        self.assertEqual(result["device"], "zb-941c")

    def test_node_id_helper_accepts_both_forms(self):
        self.assertEqual(normalize_node_id("zb-941C"), "zb-941c")
        self.assertEqual(normalize_node_id("gw-001-zb-9F70"), "zb-9f70")

    def test_node_id_helper_rejects_malformed_values(self):
        for value in ("gw-001", "zb-9f7", "xzb-941c", "zb-941cx", None):
            with self.assertRaises(RuleSchemaError):
                normalize_node_id(value)

    def test_metric_aliases(self):
        aliases = {
            "temp": "temperature",
            "hum": "humidity",
            "eco2_ppm": "eco2",
            "tvoc_ppb": "tvoc",
            "radar": "radar_presence",
            "onoff": "on_off",
        }
        for alias, canonical in aliases.items():
            with self.subTest(alias=alias):
                result = normalize_condition(_metric(metric=alias))
                self.assertEqual(result["metric"], canonical)

    def test_operator_aliases(self):
        aliases = {
            "==": "eq",
            "=": "eq",
            "!=": "ne",
            "<>": "ne",
            ">": "gt",
            ">=": "ge",
            "<": "lt",
            "<=": "le",
        }
        for alias, canonical in aliases.items():
            with self.subTest(alias=alias):
                result = normalize_condition(_metric(operator=alias))
                self.assertEqual(result["operator"], canonical)


class NormalizeConditionsTests(unittest.TestCase):
    def test_non_object_conditions_are_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_conditions([])

    def test_missing_groups_are_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_conditions({"all": None, "any": None})

    def test_both_groups_are_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_conditions(
                {"all": [_metric()], "any": [_metric()]}
            )

    def test_empty_group_is_rejected(self):
        with self.assertRaises(RuleSchemaError):
            normalize_conditions({"all": []})

    def test_too_many_conditions_are_rejected(self):
        group = [_metric() for _ in range(MAX_CONDITIONS_PER_GROUP + 1)]
        with self.assertRaises(RuleSchemaError):
            normalize_conditions({"all": group})

    def test_any_group_is_normalized(self):
        result = normalize_conditions({"any": [_metric(metric="hum")]})
        self.assertEqual(set(result), {"any"})
        self.assertEqual(result["any"][0]["metric"], "humidity")


class NormalizeActionPayloadTests(unittest.TestCase):
    def test_missing_payload_is_treated_as_empty_object(self):
        self.assertEqual(normalize_action_payload("on", None), {})
        with self.assertRaises(RuleSchemaError):
            normalize_action_payload("buzzer", None)

    def test_non_object_payload_is_rejected(self):
        for command in ("on", "relay"):
            with self.subTest(command=command):
                with self.assertRaises(RuleSchemaError):
                    normalize_action_payload(command, [1])

    def test_non_actuator_command_ignores_payload_fields(self):
        self.assertEqual(normalize_action_payload("on", {}), {})
        self.assertEqual(
            normalize_action_payload("toggle", {"anything": 1}),
            {"anything": 1},
        )

    def test_relay_accepts_numeric_value(self):
        self.assertEqual(
            normalize_action_payload("relay", {"value": 1}), {"value": 1}
        )
        self.assertEqual(
            normalize_action_payload("relay", {"value": 0}), {"value": 0}
        )

    def test_relay_accepts_state_string(self):
        self.assertEqual(
            normalize_action_payload("relay", {"state": "on"}),
            {"state": "on"},
        )
        self.assertEqual(
            normalize_action_payload("relay", {"state": "off"}),
            {"state": "off"},
        )

    def test_relay_rejects_out_of_range_value(self):
        for value in (2, -1, True, 1.5, "1"):
            with self.subTest(value=value):
                with self.assertRaises(RuleSchemaError):
                    normalize_action_payload("relay", {"value": value})

    def test_relay_rejects_unknown_state(self):
        with self.assertRaises(RuleSchemaError):
            normalize_action_payload("relay", {"state": "maybe"})

    def test_relay_falls_back_to_valid_state(self):
        self.assertEqual(
            normalize_action_payload(
                "relay", {"value": 2, "state": "on"}
            ),
            {"value": 2, "state": "on"},
        )

    def test_buzzer_requires_zero_or_one(self):
        self.assertEqual(
            normalize_action_payload("buzzer", {"value": 1}), {"value": 1}
        )
        for payload in ({}, {"value": 2}, {"value": "on"}):
            with self.subTest(payload=payload):
                with self.assertRaises(RuleSchemaError):
                    normalize_action_payload("buzzer", payload)

    def test_fan_mode_range(self):
        for mode in (0, 1, 2):
            with self.subTest(mode=mode):
                self.assertEqual(
                    normalize_action_payload("fan", {"mode": mode}),
                    {"mode": mode},
                )
        for payload in ({}, {"mode": 3}, {"mode": -1}, {"mode": 1.5}):
            with self.subTest(payload=payload):
                with self.assertRaises(RuleSchemaError):
                    normalize_action_payload("fan", payload)

    def test_servo_pulse_range_and_integer(self):
        for pulse in (500, 1500, 2500):
            with self.subTest(pulse=pulse):
                self.assertEqual(
                    normalize_action_payload(
                        "servo", {"pulse_us": pulse}
                    ),
                    {"pulse_us": pulse},
                )
        for payload in (
            {},
            {"pulse_us": 499},
            {"pulse_us": 2501},
            {"pulse_us": 1500.5},
            {"pulse_us": True},
        ):
            with self.subTest(payload=payload):
                with self.assertRaises(RuleSchemaError):
                    normalize_action_payload("servo", payload)

    def test_ws2812_accepts_rgb_integer(self):
        self.assertEqual(
            normalize_action_payload("ws2812", {"rgb": 0x123456}),
            {"rgb": 0x123456},
        )
        self.assertEqual(
            normalize_action_payload("ws2812", {"rgb": 0}), {"rgb": 0}
        )

    def test_ws2812_accepts_three_channels(self):
        payload = {"r": 255, "g": 128, "b": 0}
        self.assertEqual(
            normalize_action_payload("ws2812", payload), payload
        )

    def test_ws2812_rejects_invalid_values(self):
        for payload in (
            {},
            {"rgb": 0x1000000},
            {"rgb": -1},
            {"rgb": 1.5},
            {"r": 255, "g": 255},
            {"r": 256, "g": 0, "b": 0},
            {"r": 0, "g": -1, "b": 0},
            {"r": True, "g": 0, "b": 0},
        ):
            with self.subTest(payload=payload):
                with self.assertRaises(RuleSchemaError):
                    normalize_action_payload("ws2812", payload)


if __name__ == "__main__":
    unittest.main()
