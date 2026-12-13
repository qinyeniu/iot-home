"""规则联动端到端主机测试（无硬件、无真实 MQTT）。"""

import unittest
from datetime import datetime
from unittest import mock

import httpx
from fastapi import FastAPI
from sqlalchemy.ext.asyncio import (
    AsyncSession,
    async_sessionmaker,
    create_async_engine,
)
from sqlalchemy.pool import StaticPool

import app.routers.rules as rules_module
import app.services.mqtt as mqtt_module
from app.models.database import Base, Device, Metric
from app.models.session import get_session
from app.routers.rule_executions import (
    router as rule_executions_router,
)
from app.routers.rules import router as rules_router
from app.services.mqtt import MQTTService


class RuleFlowEndToEndTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(
            self.engine, expire_on_commit=False
        )

        async with self.factory() as session:
            for node_id in ("zb-941c", "zb-9f70"):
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
                    device_id="gw-001-zb-9f70",
                    metric="on_off",
                    value=0.0,
                    ts=now,
                    received_at=now,
                )
            )
            await session.commit()

        self.old_factory = mqtt_module.async_session_factory
        mqtt_module.async_session_factory = self.factory
        self.service = MQTTService()

        self.publish_patch = mock.patch.object(
            rules_module,
            "publish_rule_set",
            new=mock.AsyncMock(return_value=True),
        )
        self.publish_patch.start()

        app = FastAPI()
        app.include_router(rules_router)
        app.include_router(rule_executions_router)

        async def override_session():
            async with AsyncSession(self.engine) as session:
                yield session

        app.dependency_overrides[get_session] = override_session
        self.client = httpx.AsyncClient(
            transport=httpx.ASGITransport(app=app),
            base_url="http://test",
        )

    async def asyncTearDown(self):
        self.publish_patch.stop()
        mqtt_module.async_session_factory = self.old_factory
        await self.client.aclose()
        await self.engine.dispose()

    async def test_rule_to_physical_confirmation(self):
        created = await self.client.post(
            "/api/rules",
            json={
                "gateway_id": "gw-001",
                "name": "高温开灯",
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
                    }
                ],
            },
        )
        self.assertEqual(created.status_code, 201, created.text)
        rule_id = created.json()["rule_id"]
        condition = created.json()["conditions"]["all"][0]
        self.assertEqual(condition["metric"], "temperature")
        self.assertEqual(condition["operator"], "gt")

        await self.service._handle_rule_event(
            "gw-001",
            {
                "execution_id": "rexec-e2e-0001",
                "rule_id": rule_id,
                "rule_version": 1,
                "trigger_device": "zb-941c",
                "trigger_snapshot": {"temperature": 31.0},
                "trigger_condition": condition,
                "actions": created.json()["actions"],
                "results": [
                    {
                        "type": "command",
                        "device": "zb-9f70",
                        "command": "on",
                        "accepted": True,
                    }
                ],
                "status": "dispatched",
            },
            False,
        )

        await self.service._handle_telemetry(
            "gw-001", "zb-9f70", {"data": {"on_off": 1}}, False
        )

        execution = await self.client.get(
            "/api/rule-executions/rexec-e2e-0001"
        )
        self.assertEqual(execution.status_code, 200, execution.text)
        self.assertEqual(execution.json()["status"], "confirmed")
        self.assertEqual(
            execution.json()["trigger_condition"]["metric"],
            "temperature",
        )
        self.assertIsNotNone(execution.json()["confirmed_at"])

        commands = await self.client.get(
            "/api/rule-executions/rexec-e2e-0001/commands"
        )
        self.assertEqual(commands.status_code, 200, commands.text)
        data = commands.json()
        self.assertEqual(len(data), 1)
        self.assertEqual(data[0]["execution_id"], "rexec-e2e-0001")
        self.assertEqual(data[0]["source"], "rule")
        self.assertEqual(data[0]["status"], "acknowledged")
        self.assertIsNotNone(data[0]["confirmed_at"])


if __name__ == "__main__":
    unittest.main()
