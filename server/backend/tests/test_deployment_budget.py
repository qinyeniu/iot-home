"""部署资源预算与数据库连接上限的回归测试。"""

import ast
from pathlib import Path
import re
import unittest

import yaml


SERVER_DIR = Path(__file__).resolve().parents[2]
COMPOSE_PATH = SERVER_DIR / "docker-compose-minimal.yml"
SESSION_PATH = SERVER_DIR / "backend" / "app" / "models" / "session.py"
GRAFANA_DS_PATH = (
    SERVER_DIR / "grafana" / "provisioning" / "datasources" / "mysql.yml"
)


def _load_yaml(path):
    with path.open(encoding="utf-8") as handle:
        return yaml.safe_load(handle)


def _compose():
    return _load_yaml(COMPOSE_PATH)


def _memory_mb(value):
    text = str(value).strip().upper()
    if text.endswith("M"):
        return int(text[:-1])
    if text.endswith("G"):
        return int(text[:-1]) * 1024
    raise AssertionError(f"无法识别的内存单位: {value}")


def _engine_kwargs():
    tree = ast.parse(SESSION_PATH.read_text(encoding="utf-8"))
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        name = getattr(node.func, "id", None) or getattr(node.func, "attr", None)
        if name != "create_async_engine":
            continue
        return {
            keyword.arg: ast.literal_eval(keyword.value)
            for keyword in node.keywords
            if keyword.arg
        }
    raise AssertionError("session.py 中未找到 create_async_engine")


def _mysql_max_connections():
    command = _compose()["services"]["mysql"]["command"]
    match = re.search(r"--max_connections=(\d+)", command)
    if not match:
        raise AssertionError("compose 中未设置 --max_connections")
    return int(match.group(1))


def _grafana_datasource():
    return _load_yaml(GRAFANA_DS_PATH)["datasources"][0]


class DeploymentBudgetTests(unittest.TestCase):
    def test_mysql_connections_cover_clients_with_headroom(self):
        engine = _engine_kwargs()
        backend_max = engine["pool_size"] + engine["max_overflow"]
        grafana_max = _grafana_datasource()["jsonData"]["maxOpenConns"]
        mysql_max = _mysql_max_connections()

        self.assertGreaterEqual(mysql_max, backend_max + grafana_max + 2)
        self.assertLessEqual(mysql_max, 40)

    def test_container_memory_limits_fit_small_host(self):
        services = _compose()["services"]
        total_mb = sum(
            _memory_mb(service["deploy"]["resources"]["limits"]["memory"])
            for service in services.values()
        )
        mysql_mb = _memory_mb(
            services["mysql"]["deploy"]["resources"]["limits"]["memory"]
        )

        self.assertLessEqual(total_mb, 700)
        self.assertGreaterEqual(mysql_mb, 256)

    def test_backend_pool_rejects_dead_connections(self):
        engine = _engine_kwargs()

        self.assertIs(engine.get("pool_pre_ping"), True)
        self.assertLessEqual(engine.get("pool_timeout", 999), 15)
        self.assertGreater(engine.get("pool_recycle", 0), 0)

    def test_grafana_connections_are_bounded(self):
        datasource = _grafana_datasource()

        self.assertLessEqual(datasource["jsonData"]["maxOpenConns"], 5)
        self.assertGreater(datasource["jsonData"]["connMaxLifetime"], 0)

    def test_aiomysql_pre_ping_uses_reconnect_flag(self):
        from app.models import session

        dialect = session.engine.sync_engine.dialect
        if dialect.driver == "aiomysql":
            self.assertTrue(dialect._send_false_to_ping)


if __name__ == "__main__":
    unittest.main()
