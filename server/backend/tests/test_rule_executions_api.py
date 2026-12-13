"""规则执行审计只读 API 测试（sqlite 内存库）。"""

import unittest
from datetime import datetime

import httpx
from fastapi import FastAPI
from sqlalchemy.ext.asyncio import (
    AsyncSession,
    async_sessionmaker,
    create_async_engine,
)
from sqlalchemy.pool import StaticPool

from app.models.database import (
    Base,
    Command,
    Device,
    RuleExecution,
)
from app.models.session import get_session
from app.routers.rule_executions import router as rule_executions_router


class RuleExecutionsApiTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

        async with self.factory() as session:
            session.add(
                Device(
                    id="gw-001-zb-2b6a",
                    name="zb-2b6a",
                    type="sensor",
                    parent_id="gw-001",
                )
            )
            session.add_all(
                [
                    RuleExecution(
                        execution_id="rexec-new",
                        gateway_id="gw-001",
                        rule_id="rule-1",
                        rule_version=3,
                        trigger_device="gw-001-zb-2b6a",
                        actions=[
                            {
                                "type": "command",
                                "device": "gw-001-zb-2b6a",
                                "command": "on",
                                "payload": {},
                            },
                            {
                                "type": "command",
                                "device": "gw-001-zb-2b6a",
                                "command": "fan",
                                "payload": {"mode": 1},
                            },
                        ],
                        results=[
                            {"accepted": True},
                            {"accepted": False, "error": "unsupported"},
                        ],
                        status="failed",
                        error="physical_confirmation_timeout",
                        received_at=datetime(2026, 12, 13, 11, 0, 0),
                    ),
                    RuleExecution(
                        execution_id="rexec-old",
                        gateway_id="gw-001",
                        rule_id="rule-1",
                        status="confirmed",
                        received_at=datetime(2026, 12, 13, 10, 0, 0),
                        confirmed_at=datetime(2026, 12, 13, 10, 0, 5),
                    ),
                    RuleExecution(
                        execution_id="rexec-other",
                        gateway_id="gw-002",
                        rule_id="rule-2",
                        status="dispatched",
                        received_at=datetime(2026, 12, 13, 9, 0, 0),
                    ),
                ]
            )
            await session.flush()
            session.add_all(
                [
                    Command(
                        device_id="gw-001-zb-2b6a",
                        command="on",
                        payload={},
                        status="sent",
                        source="rule",
                        rule_id="rule-1",
                        execution_id="rexec-new",
                    ),
                    Command(
                        device_id="gw-001-zb-2b6a",
                        command="fan",
                        payload={"mode": 1},
                        status="acknowledged",
                        source="rule",
                        rule_id="rule-1",
                        execution_id="rexec-new",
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

    async def test_list_orders_newest_first_and_serializes_fields(self):
        resp = await self.client.get("/api/rule-executions")
        self.assertEqual(resp.status_code, 200, resp.text)
        data = resp.json()

        self.assertEqual(
            [item["execution_id"] for item in data],
            ["rexec-new", "rexec-old", "rexec-other"],
        )
        newest = data[0]
        self.assertEqual(newest["gateway_id"], "gw-001")
        self.assertEqual(newest["rule_version"], 3)
        self.assertEqual(newest["trigger_device"], "gw-001-zb-2b6a")
        self.assertEqual(newest["status"], "failed")
        self.assertEqual(newest["error"], "physical_confirmation_timeout")
        self.assertIsNone(newest["confirmed_at"])
        self.assertEqual(len(newest["actions"]), 2)
        self.assertEqual(len(newest["results"]), 2)
        self.assertEqual(data[1]["confirmed_at"], "2026-12-13T10:00:05")

    async def test_filters_by_gateway_rule_and_status(self):
        resp = await self.client.get(
            "/api/rule-executions", params={"gateway_id": "gw-001"}
        )
        self.assertEqual(
            [item["execution_id"] for item in resp.json()],
            ["rexec-new", "rexec-old"],
        )

        resp = await self.client.get(
            "/api/rule-executions",
            params={"rule_id": "rule-1", "status": "failed"},
        )
        self.assertEqual(
            [item["execution_id"] for item in resp.json()],
            ["rexec-new"],
        )

        resp = await self.client.get(
            "/api/rule-executions", params={"status": "dispatched"}
        )
        self.assertEqual(
            [item["execution_id"] for item in resp.json()],
            ["rexec-other"],
        )

    async def test_invalid_status_and_paging_are_rejected(self):
        resp = await self.client.get(
            "/api/rule-executions", params={"status": "bogus"}
        )
        self.assertEqual(resp.status_code, 422)
        self.assertIn(
            "dispatched/partial/failed/confirmed", resp.json()["detail"]
        )

        for params in ({"limit": 0}, {"limit": 501}, {"offset": -1}):
            resp = await self.client.get(
                "/api/rule-executions", params=params
            )
            self.assertEqual(resp.status_code, 422, params)

    async def test_paging_returns_requested_slice(self):
        resp = await self.client.get(
            "/api/rule-executions", params={"offset": 1, "limit": 1}
        )
        self.assertEqual(
            [item["execution_id"] for item in resp.json()],
            ["rexec-old"],
        )

    async def test_detail_returns_record_and_unknown_is_404(self):
        resp = await self.client.get("/api/rule-executions/rexec-new")
        self.assertEqual(resp.status_code, 200, resp.text)
        self.assertEqual(
            resp.json()["error"], "physical_confirmation_timeout"
        )

        resp = await self.client.get("/api/rule-executions/rexec-missing")
        self.assertEqual(resp.status_code, 404)
        self.assertEqual(resp.json()["detail"], "规则执行记录不存在")

    async def test_commands_are_ordered_and_unknown_execution_is_404(self):
        resp = await self.client.get(
            "/api/rule-executions/rexec-new/commands"
        )
        self.assertEqual(resp.status_code, 200, resp.text)
        commands = resp.json()
        self.assertEqual(
            [item["command"] for item in commands], ["on", "fan"]
        )
        self.assertEqual(commands[0]["execution_id"], "rexec-new")
        self.assertEqual(commands[1]["status"], "acknowledged")

        resp = await self.client.get(
            "/api/rule-executions/rexec-old/commands"
        )
        self.assertEqual(resp.status_code, 200)
        self.assertEqual(resp.json(), [])

        resp = await self.client.get(
            "/api/rule-executions/rexec-missing/commands"
        )
        self.assertEqual(resp.status_code, 404)
