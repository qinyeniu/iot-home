"""用节点物理状态回报确认规则执行。"""

from datetime import datetime, timedelta
from typing import Optional

from sqlalchemy import select, update
from sqlalchemy.ext.asyncio import AsyncSession

from app.models.database import Command, Device, RuleExecution
from app.services.command_ack import SWITCH_COMMANDS, expected_switch_state
from app.services.rule_schema import RuleSchemaError, normalize_node_id

RULE_CONFIRM_WINDOW_SECONDS = 60


def _targets_node(value: object, gateway_id: str, node_id: str) -> bool:
    """判断动作设备是否为当前网关下的目标节点。

    规则历史数据可能保存完整设备 ID（``gw-001-zb-9f70``），而网关
    状态回报使用短 ID（``zb-9f70``）。完整 ID 必须属于当前网关，避免
    跨网关同名短地址被误确认。
    """
    if not isinstance(value, str) or not value:
        return False
    if value == node_id:
        return True
    try:
        normalized = normalize_node_id(value)
    except RuleSchemaError:
        return False
    if normalized != node_id:
        return False
    return value.startswith(f"{gateway_id}-")


async def record_rule_action_commands(
    session: AsyncSession,
    gateway_id: str,
    rule_id: str,
    execution_id: str,
    actions: object,
    results: object,
    received_at: datetime,
) -> list[Command]:
    """把网关已下发的 command 动作补成 Command 审计行。

    规则动作在网关本地走 ZCL，不经过云端命令 API。这里只记录网关已接受
    并下发的事实：开关命令保持 sent，等待 on_off 遥测做物理确认；非开关
    命令没有物理反馈，接受即 acknowledged。被拒绝的动作记为 failed。
    """
    if not isinstance(actions, list) or not isinstance(results, list):
        return []

    created: list[Command] = []
    for index, action in enumerate(actions):
        if index >= len(results):
            break
        if not isinstance(action, dict):
            continue
        result = results[index]
        if not isinstance(result, dict):
            continue
        if action.get("type", "command") != "command":
            continue
        accepted = result.get("accepted")
        if not isinstance(accepted, bool):
            continue

        node_id = action.get("device")
        command_name = action.get("command")
        if not isinstance(node_id, str) or not node_id:
            continue
        if not isinstance(command_name, str) or not 1 <= len(command_name) <= 64:
            continue

        device_id = (
            node_id
            if node_id.startswith(f"{gateway_id}-")
            else f"{gateway_id}-{node_id}"
        )
        if len(device_id) > 64:
            continue

        # 只接受本网关下的已注册节点，避免跨网关伪造或外键失败。
        known = await session.scalar(
            select(Device.id).where(
                Device.id == device_id,
                Device.parent_id == gateway_id,
            )
        )
        if known is None:
            continue

        payload = action.get("payload")
        if not isinstance(payload, dict):
            payload = None

        if not accepted:
            status = "failed"
            error = "rule_action_rejected"
            sent_at = None
            accepted_at = None
            acknowledged_at = None
        else:
            error = None
            sent_at = received_at
            accepted_at = received_at
            if command_name in SWITCH_COMMANDS:
                status = "sent"
                acknowledged_at = None
            else:
                status = "acknowledged"
                acknowledged_at = received_at

        command = Command(
            device_id=device_id,
            command=command_name,
            payload=payload,
            request_id=f"{execution_id}:{index}"[:80],
            source="rule",
            rule_id=rule_id,
            execution_id=execution_id,
            error=error,
            status=status,
            sent_at=sent_at,
            accepted_at=accepted_at,
            acknowledged_at=acknowledged_at,
        )
        session.add(command)
        created.append(command)

    return created


async def confirm_rule_executions(
    session: AsyncSession,
    gateway_id: str,
    node_id: str,
    observed_state: int,
    observed_at: datetime,
) -> Optional[RuleExecution]:
    """把最近一条动作与该状态匹配的规则执行置为 confirmed。

    只确认窗口内最新一条匹配执行，避免同一状态变化认领多条历史记录。
    toggle 无法仅凭最终状态推断期望值，不参与自动确认。
    """
    if observed_state not in (0, 1):
        return None

    window_start = observed_at - timedelta(
        seconds=RULE_CONFIRM_WINDOW_SECONDS
    )
    result = await session.execute(
        select(RuleExecution)
        .where(
            RuleExecution.gateway_id == gateway_id,
            RuleExecution.status.in_(("dispatched", "partial")),
            RuleExecution.confirmed_at.is_(None),
            RuleExecution.received_at >= window_start,
            RuleExecution.received_at <= observed_at,
        )
        .order_by(
            RuleExecution.received_at.desc(), RuleExecution.id.desc()
        )
        .limit(20)
    )

    for execution in result.scalars():
        actions = execution.actions
        if not isinstance(actions, list):
            continue
        command_actions = [
            action
            for action in actions
            if isinstance(action, dict)
            and action.get("type", "command") == "command"
        ]
        if not command_actions:
            continue
        # 一次物理状态只能证明一个开关动作；多开关动作不猜测归属。
        switch_actions = [
            action
            for action in command_actions
            if expected_switch_state(
                action.get("command"), None, action.get("payload")
            )
            is not None
        ]
        if len(switch_actions) != 1:
            continue
        action = switch_actions[0]
        if not _targets_node(action.get("device"), gateway_id, node_id):
            continue
        expected_state = expected_switch_state(
            action.get("command"), None, action.get("payload")
        )
        if expected_state is None or expected_state != observed_state:
            continue

        await session.execute(
            update(Command)
            .where(
                Command.execution_id == execution.execution_id,
                Command.device_id == f"{gateway_id}-{node_id}",
                Command.command == action.get("command"),
                Command.status.in_(("sent", "acknowledged")),
            )
            .values(
                status="acknowledged",
                acknowledged_at=observed_at,
                confirmed_at=observed_at,
            )
        )
        execution.confirmed_at = observed_at
        # 风扇/蜂鸣器/舵机/WS2812 无物理回读，整条执行只能记 partial。
        if len(switch_actions) < len(command_actions):
            execution.status = "partial"
        else:
            execution.status = "confirmed"
        await session.flush()
        return execution

    return None
