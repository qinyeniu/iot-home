# 规则执行 `dispatched` 只读审计（2026-12-13）

## 范围与方法

- 审计时间：2026-12-13 17:58（Asia/Shanghai）。
- 目标：核查旧规则 `gw-001-rule-0020` 及其他悬空
  `dispatched` 规则执行的原因。
- 方式：通过 SSH 进入服务器，使用 MySQL 业务账号执行只读
  `SELECT`；未读取 `.env`，未输出任何凭据。
- 数据操作：**未执行 UPDATE/DELETE，未重启服务，未部署。**

## 总量

| status | 数量 |
|---|---:|
| confirmed | 2 |
| dispatched | 11 |
| failed | 3 |
| partial | 1 |

## 11 条 `dispatched` 分类

| rule_id | 数量 | 命令状态 | 结论 |
|---|---:|---|---|
| `gw-001-rule-0012` | 1 | buzzer `acknowledged` | 仅非开关动作，无物理回读 |
| `gw-001-rule-0013` | 1 | buzzer `acknowledged` | 仅非开关动作，无物理回读 |
| `gw-001-rule-0016` | 4 | relay `failed` + fan `acknowledged` | 历史多命令混合终态 |
| `gw-001-rule-0018` | 1 | relay `superseded` + fan `acknowledged` | 历史多命令无法确认 |
| `gw-001-rule-0020` | 4 | 3 条 relay 已确认，1 条 superseded；fan 均 acknowledged | 历史多命令无法确认 |

## 根因

### 1. 多命令执行（9 条）

部署前服务器 `rule_execution_ack.py` 的旧逻辑要求
`len(command_actions) == 1`，同一规则包含 relay + fan 时直接跳过，
因此永远不会确认或收敛。该逻辑影响：

- `gw-001-rule-0016`：4 条；
- `gw-001-rule-0018`：1 条；
- `gw-001-rule-0020`：4 条。

`rule-0020` 的 4 条动作设备实际是短 ID `zb-9f70`，因此主因不是
短 ID/完整 ID 归一化，而是旧版不支持多命令动作。

其中 `rule-0020` 有 3 条 relay 已有 `confirmed_at`，说明物理动作已
发生，但整条执行仍被旧逻辑留在 `dispatched`；第 4 条 relay 因清理
命令被置为 `superseded`。

### 2. 仅非开关动作（2 条）

`rule-0012`、`rule-0013` 只有 buzzer 动作。命令已被接受并记为
`acknowledged`，但蜂鸣器没有物理回读；`confirm_rule_executions()`
只处理开关动作，命令超时监控也只处理仍有 `sent` 命令的执行。
因此这两条会永久停在 `dispatched`。

这是一个现存的语义缺口：需要明确“仅非开关动作”的规则执行最终应
记为 `partial`、`confirmed` 还是继续保留 `dispatched`，再补对应测试。

## 当前代码状态

- 2026-12-13 14:45 部署后的逻辑允许“一个开关动作 + 其他非开关动作”，
  开关物理确认后将整条执行收敛为 `partial`。
- 真机 `gw-001-rule-0021` 已验证 relay + fan 收敛为 `partial`，
  不应把 fan 的命令接受伪装成物理确认。

## 建议

1. 先确定“仅非开关动作”的最终状态语义，并写失败测试；
2. 历史 9 条多命令记录不自动回填为 `confirmed`，是否做一次性
   审计修正需明确授权；
3. 不把本次历史残留当作当前回归；当前多命令开关链路已有真机
   PASS 证据。
