"""规则 REST API 测试（使用 sqlite 内存 + mock MQTT 下发）。"""

import unittest
from datetime import datetime
from unittest import mock

import httpx
from fastapi import FastAPI
from sqlalchemy.ext.asyncio import AsyncSession, async_sessionmaker, create_async_engine
from sqlalchemy.pool import StaticPool

from app.models.database import Base, Command, Device, Metric
from app.models.session import get_session
from app.routers.rules import router as rules_router
import app.routers.rules as rules_module


def make_app():
    app = FastAPI()
    app.include_router(rules_router)
    return app


class RulesApiTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

        async with self.factory() as session:
            for node_id in ("zb-2b6a", "zb-82cb", "zb-941c", "zb-9f70"):
                session.add(
                    Device(
                        id=f"gw-001-{node_id}",
                        name=node_id,
                        type="sensor",
                        parent_id="gw-001",
                    )
                )
            now = datetime.now()
            session.add(
                Metric(
                    device_id="gw-001-zb-2b6a",
                    metric="on_off",
                    value=0.0,
                    ts=now,
                    received_at=now,
                )
            )
            await session.commit()

        self.app = make_app()

        async def override_session():
            async with AsyncSession(self.engine) as session:
                yield session

        self.app.dependency_overrides[get_session] = override_session

        # mock MQTT 下发，避免真实连接
        self.publish_patch = mock.patch.object(
            rules_module, "publish_rule_set", new=mock.AsyncMock(return_value=True)
        )
        self.publish_patch.start()

        transport = httpx.ASGITransport(app=self.app)
        self.client = httpx.AsyncClient(
            transport=transport, base_url="http://test"
        )

    async def asyncTearDown(self):
        await self.client.aclose()
        self.publish_patch.stop()
        await self.engine.dispose()

    def _rule_payload(self, **overrides):
        payload = {
            "gateway_id": "gw-001",
            "name": "客厅无人关灯",
            "priority": 100,
            "scope": "gateway",
            "target": "gw-001",
            "conditions": {
                "all": [
                    {
                        "type": "metric",
                        "device": "zb-82cb",
                        "metric": "radar_presence",
                        "operator": "eq",
                        "value": 0,
                        "duration_sec": 300,
                    }
                ]
            },
            "actions": [
                {
                    "type": "command",
                    "device": "zb-2b6a",
                    "command": "off",
                    "payload": {},
                }
            ],
            "enabled": True,
        }
        payload.update(overrides)
        return payload

    async def _accept_command(self, device_id: str, command: str):
        async with self.factory() as session:
            session.add(
                Command(
                    device_id=device_id,
                    command=command,
                    status="acknowledged",
                    accepted_at=datetime.now(),
                )
            )
            await session.commit()

    async def test_create_rule(self):
        resp = await self.client.post("/api/rules", json=self._rule_payload())
        self.assertEqual(resp.status_code, 201, resp.text)
        data = resp.json()
        self.assertEqual(data["rule_id"], "gw-001-rule-0001")
        self.assertEqual(data["version"], 1)
        self.assertEqual(data["enabled"], True)
        self.assertEqual(data["priority"], 100)
        self.assertTrue(data["mqtt_published"])

    async def test_create_second_rule_increments_id(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.post("/api/rules", json=self._rule_payload(name="规则2"))
        self.assertEqual(resp.status_code, 201)
        self.assertEqual(resp.json()["rule_id"], "gw-001-rule-0002")

    async def test_list_rules(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.get("/api/rules")
        self.assertEqual(resp.status_code, 200)
        self.assertEqual(len(resp.json()), 1)
        self.assertEqual(resp.json()[0]["rule_id"], "gw-001-rule-0001")

    async def test_get_rule_404(self):
        resp = await self.client.get("/api/rules/no-such-rule")
        self.assertEqual(resp.status_code, 404)

    async def test_update_rule_increments_version(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={"name": "改名", "priority": 200},
        )
        self.assertEqual(resp.status_code, 200)
        data = resp.json()
        self.assertEqual(data["version"], 2)
        self.assertEqual(data["name"], "改名")
        self.assertEqual(data["priority"], 200)
        self.assertTrue(data["mqtt_published"])

    async def test_delete_rule_soft_delete(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.delete("/api/rules/gw-001-rule-0001")
        self.assertEqual(resp.status_code, 200)
        self.assertTrue(resp.json()["mqtt_published"])
        # 列表默认排除已删除
        resp = await self.client.get("/api/rules")
        self.assertEqual(len(resp.json()), 0)
        # 包含已删除
        resp = await self.client.get("/api/rules?include_deleted=true")
        self.assertEqual(len(resp.json()), 1)

    async def test_enable_disable(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.post("/api/rules/gw-001-rule-0001/disable")
        self.assertEqual(resp.status_code, 200)
        self.assertFalse(resp.json()["enabled"])
        self.assertEqual(resp.json()["version"], 2)
        resp = await self.client.post("/api/rules/gw-001-rule-0001/enable")
        self.assertEqual(resp.status_code, 200)
        self.assertTrue(resp.json()["enabled"])
        self.assertEqual(resp.json()["version"], 3)

    def _oversize_actions(self, count: int = 8) -> list[dict]:
        return [
            {
                "type": "command",
                "device": "zb-2b6a",
                "command": "off",
                "payload": {},
            }
            for _ in range(count)
        ]

    async def test_create_rule_rejects_oversize_payload(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(actions=self._oversize_actions()),
        )

        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("512", resp.text)
        resp = await self.client.get("/api/rules?include_deleted=true")
        self.assertEqual(resp.json(), [])
        rules_module.publish_rule_set.assert_not_awaited()

    async def test_update_rule_rejects_oversize_payload(self):
        created = await self.client.post("/api/rules", json=self._rule_payload())
        self.assertEqual(created.status_code, 201, created.text)

        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={"actions": self._oversize_actions()},
        )

        self.assertEqual(resp.status_code, 422, resp.text)
        resp = await self.client.get("/api/rules/gw-001-rule-0001")
        data = resp.json()
        self.assertEqual(data["version"], 1)
        self.assertEqual(len(data["actions"]), 1)

    async def test_create_rule_rejects_command_without_device(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[{"type": "command", "command": "off"}]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_rejects_invalid_device(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "gw-001",
                        "command": "off",
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_rejects_unknown_action_device(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-ffff",
                        "command": "on",
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("不存在", resp.json()["detail"])
        rules_module.publish_rule_set.assert_not_awaited()

    async def test_create_rule_rejects_switch_action_for_sensor_only_device(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-82cb",
                        "command": "off",
                        "payload": {},
                    }
                ]
            ),
        )

        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("不具备开关能力", resp.json()["detail"])
        rules_module.publish_rule_set.assert_not_awaited()

    async def test_update_rule_rejects_switch_action_for_sensor_only_device(self):
        created = await self.client.post("/api/rules", json=self._rule_payload())
        self.assertEqual(created.status_code, 201, created.text)

        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={
                "actions": [
                    {
                        "type": "command",
                        "device": "zb-82cb",
                        "command": "on",
                        "payload": {},
                    }
                ]
            },
        )

        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("不具备开关能力", resp.json()["detail"])
        current = await self.client.get("/api/rules/gw-001-rule-0001")
        self.assertEqual(current.json()["version"], 1)

    async def test_create_rule_rejects_other_gateway_full_device_id(self):
        async with self.factory() as session:
            session.add(
                Device(
                    id="gw-002-zb-9f70",
                    name="zb-9f70",
                    type="sensor",
                    parent_id="gw-002",
                )
            )
            await session.commit()

        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "gw-002-zb-9f70",
                        "command": "on",
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("gw-001", resp.json()["detail"])

    async def test_create_rule_rejects_unsupported_command(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "explode",
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("command", resp.json()["detail"])

    async def test_create_rule_rejects_other_gateway_condition_device(self):
        async with self.factory() as session:
            session.add(
                Device(
                    id="gw-002-zb-82cb",
                    name="zb-82cb",
                    type="sensor",
                    parent_id="gw-002",
                )
            )
            await session.commit()

        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                conditions={
                    "all": [
                        {
                            "type": "metric",
                            "device": "gw-002-zb-82cb",
                            "metric": "temperature",
                            "operator": "gt",
                            "value": 30,
                        }
                    ]
                }
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("gw-001", resp.json()["detail"])

    async def test_create_rule_rejects_unknown_condition_device(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                conditions={
                    "all": [
                        {
                            "type": "metric",
                            "device": "zb-ffff",
                            "metric": "temperature",
                            "operator": "gt",
                            "value": 30,
                        }
                    ]
                }
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("不存在", resp.json()["detail"])
        rules_module.publish_rule_set.assert_not_awaited()

    async def test_create_rule_normalizes_full_device_ids(self):
        await self._accept_command("gw-001-zb-9f70", "buzzer")
        payload = self._rule_payload(
            conditions={
                "all": [
                    {
                        "type": "metric",
                        "device": "gw-001-zb-941C",
                        "metric": "temperature",
                        "operator": "gt",
                        "value": 30,
                    }
                ]
            },
            actions=[
                {
                    "type": "command",
                    "device": "gw-001-zb-9F70",
                    "command": "buzzer",
                    "payload": {"value": 0},
                }
            ],
        )
        resp = await self.client.post("/api/rules", json=payload)
        self.assertEqual(resp.status_code, 201, resp.text)
        data = resp.json()
        self.assertEqual(data["conditions"]["all"][0]["device"], "zb-941c")
        self.assertEqual(data["actions"][0]["device"], "zb-9f70")

    async def test_update_rule_normalizes_full_device_ids(self):
        await self._accept_command("gw-001-zb-9f70", "buzzer")
        created = await self.client.post("/api/rules", json=self._rule_payload())
        self.assertEqual(created.status_code, 201, created.text)
        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={
                "actions": [
                    {
                        "type": "command",
                        "device": "gw-001-zb-9F70",
                        "command": "buzzer",
                        "payload": {"value": 0},
                    }
                ]
            },
        )
        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(resp.json()["actions"][0]["device"], "zb-9f70")

    async def test_create_rule_rejects_command_without_name(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {"type": "command", "device": "zb-2b6a"}
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_rejects_unknown_action_type(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[{"type": "webhook", "url": "http://example"}]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_accepts_delay_action_in_range(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "on",
                        "payload": {},
                    },
                    {"type": "delay", "delay_ms": 60000},
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "off",
                        "payload": {},
                    },
                ]
            ),
        )
        self.assertEqual(resp.status_code, 201, resp.text)

    async def test_create_rule_rejects_invalid_delay_ms(self):
        for bad_delay in (0, -1, 86400001, 1.5, "60000", True):
            with self.subTest(delay_ms=bad_delay):
                resp = await self.client.post(
                    "/api/rules",
                    json=self._rule_payload(
                        actions=[
                            {"type": "delay", "delay_ms": bad_delay},
                            {
                                "type": "command",
                                "device": "zb-2b6a",
                                "command": "off",
                                "payload": {},
                            },
                        ]
                    ),
                )
                self.assertEqual(resp.status_code, 422, resp.text)
                self.assertIn("delay_ms", resp.text)

    async def test_create_rule_accepts_alert_action(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "alert",
                        "level": "warn",
                        "message": "温度过高",
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 201, resp.text)

    async def test_create_rule_accepts_nodeb_relay_action(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "relay",
                        "payload": {"value": 1},
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 201, resp.text)

    async def test_create_rule_rejects_fan_without_capability_evidence(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "fan",
                        "payload": {"mode": 1},
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("fan", resp.text)

    async def test_create_rule_accepts_fan_with_capability_evidence(self):
        await self._accept_command("gw-001-zb-2b6a", "fan")

        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "fan",
                        "payload": {"mode": 1},
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 201, resp.text)

    async def test_create_rule_rejects_ws2812_without_capability(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "ws2812",
                        "payload": {"rgb": 0xFF0000},
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("ws2812", resp.text)

    async def test_create_rule_rejects_invalid_nodeb_payload(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                actions=[
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "fan",
                        "payload": {"mode": 3},
                    }
                ]
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("mode", resp.json()["detail"])

    async def test_update_rule_rejects_invalid_nodeb_payload(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={
                "actions": [
                    {
                        "type": "command",
                        "device": "zb-2b6a",
                        "command": "servo",
                        "payload": {"pulse_us": 3000},
                    }
                ]
            },
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        resp = await self.client.get("/api/rules/gw-001-rule-0001")
        self.assertEqual(resp.json()["version"], 1)

    async def test_update_rule_rejects_invalid_action(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={"actions": [{"type": "command", "device": "bad"}]},
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        resp = await self.client.get("/api/rules/gw-001-rule-0001")
        self.assertEqual(resp.json()["version"], 1)

    async def test_create_rule_normalizes_condition_aliases(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                conditions={
                    "all": [
                        {
                            "type": "metric",
                            "device": "zb-82cb",
                            "metric": "temp",
                            "operator": ">",
                            "value": 30,
                        }
                    ]
                }
            ),
        )
        self.assertEqual(resp.status_code, 201, resp.text)
        condition = resp.json()["conditions"]["all"][0]
        self.assertEqual(condition["metric"], "temperature")
        self.assertEqual(condition["operator"], "gt")

    async def test_create_rule_rejects_empty_conditions(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(conditions={"all": []}),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_rejects_both_condition_groups(self):
        condition = {
            "type": "metric",
            "device": "zb-82cb",
            "metric": "radar_presence",
            "operator": "eq",
            "value": 0,
        }
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                conditions={"all": [condition], "any": [condition]}
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_rejects_unknown_metric(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                conditions={
                    "all": [
                        {
                            "type": "metric",
                            "device": "zb-82cb",
                            "metric": "bogus",
                            "operator": "eq",
                            "value": 1,
                        }
                    ]
                }
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_create_rule_rejects_invalid_operator(self):
        resp = await self.client.post(
            "/api/rules",
            json=self._rule_payload(
                conditions={
                    "all": [
                        {
                            "type": "metric",
                            "device": "zb-82cb",
                            "metric": "temperature",
                            "operator": "~",
                            "value": 1,
                        }
                    ]
                }
            ),
        )
        self.assertEqual(resp.status_code, 422, resp.text)

    async def test_update_rule_normalizes_conditions(self):
        await self.client.post("/api/rules", json=self._rule_payload())
        resp = await self.client.put(
            "/api/rules/gw-001-rule-0001",
            json={
                "conditions": {
                    "all": [
                        {
                            "type": "metric",
                            "device": "zb-82cb",
                            "metric": "hum",
                            "operator": "<=",
                            "value": 60,
                        }
                    ]
                }
            },
        )
        self.assertEqual(resp.status_code, 200, resp.text)
        condition = resp.json()["conditions"]["all"][0]
        self.assertEqual(condition["metric"], "humidity")
        self.assertEqual(condition["operator"], "le")

    async def test_resync_republishes_only_active_rules(self):
        first = await self.client.post("/api/rules", json=self._rule_payload())
        second = await self.client.post(
            "/api/rules",
            json=self._rule_payload(name="resync-second"),
        )
        first_id = first.json()["rule_id"]
        second_id = second.json()["rule_id"]
        deleted = await self.client.delete(f"/api/rules/{first_id}")
        self.assertEqual(deleted.status_code, 200, deleted.text)
        rules_module.publish_rule_set.reset_mock()

        resp = await self.client.post(
            "/api/rules/resync", params={"gateway_id": "gw-001"}
        )

        self.assertEqual(resp.status_code, 200, resp.text)
        data = resp.json()
        self.assertEqual(data["total"], 1)
        self.assertEqual(data["published"], 1)
        self.assertEqual(data["failed"], [])
        rules_module.publish_rule_set.assert_awaited_once()
        args, _ = rules_module.publish_rule_set.await_args
        self.assertEqual(args[0], "gw-001")
        self.assertEqual(args[1], "upsert")
        self.assertEqual(args[2]["rule_id"], second_id)

    async def test_resync_reports_publish_failures(self):
        created = await self.client.post("/api/rules", json=self._rule_payload())
        rule_id = created.json()["rule_id"]
        rules_module.publish_rule_set.reset_mock()
        rules_module.publish_rule_set.return_value = False

        resp = await self.client.post(
            "/api/rules/resync", params={"gateway_id": "gw-001"}
        )

        self.assertEqual(resp.status_code, 200, resp.text)
        data = resp.json()
        self.assertEqual(data["total"], 1)
        self.assertEqual(data["published"], 0)
        self.assertEqual(data["failed"], [rule_id])

    async def test_resync_empty_gateway(self):
        resp = await self.client.post(
            "/api/rules/resync", params={"gateway_id": "gw-002"}
        )

        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(
            resp.json(),
            {
                "gateway_id": "gw-002",
                "total": 0,
                "published": 0,
                "failed": [],
            },
        )
        rules_module.publish_rule_set.assert_not_awaited()


if __name__ == "__main__":
    unittest.main()
