# 规则执行历史数据回填方案（2026-12-13，已执行）

## 状态

- 2026-12-13 18:14 已部署 `command_timeout.py` 并重启 backend；
  2 条 superseded 历史执行已自动收敛为
  `failed/command_superseded`。
- 2026-12-13 18:15 已授权执行回填事务：4 条 relay failed 转
  `failed/physical_confirmation_timeout`，3 条 relay 已确认转
  `partial`。
- 最终线上 `rule_executions` 为：
  `confirmed=2`、`dispatched=2`、`failed=9`、`partial=4`。
- 剩余 2 条 `dispatched` 均为仅 buzzer 执行，按事件规范保持
  `dispatched`，不是待处理记录。
- 证据：`backups/rule_execution_backfill_20261213-181525.json`。

## 逐行回填判定

| rule_id | execution_id | 当前命令 | 回填终态 | 依据 |
|---|---|---|---|---|
| `gw-001-rule-0012` | `rexec-6c0daad2-414a` | buzzer acknowledged | 保持 `dispatched` | 全部动作已接受，无物理回读 |
| `gw-001-rule-0013` | `rexec-6f57b1dd-b554` | buzzer acknowledged | 保持 `dispatched` | 同上 |
| `gw-001-rule-0016` | `rexec-321db3f6-efaa` | relay failed + fan acknowledged | `failed` | 开关动作失败 |
| `gw-001-rule-0016` | `rexec-2052b5a7-6660` | relay failed + fan acknowledged | `failed` | 开关动作失败 |
| `gw-001-rule-0016` | `rexec-c51b4f0b-dcbc` | relay failed + fan acknowledged | `failed` | 开关动作失败 |
| `gw-001-rule-0016` | `rexec-2d54ae8f-528c` | relay failed + fan acknowledged | `failed` | 开关动作失败 |
| `gw-001-rule-0018` | `rexec-21a5585a-62b6` | relay superseded + fan acknowledged | `failed` | 开关命令被取代 |
| `gw-001-rule-0020` | `rexec-775f1e55-ccec` | relay confirmed + fan acknowledged | `partial` | 继电器已物理确认，风扇无回读 |
| `gw-001-rule-0020` | `rexec-f25cfa06-421c` | relay confirmed + fan acknowledged | `partial` | 同上 |
| `gw-001-rule-0020` | `rexec-7640fd73-b74c` | relay confirmed + fan acknowledged | `partial` | 同上 |
| `gw-001-rule-0020` | `rexec-f0804f5a-2c7c` | relay superseded + fan acknowledged | `failed` | 开关命令被取代 |

回填结果总量：

| status | 部署后/回填前 | 回填后 |
|---|---:|---:|
| confirmed | 2 | 2 |
| dispatched | 9 | 2 |
| failed | 5 | 9 |
| partial | 1 | 4 |

## SQL 执行记录

以下 SQL 已在单个事务中执行，执行前已保存 `SELECT` 快照。所有条件都带
`status='dispatched' AND confirmed_at IS NULL`，保证可重复执行。

```sql
-- 1. 开关已失败：physical_confirmation_timeout
UPDATE rule_executions
SET status = 'failed', error = 'physical_confirmation_timeout'
WHERE execution_id IN (
  'rexec-321db3f6-efaa',
  'rexec-2052b5a7-6660',
  'rexec-c51b4f0b-dcbc',
  'rexec-2d54ae8f-528c'
)
AND status = 'dispatched'
AND confirmed_at IS NULL;

-- 2. 开关被 superseded：command_superseded
-- 部署后这两条已自动收敛，本步骤预期影响 0 行，保留作幂等校验。
UPDATE rule_executions
SET status = 'failed', error = 'command_superseded'
WHERE execution_id IN (
  'rexec-21a5585a-62b6',
  'rexec-f0804f5a-2c7c'
)
AND status = 'dispatched'
AND confirmed_at IS NULL;

-- 3. 继电器已确认、风扇无回读：partial
UPDATE rule_executions
SET status = 'partial',
    error = NULL,
    confirmed_at = CASE execution_id
      WHEN 'rexec-775f1e55-ccec' THEN '2026-12-13 14:43:00.000'
      WHEN 'rexec-f25cfa06-421c' THEN '2026-12-13 14:43:30.000'
      WHEN 'rexec-7640fd73-b74c' THEN '2026-12-13 14:44:00.000'
    END
WHERE execution_id IN (
  'rexec-775f1e55-ccec',
  'rexec-f25cfa06-421c',
  'rexec-7640fd73-b74c'
)
AND status = 'dispatched'
AND confirmed_at IS NULL;
```

## 执行核对

1. 用户已明确授权修改历史数据；
2. 已先执行 `SELECT` 快照并保存；
3. 已在事务中执行，实际影响行数分别为 4、0、3；
4. 已核对最终总量为 `2/2/9/4` 后提交；
5. 2 条 superseded 已被新版监控自动收敛，对应 `UPDATE` 影响 0 行，
   属正常幂等结果，未回滚其他行。
