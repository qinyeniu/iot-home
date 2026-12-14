"""规则配置 REST API。

职责（架构文档 §2.3）：
- 规则唯一持久化权威存储（只存配置，不跑实时判断）；
- 配置变更后通过 MQTT ``rule/set/<rule_id>`` 下发给网关执行。
"""

import logging
from datetime import datetime
from typing import Any, List, Optional

from fastapi import APIRouter, Depends, HTTPException, Query
from pydantic import BaseModel, ConfigDict, Field, StrictInt
from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession

from app.models.database import Device, Rule
from app.models.session import get_session
from app.services.actuator_capabilities import actuator_for_command
from app.services.capabilities import get_capabilities
from app.services.mqtt import mqtt_service
from app.services.rule_dispatch import (
    RULE_OP_DELETE,
    RULE_OP_DISABLE,
    RULE_OP_ENABLE,
    RULE_OP_UPSERT,
    publish_rule_set,
    validate_rule_fits_firmware,
)
from app.services.rule_schema import (
    RuleSchemaError,
    normalize_action_payload,
    normalize_conditions,
    normalize_node_id,
)

router = APIRouter(prefix="/api/rules", tags=["规则管理"])

logger = logging.getLogger(__name__)

SUPPORTED_ACTION_TYPES = frozenset({"command", "alert", "delay"})
# 与网关规则桥 ``gateway_rule_command_exec()`` 保持一致；不在集合内的
# 命令网关必然拒绝，配置阶段直接失败，避免“配置成功但永远不执行”。
SUPPORTED_RULE_COMMANDS = frozenset(
    {"on", "off", "toggle", "relay", "buzzer", "fan", "servo", "ws2812"}
)
SWITCH_RULE_COMMANDS = frozenset({"on", "off", "toggle", "relay"})
MAX_RULE_ACTIONS = 32


# ---------- Pydantic 模型 ----------

class RuleCondition(BaseModel):
    """单个条件（架构 §4.1 条件类型预留 metric/time_window/device_status/event）。"""

    type: str = "metric"
    device: Optional[str] = None
    metric: Optional[str] = None
    operator: Optional[str] = None
    value: Any = None
    duration_sec: Optional[int] = None
    start: Optional[str] = None
    end: Optional[str] = None
    timezone: Optional[str] = None


class RuleAction(BaseModel):
    """单个动作（架构预留 command/delay/webhook/scene）。"""

    type: str = "command"
    device: Optional[str] = None
    command: Optional[str] = None
    payload: dict[str, Any] = Field(default_factory=dict)
    delay_ms: Optional[StrictInt] = None


class RuleConditions(BaseModel):
    """条件组：all/any 嵌套。"""

    all: Optional[List[RuleCondition]] = None
    any: Optional[List[RuleCondition]] = None


class RuleCreate(BaseModel):
    """创建规则请求。"""

    gateway_id: str = Field(..., description="目标网关ID，如 gw-001")
    name: str = Field(..., min_length=1, max_length=128)
    priority: int = Field(0, description="优先级，值越大越优先")
    scope: str = Field("gateway", pattern="^(node|gateway)$")
    target: Optional[str] = None
    conditions: RuleConditions
    actions: List[RuleAction] = Field(..., min_length=1)
    enabled: bool = True


class RuleUpdate(BaseModel):
    """更新规则请求（version 由服务端自增）。"""

    name: Optional[str] = Field(None, min_length=1, max_length=128)
    priority: Optional[int] = None
    scope: Optional[str] = Field(None, pattern="^(node|gateway)$")
    target: Optional[str] = None
    conditions: Optional[RuleConditions] = None
    actions: Optional[List[RuleAction]] = Field(None, min_length=1)
    enabled: Optional[bool] = None


