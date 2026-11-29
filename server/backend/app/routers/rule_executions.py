"""规则执行审计 REST API（只读）。"""

from datetime import datetime
from typing import Any, List, Optional

from fastapi import APIRouter, Depends, HTTPException, Query
from pydantic import BaseModel, ConfigDict
from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession

from app.models.database import Command, RuleExecution
from app.models.session import get_session

router = APIRouter(prefix="/api/rule-executions", tags=["规则执行"])

EXECUTION_STATUSES = frozenset(
    {"dispatched", "partial", "failed", "confirmed"}
)


class RuleExecutionResponse(BaseModel):
    execution_id: str
    gateway_id: str
    rule_id: str
    rule_version: Optional[int] = None
    trigger_device: Optional[str] = None
    trigger_snapshot: Optional[dict[str, Any]] = None
    trigger_condition: Optional[dict[str, Any]] = None
    actions: Optional[List[Any]] = None
    results: Optional[List[Any]] = None
    status: str
    error: Optional[str] = None
    gw_uptime_ms: Optional[int] = None
    event_ts: Optional[datetime] = None
    received_at: datetime
    confirmed_at: Optional[datetime] = None

    model_config = ConfigDict(from_attributes=True)


class RuleCommandResponse(BaseModel):
    id: int
    device_id: str
    command: str
    payload: Optional[dict[str, Any]] = None
    status: str
    source: str
    rule_id: Optional[str] = None
    execution_id: Optional[str] = None
    error: Optional[str] = None
    sent_at: Optional[datetime] = None
    accepted_at: Optional[datetime] = None
    acknowledged_at: Optional[datetime] = None
    confirmed_at: Optional[datetime] = None

    model_config = ConfigDict(from_attributes=True)


@router.get("", response_model=List[RuleExecutionResponse])
async def list_rule_executions(
    gateway_id: Optional[str] = Query(None, description="按网关过滤"),
    rule_id: Optional[str] = Query(None, description="按规则过滤"),
    status: Optional[str] = Query(None, description="按状态过滤"),
    offset: int = Query(0, ge=0, description="跳过条数"),
    limit: int = Query(50, ge=1, le=500, description="返回条数限制"),
    session: AsyncSession = Depends(get_session),
):
    if status is not None and status not in EXECUTION_STATUSES:
        raise HTTPException(
            status_code=422,
            detail="status 必须是 dispatched/partial/failed/confirmed",
        )
    query = select(RuleExecution)
    if gateway_id:
        query = query.where(RuleExecution.gateway_id == gateway_id)
    if rule_id:
        query = query.where(RuleExecution.rule_id == rule_id)
    if status:
        query = query.where(RuleExecution.status == status)
    query = query.order_by(
        RuleExecution.received_at.desc(), RuleExecution.id.desc()
    ).offset(offset).limit(limit)

    result = await session.execute(query)
    return result.scalars().all()


@router.get("/{execution_id}", response_model=RuleExecutionResponse)
async def get_rule_execution(
    execution_id: str,
    session: AsyncSession = Depends(get_session),
):
    result = await session.execute(
        select(RuleExecution).where(
            RuleExecution.execution_id == execution_id
        )
    )
    execution = result.scalar_one_or_none()
    if execution is None:
        raise HTTPException(status_code=404, detail="规则执行记录不存在")
    return execution


@router.get(
    "/{execution_id}/commands",
    response_model=List[RuleCommandResponse],
)
async def list_execution_commands(
    execution_id: str,
    session: AsyncSession = Depends(get_session),
):
    """列出同一次规则执行产生的命令审计行。"""
    exists = await session.scalar(
        select(RuleExecution.id).where(
            RuleExecution.execution_id == execution_id
        )
    )
    if exists is None:
        raise HTTPException(status_code=404, detail="规则执行记录不存在")

    result = await session.execute(
        select(Command)
        .where(Command.execution_id == execution_id)
        .order_by(Command.id)
    )
    return result.scalars().all()
