"""deploy_server.py 的 commands.status schema 契约测试。"""

import unittest

from tools.deploy_server import (
    COMMAND_STATUS_VALUES,
    DeployError,
    Deployer,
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


if __name__ == "__main__":
    unittest.main()
