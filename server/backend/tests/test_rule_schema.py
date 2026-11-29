"""规则条件规范化单元测试。"""

import unittest

from app.services.rule_schema import (
    MAX_CONDITIONS_PER_GROUP,
    RuleSchemaError,
    normalize_condition,
    normalize_conditions,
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


if __name__ == "__main__":
    unittest.main()