class RuleResponse(BaseModel):
    """规则响应。"""

    rule_id: str
    gateway_id: str
    name: str
    version: int
    enabled: bool
    priority: int
    scope: str
    target: Optional[str]
    conditions: dict[str, Any]
    actions: List[dict[str, Any]]
    created_at: datetime
    updated_at: datetime
    mqtt_published: bool = False
    mqtt_op: Optional[str] = None

    model_config = ConfigDict(from_attributes=True)


class RuleResyncResponse(BaseModel):
    """全量重发结果；失败的规则 ID 单独列出。"""

    gateway_id: str
    total: int
    published: int
    failed: List[str] = Field(default_factory=list)


# ---------- 辅助函数 ----------

async def _load_rule(session: AsyncSession, rule_id: str) -> Rule:
    rule = await session.get(Rule, rule_id)
    if rule is None or rule.deleted:
        raise HTTPException(status_code=404, detail="规则不存在")
    return rule


def _next_rule_id(gateway_id: str, existing_ids: set[str]) -> str:
    """生成 ``{gateway_id}-rule-{4位}`` 规则ID。"""
    n = 1
    while True:
        candidate = f"{gateway_id}-rule-{n:04d}"
        if candidate not in existing_ids:
            return candidate
        n += 1


def _rule_to_dict(rule: Rule) -> dict[str, Any]:
    return {
        "rule_id": rule.id,
        "gateway_id": rule.gateway_id,
        "name": rule.name,
        "version": rule.version,
        "enabled": rule.enabled,
        "priority": rule.priority,
        "scope": rule.scope,
        "target": rule.target,
        "conditions": rule.conditions,
        "actions": rule.actions,
        "created_at": rule.created_at.isoformat(),
        "updated_at": rule.updated_at.isoformat(),
    }


def _ensure_firmware_rule_fits(rule: dict[str, Any]) -> None:
    """规则必须在网关 512 B 缓冲区内，否则拒绝入库。"""
    try:
        validate_rule_fits_firmware(rule)
    except ValueError as exc:
        raise HTTPException(status_code=422, detail=str(exc)) from exc


def _normalize_rule_conditions(
    conditions: Any,
    gateway_id: str,
) -> dict[str, Any]:
    """把条件别名归一为固件可执行格式，非法结构返回 422。"""
    try:
        return normalize_conditions(conditions, gateway_id=gateway_id)
    except RuleSchemaError as exc:
        raise HTTPException(status_code=422, detail=str(exc)) from exc


async def _validate_condition_devices(
    session: AsyncSession,
    gateway_id: str,
    conditions: dict[str, Any],
) -> None:
    """条件目标设备必须已注册且属于当前网关。"""
    group = conditions.get("all") or conditions.get("any") or []
    device_ids = [
        f"{gateway_id}-{condition.get('device')}"
        for condition in group
        if isinstance(condition, dict)
    ]
    if not device_ids:
        return

    result = await session.execute(
        select(Device.id).where(
            Device.id.in_(device_ids),
            Device.parent_id == gateway_id,
        )
    )
    known = set(result.scalars())
    for device_id in device_ids:
        if device_id not in known:
            raise HTTPException(
                status_code=422,
                detail=(
                    f"条件目标设备不存在或不属于网关 "
                    f"{gateway_id}: {device_id}"
                ),
            )


