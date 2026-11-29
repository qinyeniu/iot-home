-- 规则触发条件（已有 MySQL 数据库执行）
-- 规则执行事件新增 trigger_condition，记录首个匹配的条件对象，
-- 便于定位是哪个指标触发，而不是只有整节点快照。
-- 本脚本可重复执行：列存在时跳过。

SET @db_name := DATABASE();

SET @sql := (
  SELECT IF(
    COUNT(*) = 0,
    'ALTER TABLE rule_executions ADD COLUMN trigger_condition JSON DEFAULT NULL COMMENT ''首个匹配条件'' AFTER trigger_snapshot',
    'SELECT 1'
  )
  FROM INFORMATION_SCHEMA.COLUMNS
  WHERE TABLE_SCHEMA = @db_name
    AND TABLE_NAME = 'rule_executions'
    AND COLUMN_NAME = 'trigger_condition'
);
PREPARE stmt FROM @sql;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
