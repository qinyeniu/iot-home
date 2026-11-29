"""规则执行事件：幂等入库与字段校验。"""

import unittest
from datetime import datetime

import httpx
from fastapi import FastAPI
from sqlalchemy import func, select
from sqlalchemy.ext.asyncio import (
    AsyncSession,
    async_sessionmaker,
    create_async_engine,
)
from sqlalchemy.pool import StaticPool

import app.services.mqtt as mqtt_module
from app.models.database import Base, RuleExecution
from app.models.session import get_session
from app.routers.rule_executions import router as rule_executions_router
from app.services.mqtt import MQTTService


def _event(**overrides):
    payload = {
        "execution_id": "rexec-1234abcd-0001",
        "rule_id": "gw-001-rule-0001",
        "rule_version": 2,
        "trigger_device": "zb-941c",
        "trigger_snapshot": {"temperature": 31.2, "on_off": 0},
        "actions": [
            {"type": "command", "device": "zb-9f70", "command": "on"}
        ],
        "results": [
            {
                "type": "command",
                "device": "zb-9f70",
                "command": "on",
                "accepted": True,
            }
        ],
        "status": "dispatched",
        "gw_uptime_ms": 123456,
    }
    payload.update(overrides)
    return payload


class RuleExecutionIngestTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

        self.old_factory = mqtt_module.async_session_factory
        mqtt_module.async_session_factory = self.factory
        self.service = MQTTService()

    async def asyncTearDown(self):
        mqtt_module.async_session_factory = self.old_factory
        await self.engine.dispose()

    async def count(self) -> int:
        async with self.factory() as session:
            return await session.scalar(
                select(func.count()).select_from(RuleExecution)
            )

    async def test_event_is_persisted(self):
        await self.service._handle_rule_event("gw-001", _event(), False)

        async with self.factory() as session:
            row = await session.scalar(select(RuleExecution))
            self.assertEqual(row.execution_id, "rexec-1234abcd-0001")
            self.assertEqual(row.gateway_id, "gw-001")
            self.assertEqual(row.rule_id, "gw-001-rule-0001")
            self.assertEqual(row.rule_version, 2)
            self.assertEqual(row.trigger_device, "zb-941c")
            self.assertEqual(row.trigger_snapshot["temperature"], 31.2)
            self.assertEqual(row.results[0]["accepted"], True)
            self.assertEqual(row.status, "dispatched")
            self.assertEqual(row.gw_uptime_ms, 123456)
            self.assertIsNotNone(row.received_at)
            self.assertIsNone(row.confirmed_at)

    async def test_duplicate_execution_id_is_ignored(self):
        await self.service._handle_rule_event("gw-001", _event(), False)
        await self.service._handle_rule_event(
            "gw-001", _event(status="failed"), False
        )

        self.assertEqual(await self.count(), 1)
        async with self.factory() as session:
            row = await session.scalar(select(RuleExecution))
            self.assertEqual(row.status, "dispatched")

    async def test_missing_execution_id_is_ignored(self):
        await self.service._handle_rule_event(
            "gw-001", _event(execution_id=""), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_missing_rule_id_is_ignored(self):
        await self.service._handle_rule_event(
            "gw-001", _event(rule_id=None), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_unknown_status_is_rejected(self):
        await self.service._handle_rule_event(
            "gw-001", _event(status="magic"), False
        )
        self.assertEqual(await self.count(), 0)


class RuleExecutionApiTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

        async with self.factory() as session:
            session.add_all(
                [
                    RuleExecution(
                        execution_id="exec-1",
                        gateway_id="gw-001",
                        rule_id="gw-001-rule-0001",
                        status="dispatched",
                        received_at=datetime.now(),
                    ),
                    RuleExecution(
                        execution_id="exec-2",
                        gateway_id="gw-002",
                        rule_id="gw-002-rule-0001",
                        status="failed",
                        received_at=datetime.now(),
                    ),
                ]
            )
            await session.commit()

        app = FastAPI()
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
        await self.client.aclose()
        await self.engine.dispose()

    async def test_list_and_filter(self):
        resp = await self.client.get("/api/rule-executions")
        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(len(resp.json()), 2)

        resp = await self.client.get(
            "/api/rule-executions?gateway_id=gw-001"
        )
        self.assertEqual(len(resp.json()), 1)
        self.assertEqual(resp.json()[0]["execution_id"], "exec-1")

        resp = await self.client.get("/api/rule-executions?status=failed")
        self.assertEqual(len(resp.json()), 1)
        self.assertEqual(resp.json()[0]["execution_id"], "exec-2")

    async def test_get_by_execution_id_and_404(self):
        resp = await self.client.get("/api/rule-executions/exec-1")
        self.assertEqual(resp.status_code, 200)
        self.assertEqual(resp.json()["rule_id"], "gw-001-rule-0001")

        resp = await self.client.get("/api/rule-executions/missing")
        self.assertEqual(resp.status_code, 404)


if __name__ == "__main__":
    unittest.main()
