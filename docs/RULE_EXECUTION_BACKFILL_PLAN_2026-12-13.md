# 规则执行历史数据回填方案（2026-12-13，仅 dry-run）

## 状态

- 2026-12-13 18:14 已部署 `command_timeout.py` 并重启 backend；
  2 条 superseded 历史执行已自动收敛为
  `failed/command_superseded`。
- 当前线上 `rule_executions` 为：
  `confirmed=2`、`dispatched=9`、`failed=5`、`partial=1`。
- 本文剩余 SQL 针对 4 条 relay failed 和 3 条 relay 已确认执行；
  **尚未执行写操作**。

## 逐行判定

| rule_id | execution_id | 当前命令 | 建议终态 | 依据 |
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

预期回填后总量：

| status | 部署后/回填前 | 回填后 |
|---|---:|---:|
| confirmed | 2 | 2 |
| dispatched | 9 | 2 |
| failed | 5 | 9 |
| partial | 1 | 4 |

## SQL 预览（未执行）

建议在单个事务中执行，并先保存 `SELECT` 快照。所有条件都带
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

## 执行前提

1. 用户明确授权修改历史数据；
2. 先执行 `SELECT` 快照并保存；
3. 在事务中执行，核对影响行数分别为 4、0、3；
4. 核对最终总量为 `2/2/9/4` 后再提交；
5. 若有行已被新版监控自动收敛，则对应 `UPDATE` 影响行数减少，
   属正常幂等结果，不回滚其他行。
