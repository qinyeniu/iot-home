"""LD2410C radar 嵌套对象展开逻辑测试（无需数据库）。"""

import unittest

from app.services.mqtt import flatten_radar_metrics


class RadarFlattenTests(unittest.TestCase):
    def test_full_radar_object(self):
        data = {
            "temperature": 25.0,
            "radar": {
                "state": 2,
                "move_cm": 170,
                "move_e": 142,
                "static_cm": 0,
                "static_e": 142,
                "detect_cm": 4608,
            },
        }
        flatten_radar_metrics(data)
        self.assertEqual(data["radar_state"], 2)
        self.assertEqual(data["radar_move_cm"], 170)
        self.assertEqual(data["radar_move_e"], 142)
        self.assertEqual(data["radar_static_cm"], 0)
        self.assertEqual(data["radar_static_e"], 142)
        self.assertEqual(data["radar_detect_cm"], 4608)
        self.assertEqual(data["temperature"], 25.0)
        # 原始嵌套对象保留
        self.assertIn("radar", data)

    def test_no_radar(self):
        data = {"temperature": 25.0}
        flatten_radar_metrics(data)
        self.assertEqual(data, {"temperature": 25.0})

    def test_radar_not_dict(self):
        data = {"radar": 123}
        flatten_radar_metrics(data)
        self.assertEqual(data, {"radar": 123})

    def test_ignores_non_numeric(self):
        data = {"radar": {"state": 2, "bad": "x", "neg": -1}}
        flatten_radar_metrics(data)
        self.assertEqual(data["radar_state"], 2)
        self.assertNotIn("radar_bad", data)
        # 负数也允许（未来扩展），但 bool 不允许
        self.assertIn("radar_neg", data)

    def test_ignores_bool(self):
        data = {"radar": {"state": True}}
        flatten_radar_metrics(data)
        self.assertNotIn("radar_state", data)


if __name__ == "__main__":
    unittest.main()