import asyncio
import unittest
from datetime import datetime, timedelta
from types import SimpleNamespace
from unittest.mock import patch

from sqlalchemy import select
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
    Metric,
    RuleExecution,
)
from app.services import command_timeout
from app.services.command_ack import (
    _previous_on_off,
    acknowledge_switch_command,
    expected_switch_state,
    supersede_open_switch_commands,
)

DEVICE_ID = "gw-001-zb-82cb"


class CommandAckLogicTests(unittest.TestCase):
    def test_expected_switch_state(self):
        self.assertEqual(expected_switch_state("on", 0), 1)
        self.assertEqual(expected_switch_state("on", 1), 1)
        self.assertEqual(expected_switch_state("off", 0), 0)
        self.assertEqual(expected_switch_state("off", 1), 0)
        self.assertEqual(expected_switch_state("toggle", 0), 1)
        self.assertEqual(expected_switch_state("toggle", 1), 0)
        self.assertIsNone(expected_switch_state("toggle", None))
        self.assertIsNone(expected_switch_state("unsupported", 0))

    def test_relay_expected_state_uses_payload(self):
        self.assertEqual(
            expected_switch_state("relay", None, {"value": 1}), 1
        )
        self.assertEqual(
            expected_switch_state("relay", None, {"value": 0}), 0
        )
        self.assertEqual(
            expected_switch_state("relay", None, {"state": "on"}), 1
        )
        self.assertEqual(
            expected_switch_state("relay", None, {"state": "off"}), 0
        )
        # 与固件一致：value 合法时优先于 state。
        self.assertEqual(
            expected_switch_state(
                "relay", None, {"value": 1, "state": "off"}
            ),
            1,
        )
        self.assertIsNone(expected_switch_state("relay", None, {}))
        self.assertIsNone(
            expected_switch_state("relay", None, {"value": 2})
        )
        self.assertIsNone(
            expected_switch_state("relay", None, {"value": True})
        )
        self.assertIsNone(
            expected_switch_state("relay", None, {"state": "maybe"})
        )

    def test_relay_non_object_payload_returns_none(self):
        self.assertIsNone(expected_switch_state("relay", None, None))
        self.assertIsNone(expected_switch_state("relay", None, []))


class AsyncCommandAckTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.engine = create_async_engine(
            "sqlite+aiosqlite:///:memory:",
            poolclass=StaticPool,
        )
        async with self.engine.begin() as conn:
            await conn.run_sync(Base.metadata.create_all)

        self.session = AsyncSession(self.engine)
        self.session.add(
            Device(
                id=DEVICE_ID,
                name="zb-82cb",
                type="sensor",
                status="online",
            )
        )
        await self.session.commit()
        self.now = datetime(2026, 9, 22, 0, 40, 0)
        self.old_timeout_factory = command_timeout.async_session_factory

    async def asyncTearDown(self):
        command_timeout.async_session_factory = self.old_timeout_factory
        await self.session.aclose()
        await self.engine.dispose()

    async def add_command(
        self,
        command: str,
        sent_at,
        status: str = "sent",
        payload=None,
        execution_id=None,
    ) -> Command:
        record = Command(
            device_id=DEVICE_ID,
            command=command,
            payload={} if payload is None else payload,
            status=status,
            sent_at=sent_at,
            execution_id=execution_id,
        )
        self.session.add(record)
        await self.session.commit()
        await self.session.refresh(record)
        return record

    async def add_on_off_metric(
        self,
        value: int,
        ts: datetime,
        received_at=None,
    ) -> Metric:
        record = Metric(
            device_id=DEVICE_ID,
            metric="on_off",
            value=value,
            ts=ts,
            received_at=received_at if received_at is not None else ts,
        )
        self.session.add(record)
        await self.session.commit()
        await self.session.refresh(record)
        return record

    async def get_command_status(self, command_id: int) -> str:
        result = await self.session.execute(
            select(Command.status).where(Command.id == command_id)
        )
        return result.scalar_one()

    async def add_execution(
        self, execution_id: str, status: str = "dispatched"
    ) -> None:
        self.session.add(
            RuleExecution(
                execution_id=execution_id,
                gateway_id="gw-001",
                rule_id="gw-001-rule-0001",
                status=status,
                received_at=self.now - timedelta(seconds=30),
            )
        )
        await self.session.commit()

    async def get_execution(self, execution_id: str) -> RuleExecution:
        result = await self.session.execute(
            select(RuleExecution).where(
                RuleExecution.execution_id == execution_id
            )
        )
        return result.scalar_one()

    async def test_acknowledge_on_command(self):
        command = await self.add_command("on", self.now - timedelta(seconds=1))

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNotNone(acknowledged)
        self.assertEqual(
            await self.get_command_status(command.id), "acknowledged"
        )

    async def test_invalid_observed_state_is_not_acknowledged(self):
        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 2, self.now
        )
        self.assertIsNone(acknowledged)

    async def test_do_not_acknowledge_when_state_mismatches(self):
        command = await self.add_command("off", self.now - timedelta(seconds=1))

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(command.id), "sent")

    async def test_acknowledge_relay_command_from_payload(self):
        command = await self.add_command(
            "relay",
            self.now - timedelta(seconds=1),
            payload={"value": 1},
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNotNone(acknowledged)
        self.assertEqual(
            await self.get_command_status(command.id), "acknowledged"
        )
        self.assertIsNotNone(acknowledged.confirmed_at)

    async def test_relay_mismatch_is_not_acknowledged(self):
        command = await self.add_command(
            "relay",
            self.now - timedelta(seconds=1),
            payload={"value": 0},
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(command.id), "sent")

    async def test_do_not_acknowledge_future_command(self):
        command = await self.add_command(
            "on", self.now + timedelta(milliseconds=1)
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(command.id), "sent")

    async def test_window_boundary_accepts_exactly_30_seconds(self):
        command = await self.add_command(
            "on", self.now - timedelta(seconds=30)
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNotNone(acknowledged)
        self.assertEqual(
            await self.get_command_status(command.id), "acknowledged"
        )

    async def test_window_boundary_rejects_older_command(self):
        command = await self.add_command(
            "on", self.now - timedelta(seconds=30, milliseconds=1)
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(command.id), "sent")

    async def test_toggle_uses_previous_on_off(self):
        await self.add_on_off_metric(
            0,
            self.now - timedelta(seconds=2),
            self.now - timedelta(seconds=2),
        )
        command = await self.add_command(
            "toggle", self.now - timedelta(seconds=1)
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNotNone(acknowledged)
        self.assertEqual(
            await self.get_command_status(command.id), "acknowledged"
        )

    async def test_toggle_without_previous_state_is_not_acknowledged(self):
        command = await self.add_command(
            "toggle", self.now - timedelta(seconds=1)
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(command.id), "sent")

    async def test_toggle_does_not_use_current_metric(self):
        command = await self.add_command(
            "toggle", self.now - timedelta(seconds=1)
        )
        await self.add_on_off_metric(1, self.now, self.now)

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(command.id), "sent")

    async def test_toggle_uses_server_time_not_device_time(self):
        sent_at = self.now - timedelta(seconds=1)
        await self.add_command("toggle", sent_at)
        # 设备时间戳较早，但服务端实际在命令发出后才收到；不能当作前置状态。
        await self.add_on_off_metric(
            1,
            sent_at - timedelta(seconds=1),
            self.now,
        )

        previous_state = await _previous_on_off(
            self.session, DEVICE_ID, sent_at
        )

        self.assertIsNone(previous_state)

    async def test_multiple_candidates_are_not_guessed(self):
        first = await self.add_command("on", self.now - timedelta(seconds=3))
        second = await self.add_command(
            "toggle", self.now - timedelta(seconds=1)
        )

        acknowledged = await acknowledge_switch_command(
            self.session, DEVICE_ID, 1, self.now
        )

        self.assertIsNone(acknowledged)
        self.assertEqual(await self.get_command_status(first.id), "sent")
        self.assertEqual(await self.get_command_status(second.id), "sent")

    async def test_conditional_update_conflict_is_not_confirmed(self):
        now = self.now

        class CandidateResult:
            def __init__(self, values):
                self._values = values

            def scalars(self):
                return self

            def all(self):
                return self._values

        class ConflictResult:
            rowcount = 0

        class FakeSession:
            def __init__(self):
                self.calls = 0

            async def execute(self, statement):
                self.calls += 1
                if self.calls == 1:
                    return CandidateResult(
                        [
                            SimpleNamespace(
                                id=1,
                                command="on",
                                payload=None,
                                sent_at=now,
                            )
                        ]
                    )
                return ConflictResult()

        acknowledged = await acknowledge_switch_command(
            FakeSession(), DEVICE_ID, 1, now
        )

        self.assertIsNone(acknowledged)

    async def test_supersede_previous_open_commands(self):
        previous = await self.add_command(
            "on", self.now - timedelta(seconds=2)
        )
        previous_id = previous.id
        current = await self.add_command("off", None, status="pending")
        current_id = current.id

        changed = await supersede_open_switch_commands(
            self.session, DEVICE_ID, current_id
        )

        self.assertEqual(changed, 1)
        await self.session.commit()
        self.assertEqual(
            await self.get_command_status(previous_id), "superseded"
        )
        self.assertEqual(
            await self.get_command_status(current_id), "pending"
        )

    async def test_timeout_marks_old_sent_command_with_provided_session(self):
        old_command = await self.add_command(
            "on", self.now - timedelta(seconds=31)
        )
        old_id = old_command.id
        recent_command = await self.add_command(
            "off", self.now - timedelta(seconds=29)
        )
        recent_id = recent_command.id

        changed = await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )

        self.assertEqual(changed, 1)
        await self.session.commit()
        self.assertEqual(
            await self.get_command_status(old_id), "failed"
        )
        self.assertEqual(
            await self.get_command_status(recent_id), "sent"
        )

    async def test_timeout_marks_command_at_exact_threshold(self):
        command = await self.add_command(
            "on", self.now - timedelta(seconds=30)
        )
        command_id = command.id

        changed = await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )

        self.assertEqual(changed, 1)
        await self.session.commit()
        self.assertEqual(
            await self.get_command_status(command_id), "failed"
        )

    async def test_timeout_fails_linked_rule_execution(self):
        execution_id = "exec-timeout"
        await self.add_execution(execution_id)
        await self.add_command(
            "relay",
            self.now - timedelta(seconds=31),
            payload={"value": 1},
            execution_id=execution_id,
        )

        changed = await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )

        self.assertEqual(changed, 1)
        await self.session.commit()
        execution = await self.get_execution(execution_id)
        self.assertEqual(execution.status, "failed")
        self.assertEqual(
            execution.error, "physical_confirmation_timeout"
        )

    async def test_timeout_keeps_execution_with_another_open_command(self):
        execution_id = "exec-open"
        await self.add_execution(execution_id)
        await self.add_command(
            "relay",
            self.now - timedelta(seconds=31),
            payload={"value": 1},
            execution_id=execution_id,
        )
        await self.add_command(
            "buzzer",
            self.now - timedelta(seconds=5),
            payload={"value": 1},
            execution_id=execution_id,
        )

        await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )
        await self.session.commit()

        execution = await self.get_execution(execution_id)
        self.assertEqual(execution.status, "dispatched")
        self.assertIsNone(execution.error)

    async def test_timeout_fails_execution_when_switch_times_out(self):
        execution_id = "exec-mixed"
        await self.add_execution(execution_id)
        await self.add_command(
            "relay",
            self.now - timedelta(seconds=31),
            payload={"value": 1},
            execution_id=execution_id,
        )
        await self.add_command(
            "buzzer",
            self.now - timedelta(seconds=31),
            payload={"value": 1},
            status="acknowledged",
            execution_id=execution_id,
        )

        await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )
        await self.session.commit()

        execution = await self.get_execution(execution_id)
        self.assertEqual(execution.status, "failed")
        self.assertEqual(
            execution.error, "physical_confirmation_timeout"
        )

    async def test_superseded_switch_fails_linked_rule_execution(self):
        execution_id = "exec-superseded"
        await self.add_execution(execution_id)
        await self.add_command(
            "relay",
            self.now - timedelta(seconds=31),
            status="superseded",
            payload={"value": 1},
            execution_id=execution_id,
        )
        await self.add_command(
            "fan",
            self.now - timedelta(seconds=31),
            status="acknowledged",
            payload={"mode": 1},
            execution_id=execution_id,
        )

        await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )
        await self.session.commit()

        execution = await self.get_execution(execution_id)
        self.assertEqual(execution.status, "failed")
        self.assertEqual(execution.error, "command_superseded")

    async def test_reconcile_ignores_acknowledged_only_execution(self):
        execution_id = "exec-ack-only"
        await self.add_execution(execution_id)
        await self.add_command(
            "buzzer",
            self.now - timedelta(seconds=31),
            status="acknowledged",
            payload={"value": 1},
            execution_id=execution_id,
        )

        await command_timeout._reconcile_rule_executions(
            self.session, {execution_id}
        )
        await self.session.commit()

        execution = await self.get_execution(execution_id)
        self.assertEqual(execution.status, "dispatched")
        self.assertIsNone(execution.error)

    async def test_timeout_does_not_downgrade_confirmed_execution(self):
        execution_id = "exec-already-confirmed"
        await self.add_execution(execution_id, status="confirmed")
        await self.add_command(
            "relay",
            self.now - timedelta(seconds=31),
            payload={"value": 1},
            execution_id=execution_id,
        )

        await command_timeout.mark_overdue_commands_timeout(
            self.session, now=self.now
        )
        await self.session.commit()

        execution = await self.get_execution(execution_id)
        self.assertEqual(execution.status, "confirmed")
        self.assertIsNone(execution.error)

    async def test_timeout_owned_session_commits(self):
        old_command = await self.add_command(
            "on", self.now - timedelta(seconds=31)
        )
        old_id = old_command.id
        factory = async_sessionmaker(
            self.engine,
            class_=AsyncSession,
            expire_on_commit=False,
        )
        command_timeout.async_session_factory = factory

        changed = await command_timeout.mark_overdue_commands_timeout(now=self.now)

        self.assertEqual(changed, 1)
        self.assertEqual(
            await self.get_command_status(old_id), "failed"
        )

    async def test_timeout_falls_back_to_session_module_factory(self):
        old_command = await self.add_command(
            "on", self.now - timedelta(seconds=31)
        )
        old_id = old_command.id
        factory = async_sessionmaker(
            self.engine,
            class_=AsyncSession,
            expire_on_commit=False,
        )
        old_factory = command_timeout.async_session_factory
        command_timeout.async_session_factory = None
        try:
            with patch("app.models.session.async_session_factory", factory):
                changed = await command_timeout.mark_overdue_commands_timeout(
                    now=self.now
                )
        finally:
            command_timeout.async_session_factory = old_factory

        self.assertEqual(changed, 1)
        self.assertEqual(
            await self.get_command_status(old_id), "failed"
        )

    async def test_monitor_logs_error_then_change_and_stops(self):
        calls = []

        async def fake_timeout():
            calls.append(1)
            if len(calls) == 1:
                raise RuntimeError("db down")
            return 1

        async def fake_sleep(_seconds):
            if len(calls) >= 2:
                raise asyncio.CancelledError

        with patch.object(
            command_timeout, "mark_overdue_commands_timeout", fake_timeout
        ), patch.object(command_timeout.asyncio, "sleep", fake_sleep):
            with self.assertRaises(asyncio.CancelledError):
                await command_timeout.command_timeout_monitor()

        self.assertEqual(len(calls), 2)

    async def test_monitor_cancelled_during_timeout_propagates(self):
        async def fake_timeout():
            raise asyncio.CancelledError

        with patch.object(
            command_timeout, "mark_overdue_commands_timeout", fake_timeout
        ):
            with self.assertRaises(asyncio.CancelledError):
                await command_timeout.command_timeout_monitor()

    async def test_monitor_skips_warning_when_no_changes(self):
        async def fake_timeout():
            return 0

        async def fake_sleep(_seconds):
            raise asyncio.CancelledError

        with patch.object(
            command_timeout, "mark_overdue_commands_timeout", fake_timeout
        ), patch.object(command_timeout.asyncio, "sleep", fake_sleep):
            with self.assertRaises(asyncio.CancelledError):
                await command_timeout.command_timeout_monitor()


if __name__ == "__main__":
    unittest.main()
