"""rule_ack 状态映射：disabled 不能被误判为 enabled。"""

import unittest

from sqlalchemy.ext.asyncio import async_sessionmaker, create_async_engine
from sqlalchemy.pool import StaticPool

import app.services.mqtt as mqtt_module
from app.models.database import Base, Rule
from app.services.mqtt import MQTTService


class RuleAckTests(unittest.IsolatedAsyncioTestCase):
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

        async with self.factory() as session:
            session.add(
                Rule(
                    id="gw-001-rule-0006",
                    gateway_id="gw-001",
                    name="rule-ack-test",
                    version=1,
                    enabled=True,
                    priority=0,
                    scope="gateway",
                    target="gw-001",
                    conditions={"all": []},
                    actions=[{"type": "alert"}],
                )
            )
            await session.commit()

    async def asyncTearDown(self):
        mqtt_module.async_session_factory = self.old_factory
        await self.engine.dispose()

    async def send_ack(self, status: str, version: int = 1) -> None:
        await self.service._handle_rule_ack(
            "gw-001",
            {
                "type": "rule_ack",
                "data": {
                    "rule_id": "gw-001-rule-0006",
                    "version": version,
                    "status": status,
                },
            },
            False,
        )

    async def get_rule(self) -> Rule:
        async with self.factory() as session:
            return await session.get(Rule, "gw-001-rule-0006")

    async def test_disabled_ack_keeps_rule_disabled(self):
        await self.send_ack("disabled", version=9)
        rule = await self.get_rule()
        self.assertFalse(rule.enabled)
        self.assertEqual(rule.version, 9)
        self.assertFalse(rule.deleted)

    async def test_active_ack_enables_rule(self):
        async with self.factory() as session:
            rule = await session.get(Rule, "gw-001-rule-0006")
            rule.enabled = False
            await session.commit()

        await self.send_ack("active")
        rule = await self.get_rule()
        self.assertTrue(rule.enabled)

    async def test_deleted_ack_marks_deleted_and_disabled(self):
        await self.send_ack("deleted")
        rule = await self.get_rule()
        self.assertTrue(rule.deleted)
        self.assertFalse(rule.enabled)

    async def test_error_ack_leaves_enabled_unchanged(self):
        await self.send_ack("error")
        rule = await self.get_rule()
        self.assertTrue(rule.enabled)
        self.assertFalse(rule.deleted)

    async def test_unknown_ack_leaves_enabled_unchanged(self):
        await self.send_ack("mystery")
        rule = await self.get_rule()
        self.assertTrue(rule.enabled)
        self.assertFalse(rule.deleted)