async def _validate_rule_actions(
    session: AsyncSession,
    gateway_id: str,
    actions: list[dict[str, Any]],
) -> None:
    """拒绝固件无法执行或缺少必要字段的动作。"""
    if not isinstance(actions, list) or not actions:
        raise HTTPException(status_code=422, detail="规则至少需要一个动作")
    if len(actions) > MAX_RULE_ACTIONS:
        raise HTTPException(
            status_code=422,
            detail=f"规则动作不能超过 {MAX_RULE_ACTIONS} 个",
        )

    for index, action in enumerate(actions, start=1):
        if not isinstance(action, dict):
            raise HTTPException(
                status_code=422, detail=f"动作 {index} 必须是对象"
            )
        action_type = action.get("type", "command")
        if action_type not in SUPPORTED_ACTION_TYPES:
            raise HTTPException(
                status_code=422,
                detail=f"动作 {index} 类型不支持: {action_type}",
            )
        if action_type == "delay":
            delay_ms = action.get("delay_ms")
            if (
                isinstance(delay_ms, bool)
                or not isinstance(delay_ms, int)
                or not 1 <= delay_ms <= 86400000
            ):
                raise HTTPException(
                    status_code=422,
                    detail=(
                        f"动作 {index} delay_ms 必须是 1-86400000 的整数"
                    ),
                )
            continue
        if action_type != "command":
            continue

        raw_device = action.get("device")
        try:
            node_id = normalize_node_id(
                raw_device, f"动作 {index} device"
            )
        except RuleSchemaError as exc:
            raise HTTPException(status_code=422, detail=str(exc)) from exc
        if isinstance(raw_device, str):
            candidate = raw_device.strip().lower()
            gateway_prefix = f"{gateway_id.strip().lower()}-"
            if "-zb-" in candidate and not candidate.startswith(gateway_prefix):
                raise HTTPException(
                    status_code=422,
                    detail=(
                        f"动作 {index} 设备不属于网关 {gateway_id}: "
                        f"{raw_device}"
                    ),
                )
        action["device"] = node_id

        command = action.get("command")
        if not isinstance(command, str) or not 1 <= len(command) <= 64:
            raise HTTPException(
                status_code=422,
                detail=f"动作 {index} 需要 1-64 字符的 command",
            )
        if command not in SUPPORTED_RULE_COMMANDS:
            raise HTTPException(
                status_code=422,
                detail=f"动作 {index} command 不支持: {command}",
            )
        try:
            normalize_action_payload(
                command, action.get("payload"), index
            )
        except RuleSchemaError as exc:
            raise HTTPException(status_code=422, detail=str(exc)) from exc

        device_id = f"{gateway_id}-{node_id}"
        if len(device_id) > 64:
            raise HTTPException(
                status_code=422,
                detail=f"动作 {index} 目标设备ID过长",
            )
        known = await session.scalar(
            select(Device.id).where(
                Device.id == device_id,
                Device.parent_id == gateway_id,
            )
        )
        if known is None:
            raise HTTPException(
                status_code=422,
                detail=(
                    f"动作 {index} 目标设备不存在或不属于网关 "
                    f"{gateway_id}: {device_id}"
                ),
            )
        if command in SWITCH_RULE_COMMANDS:
            capabilities = await get_capabilities(session, device_id)
            if not capabilities.get("switch"):
                raise HTTPException(
                    status_code=422,
                    detail=(
                        f"动作 {index} 目标设备不具备开关能力: "
                        f"{device_id}"
                    ),
                )
        actuator = actuator_for_command(command)
        if actuator is not None and actuator != "relay":
            capabilities = await get_capabilities(session, device_id)
            supported = (
                capabilities.get("actuators", {})
                .get(actuator, {})
                .get("supported")
            )
            if not supported:
                raise HTTPException(
                    status_code=422,
                    detail=(
                        f"动作 {index} 目标设备不具备 {actuator} 能力: "
                        f"{device_id}"
                    ),
                )


def _response(rule: Rule, published: bool = False, op: Optional[str] = None) -> RuleResponse:
    """从 Rule 构造响应对象（rule_id 映射自 id 字段）。"""
    data = _rule_to_dict(rule)
    resp = RuleResponse.model_validate(data)
    resp.mqtt_published = published
    resp.mqtt_op = op
    return resp


# ---------- REST 端点 ----------

