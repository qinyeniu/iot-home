"""
数据库模型定义
使用 SQLAlchemy 2.0 异步模式
"""

from datetime import datetime
from typing import Optional
from sqlalchemy import Boolean, Column, String, DateTime, Enum, BigInteger, Float, Integer, JSON, ForeignKey, Index
from sqlalchemy.orm import declarative_base
from sqlalchemy.sql import func

Base = declarative_base()


class Device(Base):
    """设备表"""
    __tablename__ = "devices"
    
    id = Column(String(64), primary_key=True, comment="设备唯一标识")
    name = Column(String(128), nullable=False, comment="设备名称")
    type = Column(Enum("gateway", "sensor", "switch"), nullable=False, comment="设备类型")
    parent_id = Column(String(64), ForeignKey("devices.id", ondelete="CASCADE"), nullable=True, comment="父设备ID")
    status = Column(Enum("online", "offline", "unknown"), default="unknown", comment="设备状态")
    last_seen = Column(DateTime, nullable=True, comment="最后在线时间")
    created_at = Column(DateTime, default=func.now(), comment="创建时间")
    updated_at = Column(DateTime, default=func.now(), onupdate=func.now(), comment="更新时间")
    
    __table_args__ = (
        Index("idx_type", "type"),
        Index("idx_parent_id", "parent_id"),
        Index("idx_status", "status"),
        Index("idx_last_seen", "last_seen"),
        {"comment": "设备信息表"}
    )


class Metric(Base):
    """指标表"""
    __tablename__ = "metrics"
    
    id = Column(BigInteger().with_variant(Integer, "sqlite"), primary_key=True, autoincrement=True)
    device_id = Column(String(64), ForeignKey("devices.id", ondelete="CASCADE"), nullable=False, comment="设备ID")
    metric = Column(String(64), nullable=False, comment="指标名称")
    value = Column(Float, nullable=False, comment="指标值")
    ts = Column(DateTime(3), nullable=False, comment="设备时间戳（毫秒精度）")
    received_at = Column(DateTime(3), nullable=False, comment="服务端实际接收时间")
    created_at = Column(DateTime, default=func.now(), comment="记录创建时间")
    
    __table_args__ = (
        Index("idx_device_metric", "device_id", "metric"),
        Index("idx_ts", "ts"),
        Index("idx_device_ts", "device_id", "ts"),
        Index("idx_metric_history", "device_id", "metric", "received_at", "id"),
        {"comment": "指标数据表"}
    )


class Command(Base):
    """命令表"""
    __tablename__ = "commands"
    
    id = Column(BigInteger().with_variant(Integer, "sqlite"), primary_key=True, autoincrement=True)
    device_id = Column(String(64), ForeignKey("devices.id", ondelete="CASCADE"), nullable=False, comment="目标设备ID")
    command = Column(String(64), nullable=False, comment="命令名称")
    payload = Column(JSON, nullable=True, comment="命令参数")
    request_id = Column(String(80), nullable=True, comment="端到端请求ID")
    source = Column(String(16), nullable=False, default="api", comment="命令来源：manual/rule")
    rule_id = Column(String(80), nullable=True, comment="触发规则ID")
    execution_id = Column(String(80), nullable=True, comment="规则执行事件ID")
    error = Column(String(255), nullable=True, comment="失败原因")
    status = Column(Enum("pending", "sent", "acknowledged", "failed", "superseded", "timeout"), default="pending", comment="命令状态")
    created_at = Column(DateTime, default=func.now(), comment="创建时间")
    sent_at = Column(DateTime, nullable=True, comment="发送时间")
    accepted_at = Column(DateTime, nullable=True, comment="网关接受命令时间（cmd_ack）")
    acknowledged_at = Column(DateTime, nullable=True, comment="确认时间")
    confirmed_at = Column(DateTime, nullable=True, comment="物理状态确认时间")
    
    __table_args__ = (
        Index("idx_device_status", "device_id", "status"),
        Index("idx_created_at", "created_at"),
        Index("idx_command_outbox", "device_id", "status", "sent_at", "id"),
        Index("idx_command_request", "request_id"),
        Index("idx_command_execution", "execution_id"),
        {"comment": "设备命令表"}
    )


class ProcessedMessage(Base):
    '''Idempotency: a redelivered QoS1 message_id is processed only once.'''
    __tablename__ = "processed_messages"

    message_id = Column(String(80), primary_key=True, comment="unique message id")
    device_id = Column(String(64), nullable=False, comment="source device id")
    processed_at = Column(DateTime(3), nullable=False, comment="first processed time")

    __table_args__ = (
        Index("idx_pm_device_time", "device_id", "processed_at"),
        {"comment": "message idempotency table"},
    )


