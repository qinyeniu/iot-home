"""用节点物理状态回报确认规则执行。"""

from datetime import datetime, timedelta
from typing import Optional

from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession

from app.models.database import RuleExecution

CONFIRMABLE_COMMANDS = {"on": 1, "off": 0}
RULE_CONFIRM_WINDOW_SECONDS = 60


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
        for action in actions:
            if not isinstance(action, dict):
                continue
            if action.get("type") != "command":
                continue
            if action.get("device") != node_id:
                continue
            if CONFIRMABLE_COMMANDS.get(action.get("command")) != observed_state:
                continue

            execution.status = "confirmed"
            execution.confirmed_at = observed_at
            await session.flush()
            return execution

    return None
