"""生成 Mosquitto ACL 的合同测试：分账号必须覆盖全部运行时主题。"""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "config" / "generate_password.sh"
PREFIX = "iot-home"
GATEWAY = "gw-001"


def _find_sh():
    found = shutil.which("sh")
    if found:
        return found
    git_sh = Path(r"C:\Program Files\Git\usr\bin\sh.exe")
    if git_sh.exists():
        return str(git_sh)
    return None


def _write_stub(bin_dir: Path) -> None:
    stub = bin_dir / "mosquitto_passwd"
    stub.write_text(
        "#!/bin/sh\n"
        "if [ \"$1\" = \"-c\" ]; then\n"
        "  shift\n"
        "  file=\"$1\"\n"
        "  shift\n"
        "  : > \"$file\"\n"
        "else\n"
        "  file=\"$1\"\n"
        "  shift\n"
        "fi\n"
        "printf '%s:%s\\n' \"$1\" \"hash\" >> \"$file\"\n",
        encoding="utf-8",
    )
    stub.chmod(0o755)


def _sections(acl: str) -> dict[str, list[str]]:
    sections: dict[str, list[str]] = {}
    current = None
    for raw in acl.splitlines():
        line = raw.strip()
        if line.startswith("user "):
            current = line.split(" ", 1)[1]
            sections[current] = []
        elif current and line and not line.startswith("#"):
            sections[current].append(line)
    return sections


class SplitAccountAclTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sh = _find_sh()
        if sh is None:
            raise unittest.SkipTest("需要 sh 才能执行 shell 合同测试")
        cls.tmp = tempfile.TemporaryDirectory()
        root = Path(cls.tmp.name)
        bin_dir = root / "bin"
        bin_dir.mkdir()
        _write_stub(bin_dir)

        env = os.environ.copy()
        env.update(
            {
                "PATH": os.pathsep.join(
                    [
                        str(bin_dir),
                        str(Path(sh).parent),
                        env.get("PATH", ""),
                    ]
                ),
                "MQTT_TOPIC_PREFIX": PREFIX,
                "MQTT_GATEWAY_ID": GATEWAY,
                "MQTT_BACKEND_USER": "backend",
                "MQTT_BACKEND_PASSWORD": "Bk7_qz2LmN9pXr4t",
                "MQTT_GATEWAY_USER": "gateway",
                "MQTT_GATEWAY_PASSWORD": "Gw4_vT8sKp2Nc6Ry",
                "MQTT_ENABLE_LEGACY_ACCOUNT": "false",
                "MQTT_PASSWORD_FILE": (root / "password.txt").as_posix(),
                "MQTT_ACL_FILE": (root / "acl.conf").as_posix(),
            }
        )
        result = subprocess.run(
            [sh, SCRIPT.as_posix()],
            env=env,
            cwd=root,
            capture_output=True,
            text=True,
            timeout=30,
        )
        assert result.returncode == 0, result.stderr
        cls.acl = (root / "acl.conf").read_text(encoding="utf-8")
        cls.sections = _sections(cls.acl)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_backend_reads_all_uplink_topics(self):
        lines = self.sections["backend"]
        for topic in (
            f"topic read {PREFIX}/+/nodes/+/telemetry",
            f"topic read {PREFIX}/+/nodes/+/status",
            f"topic read {PREFIX}/+/nodes/+/rf_policy",
            f"topic read {PREFIX}/+/nodes/+/cmd_ack",
            f"topic read {PREFIX}/+/alert",
            f"topic read {PREFIX}/+/discovery",
            f"topic read {PREFIX}/+/rule/ack",
            f"topic read {PREFIX}/+/rule_event",
        ):
            self.assertIn(topic, lines)

    def test_backend_writes_commands_and_rule_set(self):
        lines = self.sections["backend"]
        self.assertIn(f"topic write {PREFIX}/+/nodes/+/cmd", lines)
        self.assertIn(f"topic write {PREFIX}/+/rule/set/+", lines)

    def test_gateway_writes_own_uplink_topics(self):
        lines = self.sections["gateway"]
        for suffix in (
            "nodes/+/telemetry",
            "nodes/+/status",
            "nodes/+/rf_policy",
            "nodes/+/cmd_ack",
            "alert",
            "discovery",
            "rule/ack",
            "rule_event",
        ):
            self.assertIn(f"topic write {PREFIX}/{GATEWAY}/{suffix}", lines)

    def test_gateway_reads_own_commands_and_rule_set(self):
        lines = self.sections["gateway"]
        self.assertIn(f"topic read {PREFIX}/{GATEWAY}/nodes/+/cmd", lines)
        self.assertIn(f"topic read {PREFIX}/{GATEWAY}/rule/set/+", lines)


if __name__ == "__main__":
    unittest.main()