class Rule(Base):
    """规则配置表（云端权威存储，网关只缓存执行）。"""

    __tablename__ = "rules"

    id = Column(String(80), primary_key=True, comment="规则ID，如 gw-001-rule-0001")
    gateway_id = Column(String(64), nullable=False, comment="目标网关ID")
    name = Column(String(128), nullable=False, comment="规则名称")
    version = Column(Integer, nullable=False, default=1, comment="规则版本（乐观锁）")
    enabled = Column(Boolean, nullable=False, default=True, comment="启停开关")
    priority = Column(Integer, nullable=False, default=0, comment="优先级，值越大越优先")
    scope = Column(String(16), nullable=False, default="gateway", comment="node/gateway")
    target = Column(String(64), nullable=True, comment="执行所在网关或节点ID")
    conditions = Column(JSON, nullable=False, comment="条件组（all/any 嵌套）")
    actions = Column(JSON, nullable=False, comment="动作列表")
    deleted = Column(Boolean, nullable=False, default=False, comment="软删除标记")
    created_at = Column(DateTime, default=func.now(), comment="创建时间")
    updated_at = Column(DateTime, default=func.now(), onupdate=func.now(), comment="更新时间")

    __table_args__ = (
        Index("idx_rule_gateway", "gateway_id"),
        Index("idx_rule_enabled", "enabled"),
        {"comment": "规则配置表"}
    )


class RuleExecution(Base):
    """规则执行审计：网关本地触发一次规则即上报一条。"""

    __tablename__ = "rule_executions"

    id = Column(BigInteger().with_variant(Integer, "sqlite"), primary_key=True, autoincrement=True)
    execution_id = Column(String(80), nullable=False, unique=True, comment="执行事件ID")
    gateway_id = Column(String(64), nullable=False, comment="来源网关ID")
    rule_id = Column(String(80), nullable=False, comment="规则ID")
    rule_version = Column(Integer, nullable=True, comment="触发时规则版本")
    trigger_device = Column(String(64), nullable=True, comment="触发条件所在节点")
    trigger_snapshot = Column(JSON, nullable=True, comment="触发时指标快照")
    trigger_condition = Column(JSON, nullable=True, comment="首个匹配条件")
    actions = Column(JSON, nullable=True, comment="计划动作列表")
    results = Column(JSON, nullable=True, comment="每个动作的执行结果")
    status = Column(String(16), nullable=False, default="dispatched", comment="dispatched/partial/failed/confirmed")
    error = Column(String(255), nullable=True, comment="失败原因")
    gw_uptime_ms = Column(BigInteger, nullable=True, comment="网关本地运行时间（ms）")
    event_ts = Column(DateTime(3), nullable=True, comment="网关事件时间（可选）")
    received_at = Column(DateTime(3), nullable=False, comment="云端接收时间")
    confirmed_at = Column(DateTime(3), nullable=True, comment="物理状态确认时间")
    created_at = Column(DateTime, default=func.now(), comment="记录创建时间")

    __table_args__ = (
        Index("idx_rexec_gateway_time", "gateway_id", "received_at"),
        Index("idx_rexec_rule_time", "rule_id", "received_at"),
        {"comment": "规则执行审计表"},
    )


class Alert(Base):
    """告警事件表（网关上报，云端汇聚）。"""

    __tablename__ = "alerts"

    id = Column(BigInteger().with_variant(Integer, "sqlite"), primary_key=True, autoincrement=True)
    alert_id = Column(String(80), nullable=False, comment="告警ID，如 gw-001-alert-0001")
    gateway_id = Column(String(64), nullable=False, comment="来源网关ID")
    device_id = Column(String(64), nullable=True, comment="关联设备ID")
    rule_id = Column(String(80), nullable=True, comment="触发规则ID")
    level = Column(Enum("info", "warn", "critical"), nullable=False, default="warn", comment="告警级别")
    message = Column(String(512), nullable=True, comment="告警内容")
    metrics_snapshot = Column(JSON, nullable=True, comment="触发时指标快照")
    acknowledged = Column(Boolean, nullable=False, default=False, comment="是否已确认")
    event_ts = Column(DateTime(3), nullable=True, comment="设备侧事件时间")
    received_at = Column(DateTime(3), nullable=False, comment="服务端接收时间")
    created_at = Column(DateTime, default=func.now(), comment="记录创建时间")

    __table_args__ = (
        Index("idx_alert_gateway", "gateway_id"),
        Index("idx_alert_rule", "rule_id"),
        Index("idx_alert_received", "received_at"),
        {"comment": "告警事件表"}
    )
