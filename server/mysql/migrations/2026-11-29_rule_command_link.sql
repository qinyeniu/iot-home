-- 规则动作命令关联（已有 MySQL 数据库执行）
-- 规则动作在网关本地执行，不经过云端命令 API；收到 rule_event 后
-- 云端补一条 commands 审计行，并用 execution_id 关联 rule_executions。
-- 本脚本可重复执行：列和索引存在时跳过。

SET @db_name := DATABASE();

-- 1) execution_id：规则执行事件ID，允许为空（人工命令没有该字段）。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN execution_id VARCHAR(80) NULL COMMENT ''规则执行事件ID'' AFTER rule_id',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'execution_id'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 2) execution_id 索引：按规则执行事件反查关联命令。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD INDEX idx_command_execution (execution_id)',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.STATISTICS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND INDEX_NAME = 'idx_command_execution'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
