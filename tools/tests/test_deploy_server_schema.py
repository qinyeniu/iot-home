"""deploy_server.py 的 commands.status schema 契约测试。"""

import os
import tempfile
import unittest
from unittest.mock import patch

from tools.deploy_server import (
    COMMAND_STATUS_VALUES,
    MIGRATION_PATHS,
    DeployError,
    Deployer,
    build_parser,
    command_status_missing_values,
    parse_mysql_enum,
)


LEGACY_STATUS = (
    "Field\tType\tNull\tKey\tDefault\tExtra\n"
    "status\tenum('pending','sent','acknowledged','failed')"
    "\tYES\t\tpending\t\n"
)

COMPLETE_STATUS = (
    "Field\tType\tNull\tKey\tDefault\tExtra\n"
    "status\tenum('pending','sent','acknowledged','failed',"
    "'superseded','timeout')\tYES\t\tpending\t\n"
)


class EnumParsingTests(unittest.TestCase):
    def test_parses_mysql_enum_values(self):
        self.assertEqual(
            parse_mysql_enum("enum('pending','sent','failed')"),
            ("pending", "sent", "failed"),
        )

    def test_legacy_enum_reports_missing_values(self):
        self.assertEqual(
            command_status_missing_values(
                "enum('pending','sent','acknowledged','failed')"
            ),
            ("superseded", "timeout"),
        )

    def test_complete_enum_has_no_missing_values(self):
        self.assertEqual(
            command_status_missing_values(
                "enum('pending','sent','acknowledged','failed',"
                "'superseded','timeout')"
            ),
            (),
        )

    def test_contract_lists_all_six_states(self):
        self.assertEqual(
            COMMAND_STATUS_VALUES,
            (
                "pending",
                "sent",
                "acknowledged",
                "failed",
                "superseded",
                "timeout",
            ),
        )


class VerifySchemaTests(unittest.TestCase):
    def test_verify_schema_rejects_legacy_status_enum(self):
        class FakeDeployer:
            def __init__(self):
                self.outputs = [
                    (
                        "Field\tType\n"
                        "received_at\tdatetime(3)\n"
                    ),
                    "Tables_in_iot_home\nprocessed_messages\n",
                    LEGACY_STATUS,
                ]

            def run(
                self,
                command,
                timeout=180,
                stdin_data=None,
                check=True,
            ):
                return self.outputs.pop(0), "", 0

        with self.assertRaisesRegex(DeployError, "superseded"):
            Deployer.verify_schema(FakeDeployer())

    def test_verify_schema_rejects_missing_command_audit_column(self):
        class FakeDeployer:
            def run(
                self,
                command,
                timeout=180,
                stdin_data=None,
                check=True,
            ):
                sql = (stdin_data or b"").decode()
                if "docker logs" in command:
                    return "", "", 0
                if "SHOW COLUMNS FROM metrics" in sql:
                    return "Field\tType\nreceived_at\tdatetime(3)\n", "", 0
                if "processed_messages" in sql:
                    return (
                        "Tables_in_iot_home\nprocessed_messages\n"
                    ), "", 0
                if "SHOW COLUMNS FROM commands LIKE 'status'" in sql:
                    return COMPLETE_STATUS, "", 0
                if "SHOW COLUMNS FROM commands;" in sql:
                    return (
                        "Field\tType\n"
                        "request_id\tvarchar(80)\n"
                        "source\tvarchar(16)\n"
                        "rule_id\tvarchar(80)\n"
                        "error\tvarchar(255)\n"
                        "accepted_at\tdatetime\n"
                        "confirmed_at\tdatetime\n"
                    ), "", 0
                raise AssertionError(f"unexpected sql: {sql}")

        with self.assertRaisesRegex(DeployError, "execution_id"):
            Deployer.verify_schema(FakeDeployer())

    def test_verify_schema_reports_all_required_columns(self):
        class FakeDeployer:
            def run(
                self,
                command,
                timeout=180,
                stdin_data=None,
                check=True,
            ):
                sql = (stdin_data or b"").decode()
                if "docker logs" in command:
                    return "", "", 0
                if "SHOW COLUMNS FROM metrics" in sql:
                    return "Field\tType\nreceived_at\tdatetime(3)\n", "", 0
                if "processed_messages" in sql:
                    return (
                        "Tables_in_iot_home\nprocessed_messages\n"
                    ), "", 0
                if "SHOW COLUMNS FROM commands LIKE 'status'" in sql:
                    return COMPLETE_STATUS, "", 0
                if "SHOW COLUMNS FROM commands;" in sql:
                    return (
                        "Field\tType\n"
                        "request_id\tvarchar(80)\n"
                        "source\tvarchar(16)\n"
                        "rule_id\tvarchar(80)\n"
                        "execution_id\tvarchar(80)\n"
                        "error\tvarchar(255)\n"
                        "accepted_at\tdatetime\n"
                        "confirmed_at\tdatetime\n"
                    ), "", 0
                if "SHOW TABLES LIKE 'rule_executions'" in sql:
                    return (
                        "Tables_in_iot_home\nrule_executions\n"
                    ), "", 0
                if "SHOW COLUMNS FROM rule_executions" in sql:
                    return (
                        "Field\tType\ntrigger_condition\tjson\n"
                    ), "", 0
                if "SHOW COLUMNS FROM rules" in sql:
                    return (
                        "Field\tType\n"
                        "conditions\tjson\n"
                        "actions\tjson\n"
                    ), "", 0
                raise AssertionError(f"unexpected sql: {sql}")

        Deployer.verify_schema(FakeDeployer())