@router.get("", response_model=List[RuleResponse])
async def list_rules(
    gateway_id: Optional[str] = Query(None, description="按网关过滤"),
    include_deleted: bool = Query(False, description="是否包含已删除规则"),
    session: AsyncSession = Depends(get_session),
):
    """列出规则（默认排除软删除）。"""
    query = select(Rule).order_by(Rule.created_at.desc())
    if gateway_id:
        query = query.where(Rule.gateway_id == gateway_id)
    if not include_deleted:
        query = query.where(Rule.deleted == False)  # noqa: E712
    result = await session.execute(query)
    rules = result.scalars().all()

    return [_response(rule) for rule in rules]


@router.post("/resync", response_model=RuleResyncResponse)
async def resync_rules(
    gateway_id: str = Query(..., description="目标网关ID，如 gw-001"),
    session: AsyncSession = Depends(get_session),
):
    """把该网关所有未删除规则重新发布为 retained upsert。

    用于网关 NVS 被擦除、或从旧单主题协议迁移到逐规则主题后的收敛。
    不修改数据库、不递增版本号。
    """
    result = await session.execute(
        select(Rule)
        .where(
            Rule.gateway_id == gateway_id,
            Rule.deleted == False,  # noqa: E712
        )
        .order_by(Rule.created_at.asc())
    )
    rules = result.scalars().all()

    failed: List[str] = []
    published = 0
    for rule in rules:
        ok = await publish_rule_set(
            gateway_id,
            RULE_OP_UPSERT,
            _rule_to_dict(rule),
            client=mqtt_service.client,
        )
        if ok:
            published += 1
        else:
            failed.append(rule.id)

    return RuleResyncResponse(
        gateway_id=gateway_id,
        total=len(rules),
        published=published,
        failed=failed,
    )


@router.post("", response_model=RuleResponse, status_code=201)
async def create_rule(
    request: RuleCreate,
    session: AsyncSession = Depends(get_session),
):
    """创建规则并下发给网关（op=upsert）。"""
    # 生成规则ID：同网关内递增
    result = await session.execute(
        select(Rule.id).where(Rule.gateway_id == request.gateway_id)
    )
    existing_ids = {row[0] for row in result.all()}
    rule_id = _next_rule_id(request.gateway_id, existing_ids)

    conditions = _normalize_rule_conditions(
        request.conditions.model_dump(),
        request.gateway_id,
    )
    await _validate_condition_devices(
        session, request.gateway_id, conditions
    )
    actions = [a.model_dump() for a in request.actions]
    await _validate_rule_actions(session, request.gateway_id, actions)
    _ensure_firmware_rule_fits(
        {
            "rule_id": rule_id,
            "version": 1,
            "enabled": request.enabled,
            "priority": request.priority,
            "scope": request.scope,
            "target": request.target or request.gateway_id,
            "conditions": conditions,
            "actions": actions,
        }
    )

    rule = Rule(
        id=rule_id,
        gateway_id=request.gateway_id,
        name=request.name,
        version=1,
        enabled=request.enabled,
        priority=request.priority,
        scope=request.scope,
        target=request.target or request.gateway_id,
        conditions=conditions,
        actions=actions,
    )
    session.add(rule)
    await session.commit()
    await session.refresh(rule)

    rule_dict = _rule_to_dict(rule)
    published = await publish_rule_set(
        request.gateway_id, RULE_OP_UPSERT, rule_dict, client=mqtt_service.client
    )

    return _response(rule, published=published, op=RULE_OP_UPSERT)


@router.get("/{rule_id}", response_model=RuleResponse)
async def get_rule(
    rule_id: str,
    session: AsyncSession = Depends(get_session),
):
    """获取单条规则。"""
    rule = await _load_rule(session, rule_id)
    return _response(rule)


