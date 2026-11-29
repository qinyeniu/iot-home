"""告警入库：规则 alert 动作与输入边界。"""

import unittest

from sqlalchemy import func, select
from sqlalchemy.ext.asyncio import (
    async_sessionmaker,
    create_async_engine,
)
from sqlalchemy.pool import StaticPool

import app.services.mqtt as mqtt_module
from app.models.database import Alert, Base
from app.services.mqtt import MQTTService


def _alert(**overrides):
    payload = {
        "data": {
            "alert_id": "gw-001-rule-0001-alert-0001",
            "rule_id": "gw-001-rule-0001",
            "level": "warn",
            "message": "温度过高",
            "metrics_snapshot": {"temperature": 31.2},
        }
    }
    payload["data"].update(overrides)
    return payload


class AlertIngestTests(unittest.IsolatedAsyncioTestCase):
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

        self.old_factory = mqtt_module.async_session_factory
        mqtt_module.async_session_factory = self.factory
        self.service = MQTTService()

    async def asyncTearDown(self):
        mqtt_module.async_session_factory = self.old_factory
        await self.engine.dispose()

    async def count(self) -> int:
        async with self.factory() as session:
            return await session.scalar(
                select(func.count()).select_from(Alert)
            )

    async def test_rule_alert_is_persisted_without_device(self):
        await self.service._handle_alert("gw-001", _alert(), False)

        async with self.factory() as session:
            row = await session.scalar(select(Alert))
            self.assertEqual(row.alert_id, "gw-001-rule-0001-alert-0001")
            self.assertEqual(row.rule_id, "gw-001-rule-0001")
            self.assertIsNone(row.device_id)
            self.assertEqual(row.level, "warn")
            self.assertEqual(row.message, "温度过高")
            self.assertEqual(
                row.metrics_snapshot["temperature"], 31.2
            )

    async def test_message_is_truncated_to_column_limit(self):
        await self.service._handle_alert(
            "gw-001", _alert(message="m" * 600), False
        )

        async with self.factory() as session:
            row = await session.scalar(select(Alert))
            self.assertEqual(len(row.message), 512)

    async def test_oversized_alert_id_is_rejected(self):
        await self.service._handle_alert(
            "gw-001", _alert(alert_id="a" * 81), False
        )
        self.assertEqual(await self.count(), 0)

    async def test_invalid_rule_id_is_dropped(self):
        await self.service._handle_alert(
            "gw-001", _alert(rule_id=123), False
        )

        async with self.factory() as session:
            row = await session.scalar(select(Alert))
            self.assertIsNotNone(row)
            self.assertIsNone(row.rule_id)


if __name__ == "__main__":
    unittest.main()
