"""健康检查的数据库探测测试。"""

import asyncio
import unittest

from app.routers import devices


class _FakeSession:
    def __init__(self, fail=False):
        self.fail = fail

    async def __aenter__(self):
        if self.fail:
            raise RuntimeError("db down")
        return self

    async def __aexit__(self, exc_type, exc, tb):
        return False

    async def execute(self, statement):
        if self.fail:
            raise RuntimeError("db down")
        return None


class HealthDatabaseTests(unittest.TestCase):
    def test_database_probe_ok(self):
        old_factory = devices.async_session_factory
        devices.async_session_factory = lambda: _FakeSession()
        try:
            self.assertTrue(asyncio.run(devices._database_healthy()))
        finally:
            devices.async_session_factory = old_factory

    def test_database_probe_down(self):
        old_factory = devices.async_session_factory
        devices.async_session_factory = lambda: _FakeSession(fail=True)
        try:
            self.assertFalse(asyncio.run(devices._database_healthy()))
        finally:
            devices.async_session_factory = old_factory

    def test_health_reports_database_down(self):
        old_factory = devices.async_session_factory
        devices.async_session_factory = lambda: _FakeSession(fail=True)
        try:
            payload = asyncio.run(devices.health_check())
        finally:
            devices.async_session_factory = old_factory
        self.assertEqual(payload["status"], "degraded")
        self.assertEqual(payload["database"], "down")


if __name__ == "__main__":
    unittest.main()
