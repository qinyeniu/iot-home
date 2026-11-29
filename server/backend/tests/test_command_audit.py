"""命令审计：request_id 关联，accepted 与物理 confirmed 分离。"""

import unittest
from datetime import datetime, timedelta

from sqlalchemy.ext.asyncio import (
    async_sessionmaker,
    create_async_engine,
)
from sqlalchemy.pool import StaticPool

import app.services.mqtt as mqtt_module
import app.routers.devices as devices_module
from app.models.database import Base, Command, Device
from app.services.command_ack import acknowledge_switch_command
from app.services.mqtt import MQTTService

DEVICE_ID = "gw-001-zb-82cb"


class CommandAuditTests(unittest.IsolatedAsyncioTestCase):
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
                    id=DEVICE_ID,
                    name="zb-82cb",
                    type="sensor",
                    status="online",
                )
            )
            await session.commit()

        self.old_factory = mqtt_module.async_session_factory
        mqtt_module.async_session_factory = self.factory
        self.service = MQTTService()

    async def asyncTearDown(self):
        mqtt_module.async_session_factory = self.old_factory
        await self.engine.dispose()

    async def add_command(
        self,
        command: str = "on",
        request_id: str = "req-1",
    ) -> int:
        async with self.factory() as session:
            row = Command(
                device_id=DEVICE_ID,
                command=command,
                payload={},
                status="sent",
                sent_at=datetime.now() - timedelta(seconds=1),
                request_id=request_id,
                source="manual",
            )
            session.add(row)
            await session.commit()
            await session.refresh(row)
            return row.id

    async def ack(self, request_id: str, status: str, detail=None) -> None:
        data = {"request_id": request_id, "status": status}
        if detail is not None:
            data["detail"] = detail
        await self.service._handle_cmd_ack(
            "gw-001", "zb-82cb", {"data": data}, False
        )

    async def test_cmd_ack_marks_accepted_but_not_confirmed(self):
        command_id = await self.add_command()

        await self.ack("req-1", "success")

        async with self.factory() as session:
            row = await session.get(Command, command_id)
            self.assertEqual(row.status, "sent")
            self.assertIsNotNone(row.accepted_at)
            self.assertIsNone(row.confirmed_at)

    async def test_physical_state_confirms_accepted_command(self):
        command_id = await self.add_command()
        await self.ack("req-1", "success")

        async with self.factory() as session:
            confirmed = await acknowledge_switch_command(
                session, DEVICE_ID, 1, datetime.now()
            )
            await session.commit()
            self.assertIsNotNone(confirmed)

            row = await session.get(Command, command_id)
            self.assertEqual(row.status, "acknowledged")
            self.assertIsNotNone(row.confirmed_at)

    async def test_failed_ack_marks_error(self):
        command_id = await self.add_command()

        await self.ack("req-1", "node_offline", "node unreachable")

        async with self.factory() as session:
            row = await session.get(Command, command_id)
            self.assertEqual(row.status, "failed")
            self.assertEqual(row.error, "node unreachable")

    async def test_ack_only_updates_matching_request(self):
        first = await self.add_command(request_id="req-1")
        second = await self.add_command(request_id="req-2")

        await self.ack("req-2", "success")

        async with self.factory() as session:
            self.assertIsNone((await session.get(Command, first)).accepted_at)
            self.assertIsNotNone(
                (await session.get(Command, second)).accepted_at
            )

    async def test_send_command_persists_request_id_and_source(self):
        captured = {}

        async def fake_publish(device_id, command, payload, request_id=None):
            captured["request_id"] = request_id
            return True

        old_publish = devices_module.mqtt_service.publish_command
        devices_module.mqtt_service.publish_command = fake_publish
        try:
            async with self.factory() as session:
                response = await devices_module.send_command(
                    DEVICE_ID,
                    devices_module.CommandRequest(command="on"),
                    session,
                )

                self.assertTrue(response.request_id)
                self.assertEqual(response.source, "manual")
                self.assertEqual(
                    captured["request_id"], response.request_id
                )
                row = await session.get(Command, response.id)
                self.assertEqual(row.request_id, response.request_id)
                self.assertEqual(row.source, "manual")
        finally:
            devices_module.mqtt_service.publish_command = old_publish


if __name__ == "__main__":
    unittest.main()
