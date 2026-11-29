"""规则联动部署后冒烟测试（仅使用标准库）。

流程：
1. 检查云端健康与 MQTT；
2. 创建一条无副作用规则：节点 A 温度 > 0 -> 节点 B 蜂鸣器关闭；
3. 轮询 /api/rule-executions，确认规则事件已入库；
4. 查询关联 commands，确认审计行；
5. 无论成功失败都删除测试规则。

蜂鸣器没有物理状态回读，状态必须是 dispatched/partial/failed；
若云端把它标成 confirmed，脚本会失败，避免“命令接受”被伪装成
“物理确认”。
"""

import argparse
import json
import sys
import time
from datetime import datetime
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")


def _request(method, url, body=None, timeout=40):
    data = None
    headers = {"Accept": "application/json"}
    if body is not None:
        data = json.dumps(body, ensure_ascii=False).encode("utf-8")
        headers["Content-Type"] = "application/json; charset=utf-8"
    req = Request(url, data=data, headers=headers, method=method)
    try:
        with urlopen(req, timeout=timeout) as resp:
            raw = resp.read()
            return resp.status, json.loads(raw) if raw else None
    except HTTPError as exc:
        raw = exc.read()
        try:
            payload = json.loads(raw) if raw else None
        except json.JSONDecodeError:
            payload = raw.decode("utf-8", "replace")
        return exc.code, payload
    except URLError as exc:
        raise RuntimeError(f"无法连接 {url}: {exc.reason}") from exc


def _build_rule(args):
    return {
        "gateway_id": args.gateway,
        "name": f"SMOKE-RULE-LINK-{datetime.now():%Y%m%d-%H%M%S}",
        "priority": 100,
        "scope": "gateway",
        "target": args.gateway,
        "enabled": True,
        "conditions": {
            "all": [
                {
                    "type": "metric",
                    "device": args.trigger_device,
                    "metric": "temperature",
                    "operator": "gt",
                    "value": 0,
                }
            ]
        },
        "actions": [
            {
                "type": "command",
                "device": args.target_device,
                "command": "buzzer",
                "payload": {"value": 0},
            }
        ],
    }


def _wait_for_execution(base, rule_id, timeout, interval):
    deadline = time.time() + timeout
    last_error = None
    while time.time() < deadline:
        url = f"{base}/api/rule-executions?rule_id={rule_id}&limit=5"
        status, payload = _request("GET", url)
        if status == 404:
            return None, "DEPLOY_REQUIRED"
        if status != 200:
            last_error = f"HTTP {status}: {payload}"
        elif isinstance(payload, list):
            for item in payload:
                if item.get("rule_id") == rule_id:
                    return item, None
            last_error = "尚未出现规则执行记录"
        else:
            last_error = f"响应不是列表: {payload!r}"
        time.sleep(interval)
    return None, last_error or "等待超时"


def main():
    parser = argparse.ArgumentParser(description="规则联动部署后冒烟测试")
    parser.add_argument(
        "--base-url", default="http://8.163.110.27:8000",
        help="云端 API 根地址",
    )
    parser.add_argument("--gateway", default="gw-001")
    parser.add_argument("--trigger-device", default="zb-941c")
    parser.add_argument("--target-device", default="zb-9f70")
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--interval", type=int, default=5)
    parser.add_argument(
        "--keep-rule", action="store_true",
        help="保留测试规则（默认总是删除）",
    )
    args = parser.parse_args()
    base = args.base_url.rstrip("/")
    rule_id = None
    exit_code = 1

    try:
        status, health = _request("GET", f"{base}/api/health")
        print(f"health: HTTP {status} {health}")
        if status != 200 or not isinstance(health, dict):
            print("FAIL: 健康检查失败")
            return 1
        if health.get("mqtt_connected") is not True:
            print("FAIL: 云端 MQTT 未连接")
            return 1

        status, created = _request("POST", f"{base}/api/rules", _build_rule(args))
        print(f"create rule: HTTP {status}")
        if status != 201 or not isinstance(created, dict):
            print(f"FAIL: 创建规则失败: {created}")
            return 1
        rule_id = created.get("rule_id")
        print(
            f"rule_id={rule_id} published={created.get('mqtt_published')} "
            f"op={created.get('mqtt_op')}"
        )

        execution, reason = _wait_for_execution(
            base, rule_id, args.timeout, args.interval
        )
        if execution is None:
            if reason == "DEPLOY_REQUIRED":
                print(
                    "FAIL: /api/rule-executions 返回 404，后端新代码尚未部署"
                )
                return 2
            print(f"FAIL: 未等到规则执行: {reason}")
            return 1

        execution_id = execution.get("execution_id")
        status_name = execution.get("status")
        print(
            f"execution={execution_id} status={status_name} "
            f"trigger_device={execution.get('trigger_device')}"
        )
        print(
            "trigger_condition="
            + json.dumps(
                execution.get("trigger_condition"), ensure_ascii=False
            )
        )
        if status_name == "confirmed":
            print(
                "FAIL: 蜂鸣器无物理回读，不应被标为 confirmed"
            )
            return 1
        if status_name not in {"dispatched", "partial", "failed"}:
            print(f"FAIL: 非预期状态 {status_name}")
            return 1

        status, commands = _request(
            "GET", f"{base}/api/rule-executions/{execution_id}/commands"
        )
        print(f"commands: HTTP {status}")
        if status == 200 and isinstance(commands, list):
            print(f"command rows={len(commands)}")
            for row in commands:
                print(
                    f"  command={row.get('command')} "
                    f"status={row.get('status')} "
                    f"source={row.get('source')}"
                )
        else:
            print(f"WARN: 关联命令查询异常: {commands}")

        print("PASS: 规则已触发并写入执行审计")
        exit_code = 0
    except Exception as exc:  # noqa: BLE001 - CLI 顶层需要给出明确错误
        print(f"FAIL: {exc}")
        exit_code = 1
    finally:
        if rule_id and not args.keep_rule:
            try:
                status, deleted = _request(
                    "DELETE", f"{base}/api/rules/{rule_id}"
                )
                print(
                    f"delete rule: HTTP {status} "
                    f"published={deleted.get('mqtt_published') if isinstance(deleted, dict) else None} "
                    f"op={deleted.get('mqtt_op') if isinstance(deleted, dict) else None}"
                )
            except Exception as exc:  # noqa: BLE001
                print(f"WARN: 删除测试规则失败，请手动删除 {rule_id}: {exc}")
                exit_code = 1

    return exit_code


if __name__ == "__main__":
    sys.exit(main())
