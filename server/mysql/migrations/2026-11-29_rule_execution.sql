-- 规则执行审计表（已有 MySQL 数据库执行）
-- 新建库也会由后端启动时的 Base.metadata.create_all 自动创建；
-- 本脚本供手工迁移/核对使用，可重复执行。

CREATE TABLE IF NOT EXISTS rule_executions (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  execution_id VARCHAR(80) NOT NULL COMMENT '执行事件ID',
  gateway_id VARCHAR(64) NOT NULL COMMENT '来源网关ID',
  rule_id VARCHAR(80) NOT NULL COMMENT '规则ID',
  rule_version INT DEFAULT NULL COMMENT '触发时规则版本',
  trigger_device VARCHAR(64) DEFAULT NULL COMMENT '触发条件所在节点',
  trigger_snapshot JSON DEFAULT NULL COMMENT '触发时指标快照',
  actions JSON DEFAULT NULL COMMENT '计划动作列表',
  results JSON DEFAULT NULL COMMENT '每个动作的执行结果',
  status VARCHAR(16) NOT NULL DEFAULT 'dispatched'
    COMMENT 'dispatched/partial/failed/confirmed',
  error VARCHAR(255) DEFAULT NULL COMMENT '失败原因',
  gw_uptime_ms BIGINT DEFAULT NULL COMMENT '网关本地运行时间（ms）',
  event_ts DATETIME(3) DEFAULT NULL COMMENT '网关事件时间（可选）',
  received_at DATETIME(3) NOT NULL COMMENT '云端接收时间',
  confirmed_at DATETIME(3) DEFAULT NULL COMMENT '物理状态确认时间',
  created_at DATETIME DEFAULT CURRENT_TIMESTAMP COMMENT '记录创建时间',
  UNIQUE KEY uq_rexec_execution (execution_id),
  INDEX idx_rexec_gateway_time (gateway_id, received_at),
  INDEX idx_rexec_rule_time (rule_id, received_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='规则执行审计表';