@router.put("/{rule_id}", response_model=RuleResponse)
async def update_rule(
    rule_id: str,
    request: RuleUpdate,
    session: AsyncSession = Depends(get_session),
):
    """更新规则（version+1）并下发给网关（op=upsert）。"""
    rule = await _load_rule(session, rule_id)

    candidate = {
        "rule_id": rule.id,
        "version": rule.version,
        "enabled": rule.enabled,
        "priority": rule.priority,
        "scope": rule.scope,
        "target": rule.target,
        "conditions": rule.conditions,
        "actions": rule.actions,
    }
    if request.enabled is not None:
        candidate["enabled"] = request.enabled
    if request.priority is not None:
        candidate["priority"] = request.priority
    if request.scope is not None:
        candidate["scope"] = request.scope
    if request.target is not None:
        candidate["target"] = request.target
    if request.conditions is not None:
        candidate["conditions"] = request.conditions.model_dump()
    if request.actions is not None:
        candidate["actions"] = [a.model_dump() for a in request.actions]
    candidate["conditions"] = _normalize_rule_conditions(
        candidate["conditions"], rule.gateway_id
    )
    await _validate_condition_devices(
        session, rule.gateway_id, candidate["conditions"]
    )
    await _validate_rule_actions(
        session, rule.gateway_id, candidate["actions"]
    )
    _ensure_firmware_rule_fits(candidate)

    if request.name is not None:
        rule.name = request.name
    if request.priority is not None:
        rule.priority = request.priority
    if request.scope is not None:
        rule.scope = request.scope
    if request.target is not None:
        rule.target = request.target
    rule.conditions = candidate["conditions"]
    if request.actions is not None:
        rule.actions = candidate["actions"]
    if request.enabled is not None:
        rule.enabled = request.enabled
    rule.version += 1
    rule.updated_at = datetime.now()
    await session.commit()
    await session.refresh(rule)

    rule_dict = _rule_to_dict(rule)
    published = await publish_rule_set(
        rule.gateway_id, RULE_OP_UPSERT, rule_dict, client=mqtt_service.client
    )

    return _response(rule, published=published, op=RULE_OP_UPSERT)


@router.delete("/{rule_id}", response_model=RuleResponse)
async def delete_rule(
    rule_id: str,
    session: AsyncSession = Depends(get_session),
):
    """软删除规则并下发删除（op=delete）。"""
    rule = await _load_rule(session, rule_id)
    rule.deleted = True
    rule.enabled = False
    rule.updated_at = datetime.now()
    await session.commit()
    await session.refresh(rule)

    rule_dict = _rule_to_dict(rule)
    published = await publish_rule_set(
        rule.gateway_id, RULE_OP_DELETE, rule_dict, client=mqtt_service.client
    )

    return _response(rule, published=published, op=RULE_OP_DELETE)


@router.post("/{rule_id}/enable", response_model=RuleResponse)
async def enable_rule(
    rule_id: str,
    session: AsyncSession = Depends(get_session),
):
    """启用规则并下发（op=enable）。"""
    rule = await _load_rule(session, rule_id)
    if rule.enabled:
        return _response(rule)

    rule.enabled = True
    rule.version += 1
    rule.updated_at = datetime.now()
    await session.commit()
    await session.refresh(rule)

    rule_dict = _rule_to_dict(rule)
    published = await publish_rule_set(
        rule.gateway_id, RULE_OP_ENABLE, rule_dict, client=mqtt_service.client
    )

    return _response(rule, published=published, op=RULE_OP_ENABLE)


@router.post("/{rule_id}/disable", response_model=RuleResponse)
async def disable_rule(
    rule_id: str,
    session: AsyncSession = Depends(get_session),
):
    """停用规则并下发（op=disable）。"""
    rule = await _load_rule(session, rule_id)
    if not rule.enabled:
        return _response(rule)

    rule.enabled = False
    rule.version += 1
    rule.updated_at = datetime.now()
    await session.commit()
    await session.refresh(rule)

    rule_dict = _rule_to_dict(rule)
    published = await publish_rule_set(
        rule.gateway_id, RULE_OP_DISABLE, rule_dict, client=mqtt_service.client
    )

    return _response(rule, published=published, op=RULE_OP_DISABLE)
