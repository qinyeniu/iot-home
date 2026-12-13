"""规则执行事件：幂等入库与字段校验。"""

import unittest
from datetime import datetime, timedelta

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
from app.models.database import Base, Command, Device, RuleExecution
from app.models.session import get_session
from app.routers.rule_executions import router as rule_executions_router
from app.services.mqtt import MQTTService
from app.services.rule_execution_ack import (
    confirm_rule_executions,
    record_rule_action_commands,
)


def _event(**overrides):
    payload = {
        "execution_id": "rexec-1234abcd-0001",
        "rule_id": "gw-001-rule-0001",
        "rule_version": 2,
        "trigger_device": "zb-941c",
        "trigger_snapshot": {"temperature": 31.2, "on_off": 0},
        "trigger_condition": {
            "type": "metric",
            "device": "zb-941c",
            "metric": "temperature",
            "operator": ">",
            "value": 30,
        },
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

    async def add_device(self, node_id: str = "zb-9f70") -> None:
        async with self.factory() as session:
            session.add(
                Device(
                    id=f"gw-001-{node_id}",
                    name=node_id,
                    type="sensor",
                    parent_id="gw-001",
                )
            )
            await session.commit()

    async def get_commands(self) -> list[Command]:
        async with self.factory() as session:
            result = await session.execute(
                select(Command).order_by(Command.id)
            )
            return list(result.scalars())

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
            self.assertEqual(
                row.trigger_condition["metric"], "temperature"
            )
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

    async def test_command_action_creates_audited_command(self):
        await self.add_device()

        await self.service._handle_rule_event("gw-001", _event(), False)

        commands = await self.get_commands()
        self.assertEqual(len(commands), 1)
        command = commands[0]
        self.assertEqual(command.device_id, "gw-001-zb-9f70")
        self.assertEqual(command.command, "on")
        self.assertEqual(command.source, "rule")
        self.assertEqual(command.rule_id, "gw-001-rule-0001")
        self.assertEqual(command.execution_id, "rexec-1234abcd-0001")
        self.assertEqual(command.status, "sent")
        self.assertIsNotNone(command.sent_at)
        self.assertIsNotNone(command.accepted_at)
        self.assertIsNone(command.confirmed_at)

    async def test_non_switch_action_stays_dispatched_without_confirmation(
        self,
    ):
        await self.add_device()
        event = _event(
            actions=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "buzzer",
                    "payload": {"value": 1},
                }
            ],
            results=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "buzzer",
                    "accepted": True,
                }
            ],
        )

        await self.service._handle_rule_event("gw-001", event, False)

        commands = await self.get_commands()
        self.assertEqual(len(commands), 1)
        self.assertEqual(commands[0].status, "acknowledged")
        self.assertIsNone(commands[0].confirmed_at)

        await self.service._handle_telemetry(
            "gw-001", "zb-9f70", {"data": {"on_off": 1}}, False
        )

        async with self.factory() as session:
            row = await session.scalar(select(RuleExecution))
            self.assertEqual(row.status, "dispatched")
            self.assertIsNone(row.confirmed_at)

    async def test_rejected_command_action_is_failed(self):
        await self.add_device()
        event = _event(
            status="failed",
            results=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "on",
                    "accepted": False,
                }
            ],
        )

        await self.service._handle_rule_event("gw-001", event, False)

        commands = await self.get_commands()
        self.assertEqual(len(commands), 1)
        self.assertEqual(commands[0].status, "failed")
        self.assertEqual(commands[0].error, "rule_action_rejected")
        self.assertIsNone(commands[0].accepted_at)
        self.assertIsNone(commands[0].confirmed_at)

    async def test_action_for_unknown_device_skips_command(self):
        await self.service._handle_rule_event("gw-001", _event(), False)

        self.assertEqual(await self.get_commands(), [])
        self.assertEqual(await self.count(), 1)

    async def test_duplicate_event_does_not_duplicate_command(self):
        await self.add_device()
        await self.service._handle_rule_event("gw-001", _event(), False)
        await self.service._handle_rule_event("gw-001", _event(), False)

        self.assertEqual(len(await self.get_commands()), 1)

    async def test_rule_command_is_confirmed_by_telemetry(self):
        await self.add_device()
        await self.service._handle_rule_event("gw-001", _event(), False)

        await self.service._handle_telemetry(
            "gw-001", "zb-9f70", {"data": {"on_off": 1}}, False
        )

        commands = await self.get_commands()
        self.assertEqual(len(commands), 1)
        self.assertEqual(commands[0].status, "acknowledged")
        self.assertIsNotNone(commands[0].confirmed_at)

        async with self.factory() as session:
            row = await session.scalar(select(RuleExecution))
            self.assertEqual(row.status, "confirmed")
            self.assertIsNotNone(row.confirmed_at)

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

    async def test_gateway_cannot_report_confirmed(self):
        await self.service._handle_rule_event(
            "gw-001", _event(status="confirmed"), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_oversized_rule_id_is_rejected(self):
        await self.service._handle_rule_event(
            "gw-001", _event(rule_id="r" * 81), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_oversized_trigger_device_is_rejected(self):
        await self.service._handle_rule_event(
            "gw-001", _event(trigger_device="zb-" + "f" * 70), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_too_many_actions_are_rejected(self):
        actions = [{"type": "alert"}] * 33
        await self.service._handle_rule_event(
            "gw-001", _event(actions=actions, results=[]), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_non_object_action_is_rejected(self):
        await self.service._handle_rule_event(
            "gw-001", _event(actions=[1], results=[]), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_error_is_truncated(self):
        await self.service._handle_rule_event(
            "gw-001", _event(status="failed", error="e" * 300), False
        )

        async with self.factory() as session:
            row = await session.scalar(select(RuleExecution))
            self.assertEqual(len(row.error), 255)

    async def test_on_off_telemetry_confirms_matching_execution(self):
        async with self.factory() as session:
            session.add(
                RuleExecution(
                    execution_id="exec-confirm",
                    gateway_id="gw-001",
                    rule_id="gw-001-rule-0001",
                    status="dispatched",
                    actions=[
                        {
                            "type": "command",
                            "device": "zb-9f70",
                            "command": "on",
                        }
                    ],
                    received_at=datetime.now() - timedelta(seconds=3),
                )
            )
            await session.commit()

        await self.service._handle_telemetry(
            "gw-001", "zb-9f70", {"data": {"on_off": 1}}, False
        )

        async with self.factory() as session:
            row = await session.scalar(
                select(RuleExecution).where(
                    RuleExecution.execution_id == "exec-confirm"
                )
            )
            self.assertEqual(row.status, "confirmed")
            self.assertIsNotNone(row.confirmed_at)

    async def test_relay_telemetry_confirms_matching_execution(self):
        async with self.factory() as session:
            session.add(
                RuleExecution(
                    execution_id="exec-relay-confirm",
                    gateway_id="gw-001",
                    rule_id="gw-001-rule-0001",
                    status="dispatched",
                    actions=[
                        {
                            "type": "command",
                            "device": "zb-9f70",
                            "command": "relay",
                            "payload": {"value": 1},
                        }
                    ],
                    received_at=datetime.now() - timedelta(seconds=3),
                )
            )
            await session.commit()

        await self.service._handle_telemetry(
            "gw-001", "zb-9f70", {"data": {"on_off": 1}}, False
        )

        async with self.factory() as session:
            row = await session.scalar(
                select(RuleExecution).where(
                    RuleExecution.execution_id == "exec-relay-confirm"
                )
            )
            self.assertEqual(row.status, "confirmed")
            self.assertIsNotNone(row.confirmed_at)

    async def test_relay_value_mismatch_is_not_confirmed(self):
        async with self.factory() as session:
            session.add(
                RuleExecution(
                    execution_id="exec-relay-mismatch",
                    gateway_id="gw-001",
                    rule_id="gw-001-rule-0001",
                    status="dispatched",
                    actions=[
                        {
                            "type": "command",
                            "device": "zb-9f70",
                            "command": "relay",
                            "payload": {"value": 0},
                        }
                    ],
                    received_at=datetime.now() - timedelta(seconds=3),
                )
            )
            await session.commit()

        await self.service._handle_telemetry(
            "gw-001", "zb-9f70", {"data": {"on_off": 1}}, False
        )

        async with self.factory() as session:
            row = await session.scalar(
                select(RuleExecution).where(
                    RuleExecution.execution_id == "exec-relay-mismatch"
                )
            )
            self.assertEqual(row.status, "dispatched")
            self.assertIsNone(row.confirmed_at)


class RecordRuleActionCommandTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

    async def asyncTearDown(self):
        await self.engine.dispose()

    async def add_device(self, device_id: str = "gw-001-zb-9f70") -> None:
        async with self.factory() as session:
            session.add(
                Device(
                    id=device_id,
                    name=device_id,
                    type="sensor",
                    parent_id="gw-001",
                )
            )
            await session.commit()

    async def record(self, actions, results):
        async with self.factory() as session:
            rows = await record_rule_action_commands(
                session,
                "gw-001",
                "gw-001-rule-0001",
                "exec-edge",
                actions,
                results,
                datetime.now(),
            )
            await session.commit()
            return rows

    async def test_non_list_actions_or_results_return_empty(self):
        self.assertEqual(await self.record("bad", []), [])
        self.assertEqual(await self.record([], "bad"), [])

    async def test_index_beyond_results_is_skipped(self):
        action = {
            "type": "command",
            "device": "zb-9f70",
            "command": "on",
        }
        self.assertEqual(await self.record([action], []), [])

    async def test_non_object_action_is_skipped(self):
        self.assertEqual(await self.record([1], [{"accepted": True}]), [])

    async def test_non_object_result_is_skipped(self):
        action = {
            "type": "command",
            "device": "zb-9f70",
            "command": "on",
        }
        self.assertEqual(await self.record([action], [1]), [])

    async def test_non_command_action_is_skipped(self):
        action = {"type": "alert", "level": "warn"}
        self.assertEqual(await self.record([action], [{"accepted": True}]), [])

    async def test_non_bool_accepted_is_skipped(self):
        action = {
            "type": "command",
            "device": "zb-9f70",
            "command": "on",
        }
        self.assertEqual(await self.record([action], [{"accepted": "yes"}]), [])

    async def test_missing_device_or_command_is_skipped(self):
        result = [{"accepted": True}]
        self.assertEqual(
            await self.record(
                [{"type": "command", "command": "on"}], result
            ),
            [],
        )
        self.assertEqual(
            await self.record(
                [{"type": "command", "device": "zb-9f70"}], result
            ),
            [],
        )

    async def test_too_long_device_id_is_skipped(self):
        action = {
            "type": "command",
            "device": "z" * 60,
            "command": "on",
        }
        self.assertEqual(await self.record([action], [{"accepted": True}]), [])

    async def test_prefixed_device_id_is_not_doubled(self):
        await self.add_device()
        action = {
            "type": "command",
            "device": "gw-001-zb-9f70",
            "command": "on",
        }
        rows = await self.record([action], [{"accepted": True}])
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0].device_id, "gw-001-zb-9f70")

    async def test_non_switch_command_is_acknowledged(self):
        await self.add_device()
        action = {
            "type": "command",
            "device": "zb-9f70",
            "command": "buzzer_on",
            "payload": "bad",
        }
        rows = await self.record([action], [{"accepted": True}])
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0].status, "acknowledged")
        self.assertIsNotNone(rows[0].acknowledged_at)
        self.assertIsNone(rows[0].payload)

    async def test_relay_action_waits_for_physical_confirmation(self):
        await self.add_device()
        action = {
            "type": "command",
            "device": "zb-9f70",
            "command": "relay",
            "payload": {"value": 1},
        }
        rows = await self.record([action], [{"accepted": True}])
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0].status, "sent")
        self.assertIsNone(rows[0].acknowledged_at)
        self.assertEqual(rows[0].payload, {"value": 1})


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
                        trigger_condition={"metric": "lux"},
                        received_at=datetime.now(),
                    ),
                    RuleExecution(
                        execution_id="exec-2",
                        gateway_id="gw-002",
                        rule_id="gw-002-rule-0001",
                        status="failed",
                        received_at=datetime.now(),
                    ),
                    Command(
                        device_id="gw-001-zb-9f70",
                        command="on",
                        payload={"value": 1},
                        status="sent",
                        source="rule",
                        rule_id="gw-001-rule-0001",
                        execution_id="exec-1",
                        sent_at=datetime.now(),
                    ),
                    Command(
                        device_id="gw-002-zb-941c",
                        command="off",
                        status="failed",
                        source="rule",
                        rule_id="gw-002-rule-0001",
                        execution_id="exec-2",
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

    async def test_list_offset_and_invalid_status(self):
        full = (await self.client.get("/api/rule-executions")).json()
        page = await self.client.get(
            "/api/rule-executions?limit=1&offset=1"
        )
        self.assertEqual(page.status_code, 200, page.text)
        self.assertEqual(len(page.json()), 1)
        self.assertEqual(
            page.json()[0]["execution_id"], full[1]["execution_id"]
        )

        resp = await self.client.get("/api/rule-executions?offset=-1")
        self.assertEqual(resp.status_code, 422, resp.text)

        resp = await self.client.get(
            "/api/rule-executions?status=unknown"
        )
        self.assertEqual(resp.status_code, 422, resp.text)
        self.assertIn("status", resp.json()["detail"])

    async def test_get_by_execution_id_and_404(self):
        resp = await self.client.get("/api/rule-executions/exec-1")
        self.assertEqual(resp.status_code, 200)
        self.assertEqual(resp.json()["rule_id"], "gw-001-rule-0001")
        self.assertEqual(
            resp.json()["trigger_condition"], {"metric": "lux"}
        )

        resp = await self.client.get("/api/rule-executions/missing")
        self.assertEqual(resp.status_code, 404)

    async def test_list_commands_for_execution(self):
        resp = await self.client.get(
            "/api/rule-executions/exec-1/commands"
        )
        self.assertEqual(resp.status_code, 200, resp.text)
        data = resp.json()
        self.assertEqual(len(data), 1)
        self.assertEqual(data[0]["execution_id"], "exec-1")
        self.assertEqual(data[0]["command"], "on")
        self.assertEqual(data[0]["payload"], {"value": 1})

        resp = await self.client.get(
            "/api/rule-executions/missing/commands"
        )
        self.assertEqual(resp.status_code, 404)


class RuleExecutionConfirmTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

    async def asyncTearDown(self):
        await self.engine.dispose()

    async def add_execution(
        self,
        device: str = "zb-9f70",
        command: str = "on",
        age_seconds: int = 5,
        status: str = "dispatched",
        actions: list[dict] | None = None,
    ) -> int:
        if actions is None:
            actions = [
                {
                    "type": "command",
                    "device": device,
                    "command": command,
                }
            ]
        async with self.factory() as session:
            row = RuleExecution(
                execution_id=f"exec-{device}-{command}-{age_seconds}-{status}",
                gateway_id="gw-001",
                rule_id="gw-001-rule-0001",
                status=status,
                actions=actions,
                received_at=datetime.now() - timedelta(seconds=age_seconds),
            )
            session.add(row)
            await session.commit()
            await session.refresh(row)
            return row.id

    async def add_command(
        self,
        execution_pk: int,
        command: str = "on",
        status: str = "sent",
        payload: dict | None = None,
    ) -> int:
        async with self.factory() as session:
            execution = await session.get(RuleExecution, execution_pk)
            self.assertIsNotNone(execution)
            row = Command(
                device_id="gw-001-zb-9f70",
                command=command,
                payload=payload,
                status=status,
                source="rule",
                rule_id="gw-001-rule-0001",
                execution_id=execution.execution_id,
                sent_at=datetime.now() - timedelta(seconds=5),
            )
            session.add(row)
            await session.commit()
            await session.refresh(row)
            return row.id

    async def test_matching_state_confirms_execution(self):
        execution_id = await self.add_execution()

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNotNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "confirmed")
            self.assertIsNotNone(row.confirmed_at)

    async def test_matching_state_confirms_linked_command(self):
        execution_id = await self.add_execution()
        command_id = await self.add_command(execution_id)

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNotNone(confirmed)
            command = await session.get(Command, command_id)
            self.assertEqual(command.status, "acknowledged")
            self.assertIsNotNone(command.confirmed_at)

    async def test_full_device_id_action_confirms(self):
        execution_id = await self.add_execution(
            device="gw-001-zb-9f70"
        )
        command_id = await self.add_command(execution_id)

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNotNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "confirmed")
            command = await session.get(Command, command_id)
            self.assertEqual(command.status, "acknowledged")

    async def test_full_device_id_relay_plus_fan_settles_partial(self):
        execution_id = await self.add_execution(
            actions=[
                {
                    "type": "command",
                    "device": "gw-001-zb-9f70",
                    "command": "relay",
                    "payload": {"value": 1},
                },
                {
                    "type": "command",
                    "device": "gw-001-zb-9f70",
                    "command": "fan",
                    "payload": {"mode": 1},
                },
            ]
        )
        relay_id = await self.add_command(
            execution_id, command="relay", payload={"value": 1}
        )
        fan_id = await self.add_command(
            execution_id,
            command="fan",
            status="acknowledged",
            payload={"mode": 1},
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNotNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "partial")
            self.assertIsNotNone(row.confirmed_at)
            relay = await session.get(Command, relay_id)
            self.assertEqual(relay.status, "acknowledged")
            self.assertIsNotNone(relay.confirmed_at)
            fan = await session.get(Command, fan_id)
            self.assertEqual(fan.status, "acknowledged")
            self.assertIsNone(fan.confirmed_at)

    async def test_other_gateway_full_device_id_does_not_confirm(self):
        execution_id = await self.add_execution(
            device="gw-002-zb-9f70"
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")

    async def test_mismatched_state_leaves_linked_command_sent(self):
        execution_id = await self.add_execution(command="off")
        command_id = await self.add_command(execution_id, command="off")

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            command = await session.get(Command, command_id)
            self.assertEqual(command.status, "sent")
            self.assertIsNone(command.confirmed_at)

    async def test_mismatched_state_does_not_confirm(self):
        execution_id = await self.add_execution(command="off")

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")
            self.assertIsNone(row.confirmed_at)

    async def test_old_execution_is_not_confirmed(self):
        execution_id = await self.add_execution(age_seconds=600)

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")

    async def test_other_device_state_does_not_confirm(self):
        execution_id = await self.add_execution(device="zb-941c")

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")

    async def test_non_string_device_does_not_confirm(self):
        execution_id = await self.add_execution(
            actions=[
                {
                    "type": "command",
                    "device": None,
                    "command": "on",
                }
            ]
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")

    async def test_malformed_device_id_does_not_confirm(self):
        execution_id = await self.add_execution(device="not-a-node")

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")

    async def test_multi_command_execution_is_not_partially_confirmed(self):
        execution_id = await self.add_execution(
            actions=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "on",
                },
                {
                    "type": "command",
                    "device": "zb-941c",
                    "command": "on",
                },
            ]
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")
            self.assertIsNone(row.confirmed_at)

    async def test_relay_plus_fan_settles_partial(self):
        execution_id = await self.add_execution(
            actions=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "relay",
                    "payload": {"value": 1},
                },
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "fan",
                    "payload": {"mode": 1},
                },
            ]
        )
        relay_id = await self.add_command(
            execution_id, command="relay", payload={"value": 1}
        )
        fan_id = await self.add_command(
            execution_id,
            command="fan",
            status="acknowledged",
            payload={"mode": 1},
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNotNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "partial")
            self.assertIsNotNone(row.confirmed_at)
            relay = await session.get(Command, relay_id)
            self.assertEqual(relay.status, "acknowledged")
            self.assertIsNotNone(relay.confirmed_at)
            fan = await session.get(Command, fan_id)
            self.assertEqual(fan.status, "acknowledged")
            self.assertIsNone(fan.confirmed_at)

    async def test_partial_execution_is_not_reconfirmed(self):
        execution_id = await self.add_execution(
            actions=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "relay",
                    "payload": {"value": 1},
                },
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "fan",
                    "payload": {"mode": 1},
                },
            ]
        )
        await self.add_command(
            execution_id, command="relay", payload={"value": 1}
        )
        await self.add_command(
            execution_id,
            command="fan",
            status="acknowledged",
            payload={"mode": 1},
        )

        async with self.factory() as session:
            first = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()
            self.assertIsNotNone(first)

        async with self.factory() as session:
            second = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()
            self.assertIsNone(second)

    async def test_single_command_with_alert_can_be_confirmed(self):
        execution_id = await self.add_execution(
            actions=[
                {
                    "type": "command",
                    "device": "zb-9f70",
                    "command": "on",
                },
                {"type": "alert", "level": "warn"},
            ]
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNotNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "confirmed")

    async def test_invalid_observed_state_is_ignored(self):
        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 2, datetime.now()
            )
            self.assertIsNone(confirmed)

    async def test_non_list_actions_are_ignored(self):
        async with self.factory() as session:
            session.add(
                RuleExecution(
                    execution_id="exec-bad-actions",
                    gateway_id="gw-001",
                    rule_id="gw-001-rule-0001",
                    status="dispatched",
                    actions="bad",
                    received_at=datetime.now(),
                )
            )
            await session.commit()

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            self.assertIsNone(confirmed)

    async def test_non_command_actions_are_ignored(self):
        execution_id = await self.add_execution(
            actions=[{"type": "alert", "level": "warn"}]
        )

        async with self.factory() as session:
            confirmed = await confirm_rule_executions(
                session, "gw-001", "zb-9f70", 1, datetime.now()
            )
            await session.commit()

            self.assertIsNone(confirmed)
            row = await session.get(RuleExecution, execution_id)
            self.assertEqual(row.status, "dispatched")


if __name__ == "__main__":
    unittest.main()