class MigrationTests(unittest.TestCase):
    def test_contract_lists_every_idempotent_migration(self):
        self.assertEqual(
            MIGRATION_PATHS,
            (
                "server/mysql/migrations/2026-09-22_command_lifecycle.sql",
                "server/mysql/migrations/2026-11-29_command_audit.sql",
                "server/mysql/migrations/2026-11-29_rule_execution.sql",
                "server/mysql/migrations/2026-11-29_rule_command_link.sql",
                "server/mysql/migrations/"
                "2026-11-29_rule_trigger_condition.sql",
            ),
        )

    def test_run_migration_executes_all_scripts_in_order(self):
        class FakeDeployer:
            def __init__(self):
                self.commands = []

            def run(
                self,
                command,
                timeout=180,
                stdin_data=None,
                check=True,
            ):
                self.commands.append(command)
                return "", "", 0

        fake = FakeDeployer()
        Deployer.run_migration(fake)
        self.assertEqual(len(fake.commands), len(MIGRATION_PATHS))
        for command, path in zip(fake.commands, MIGRATION_PATHS):
            self.assertIn(f"< {path}", command)


class IdentityTests(unittest.TestCase):
    def test_parser_accepts_explicit_identity(self):
        args = build_parser().parse_args(
            ["--identity", r"C:\keys\gw_remote"]
        )
        self.assertEqual(args.identity, r"C:\keys\gw_remote")

    def test_connect_uses_explicit_identity_without_ambient_keys(self):
        args = build_parser().parse_args(["--identity", __file__])
        deployer = Deployer(args)
        seen = {}

        def fake_connect(host, **kwargs):
            seen["host"] = host
            seen.update(kwargs)

        deployer.ssh.connect = fake_connect
        deployer.connect()
        self.assertEqual(seen["key_filename"], __file__)
        self.assertFalse(seen["look_for_keys"])
        self.assertFalse(seen["allow_agent"])

    def test_connect_uses_identity_from_environment(self):
        args = build_parser().parse_args([])
        deployer = Deployer(args)
        seen = {}

        def fake_connect(host, **kwargs):
            seen["host"] = host
            seen.update(kwargs)

        deployer.ssh.connect = fake_connect
        with patch.dict(
            os.environ,
            {"IOT_HOME_SSH_IDENTITY": __file__},
        ):
            deployer.connect()
        self.assertEqual(seen["key_filename"], __file__)

    def test_missing_identity_file_fails_before_connect(self):
        missing = os.path.join(
            tempfile.gettempdir(), "iot-home-missing-key"
        )
        if os.path.exists(missing):
            os.remove(missing)
        args = build_parser().parse_args(["--identity", missing])
        deployer = Deployer(args)
        with self.assertRaisesRegex(DeployError, "SSH 私钥不存在"):
            deployer.connect()


if __name__ == "__main__":
    unittest.main()
