-- 命令审计字段（已有 MySQL 数据库执行）
-- 新增 request_id/source/rule_id/error/accepted_at/confirmed_at。
-- 本脚本可重复执行：列和索引存在时跳过。

SET @db_name := DATABASE();

-- 1) request_id：端到端请求ID，cmd_ack 按此精确关联。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN request_id VARCHAR(80) NULL COMMENT ''端到端请求ID'' AFTER payload',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'request_id'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 2) source：manual/rule，区分人工与规则触发。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN source VARCHAR(16) NOT NULL DEFAULT ''api'' COMMENT ''命令来源：manual/rule'' AFTER request_id',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'source'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 3) rule_id：触发规则ID。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN rule_id VARCHAR(80) NULL COMMENT ''触发规则ID'' AFTER source',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'rule_id'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 4) error：失败原因（cmd_ack detail 或状态）。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN error VARCHAR(255) NULL COMMENT ''失败原因'' AFTER rule_id',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'error'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 5) accepted_at：网关 cmd_ack 接受时间，不等于物理确认。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN accepted_at DATETIME NULL COMMENT ''网关接受命令时间（cmd_ack）'' AFTER sent_at',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'accepted_at'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 6) confirmed_at：物理状态回报确认时间。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD COLUMN confirmed_at DATETIME NULL COMMENT ''物理状态确认时间'' AFTER acknowledged_at',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND COLUMN_NAME = 'confirmed_at'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- 7) request_id 索引：回执精确查找。
SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE commands ADD INDEX idx_command_request (request_id)',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.STATISTICS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'commands'
    AND INDEX_NAME = 'idx_command_request'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
