"""API Key 认证与 /telemetry 历史遥测端点测试。"""

import os
import tempfile
import unittest
from datetime import datetime, timedelta

from fastapi import Depends, FastAPI
from fastapi.testclient import TestClient
from sqlalchemy import create_engine
from sqlalchemy.ext.asyncio import AsyncSession, async_sessionmaker, create_async_engine

from app.models.database import Base, Device, Metric
from app.models.session import get_session
from app.routers.devices import router as devices_router
from app.services.auth import require_api_key

DEVICE_ID = "gw-001-zb-test"


class AuthAndTelemetryTests(unittest.TestCase):
    def setUp(self):
        import tempfile

        fd, self.db_path = tempfile.mkstemp(suffix=".db")
        os.close(fd)

        sync_engine = create_engine(f"sqlite:///{self.db_path}")
        Base.metadata.create_all(sync_engine)
        with sync_engine.begin() as conn:
            conn.execute(
                Device.__table__.insert().values(
                    id=DEVICE_ID,
                    name="测试设备",
                    type="sensor",
                    status="online",
                )
            )
            now = datetime.now()
            for i in range(5):
                conn.execute(
                    Metric.__table__.insert().values(
                        device_id=DEVICE_ID,
                        metric="temperature",
                        value=20.0 + i,
                        ts=now - timedelta(minutes=10 - i * 2),
                        received_at=now - timedelta(minutes=10 - i * 2),
                    )
                )
        sync_engine.dispose()

        self.engine = create_async_engine(f"sqlite+aiosqlite:///{self.db_path}")
        self.factory = async_sessionmaker(self.engine, expire_on_commit=False)

        app = FastAPI()
        app.include_router(devices_router, dependencies=[Depends(require_api_key)])

        async def override_session():
            async with AsyncSession(self.engine) as session:
                yield session

        app.dependency_overrides[get_session] = override_session
        self.client = TestClient(app)

    def tearDown(self):
        import asyncio

        asyncio.run(self.engine.dispose())
        os.remove(self.db_path)

    def _set_api_keys(self, keys: str):
        import app.config as config_module
        import app.services.auth as auth_module

        class FakeSettings:
            API_KEYS = keys

        config_module.settings = FakeSettings()
        # 重新加载 auth 模块内的 settings 引用
        import importlib
        importlib.reload(auth_module)

    # --- 认证测试 ---
    def test_no_keys_allows_access(self):
        self._set_api_keys("")
        resp = self.client.get(f"/api/devices/{DEVICE_ID}/telemetry")
        self.assertEqual(resp.status_code, 200)

    def test_valid_key_allows_access(self):
        self._set_api_keys("secret-key")
        resp = self.client.get(
            f"/api/devices/{DEVICE_ID}/telemetry",
            headers={"X-API-Key": "secret-key"},
        )
        self.assertEqual(resp.status_code, 200)

    def test_missing_key_unauthorized(self):
        self._set_api_keys("secret-key")
        resp = self.client.get(f"/api/devices/{DEVICE_ID}/telemetry")
        self.assertEqual(resp.status_code, 401)

    def test_wrong_key_unauthorized(self):
        self._set_api_keys("secret-key")
        resp = self.client.get(
            f"/api/devices/{DEVICE_ID}/telemetry",
            headers={"X-API-Key": "wrong"},
        )
        self.assertEqual(resp.status_code, 401)

    # --- /telemetry 端点测试 ---
    def test_telemetry_returns_metrics(self):
        self._set_api_keys("")
        resp = self.client.get(f"/api/devices/{DEVICE_ID}/telemetry")
        self.assertEqual(resp.status_code, 200)
        data = resp.json()
        self.assertEqual(len(data), 5)
        self.assertEqual(data[0]["metric"], "temperature")

    def test_telemetry_metric_filter(self):
        self._set_api_keys("")
        resp = self.client.get(
            f"/api/devices/{DEVICE_ID}/telemetry?metric=temperature"
        )
        self.assertEqual(resp.status_code, 200)
        self.assertEqual(len(resp.json()), 5)

    def test_telemetry_time_range(self):
        self._set_api_keys("")
        now = datetime.now()
        resp = self.client.get(
            f"/api/devices/{DEVICE_ID}/telemetry",
            params={
                "from": (now - timedelta(minutes=7)).isoformat(),
                "to": (now + timedelta(minutes=2)).isoformat(),
            },
        )
        self.assertEqual(resp.status_code, 200)
        # 时间从 now-5min 到 now-1min 共 5 条，过滤后应剩 3 条
        data = resp.json()
        self.assertEqual(len(data), 3)
        self.assertTrue(all(item["value"] >= 20.0 for item in data))

    def test_telemetry_unknown_device_404(self):
        self._set_api_keys("")
        resp = self.client.get("/api/devices/no-such/telemetry")
        self.assertEqual(resp.status_code, 404)


if __name__ == "__main__":
    unittest.main()




