# 规则执行事件 rule_event（2026-11-29）

## 目的

网关本地规则引擎每触发一次规则，就上报一条执行事件，云端持久化为
`RuleExecution`。它串起：规则版本、触发快照、动作列表、每个动作的
接受结果、网关本地时间与云端接收时间。

`rule_ack` 仍只表示“规则配置已生效”，不承担执行结果。

## 主题

```text
iot-home/{gateway_id}/rule_event
```

- 方向：网关 → 云端；
- QoS1，非 retained；
- 载荷为顶层 JSON（无信封），云端用 `fallback_type="rule_event"` 解析。

## 字段

| 字段 | 类型 | 必需 | 说明 |
|---|---|---|---|
| `execution_id` | string(80) | 是 | 唯一执行ID，`rexec-{random32}-{uptime低16位}` |
| `rule_id` | string(80) | 是 | 规则ID |
| `rule_version` | int | 否 | 触发时规则版本 |
| `trigger_device` | string | 否 | 触发条件所在节点，`zb-XXXX` |
| `trigger_snapshot` | object | 否 | 触发时指标快照 |
| `trigger_condition` | object | 否 | 首个匹配条件，见下例 |
| `actions` | array | 否 | 计划动作（原始规则片段） |
| `results` | array | 否 | 每个动作的结果 |
| `status` | string | 是 | 网关仅可上报 `dispatched` / `partial` / `failed` |
| `error` | string(255) | 否 | 失败原因 |
| `gw_uptime_ms` | int | 否 | 网关本地运行时间（ms） |

### results 元素

```json
{"type": "command", "device": "zb-9f70", "command": "on", "accepted": true}
{"type": "alert", "accepted": true}
{"type": "delay", "accepted": false, "error": "unsupported"}
```

### trigger_condition 示例

```json
{"type": "metric", "device": "zb-941c", "metric": "temperature",
 "operator": ">", "value": 30}
```

`all` 条件全部匹配时取数组第一项，`any` 条件取第一个命中项。
它把“整节点快照”缩小到具体触发指标，便于排查误触发。

### 节点 B 执行器命令 payload

规则 `command` 动作除 `on/off/toggle` 外，现支持节点 B 的
`relay/buzzer/fan/servo/ws2812`。动作可带 `payload` 对象，
网关按与 MQTT 命令相同的 1–3 字节协议编码后经本地 Zigbee 下发，
不经过云端命令 API。

| command | payload 字段 | 取值 | 编码 |
|---|---|---|---|
| `relay` | `value` 或 `state` | `0/1` 或 `"on"/"off"` | 1 字节 |
| `buzzer` | `value` | `0/1` | 1 字节 |
| `fan` | `mode` | `0/1/2` | 1 字节 |
| `servo` | `pulse_us` | `500–2500` 整数 | 2 字节大端 |
| `ws2812` | `rgb` 或 `r/g/b` | `0–0xFFFFFF` 或各 `0–255` | 3 字节 R,G,B |

- 缺字段、越界、非整数一律拒绝，动作结果 `accepted=false`；
- 网关编码已抽到 `iot_nodeb_payload`，与节点 B 解析器使用同一
  命令码；8 字节帧由 `iot_nodeb_frame_build()` 统一生成，并有
  “编码→帧→节点 B 解析”主机契约测试；relay/buzzer 仅接受 0/1，
  `state` 仅接受 `on/off`；
- 云端创建/更新规则时用同一套范围校验，非法 payload 直接 422，
  避免“保存成功但网关必然拒绝”；
- `accepted=true` 只表示命令已交给 Zigbee 发送路径，**不代表物理动作
  已完成**；节点 B 执行器目前无物理状态回读，因此不会自动
  `confirmed`；
- `delay` 仍不支持，结果固定为 `accepted=false`。

## 状态语义

- `dispatched`：所有动作均被本地接受（命令已进入 Zigbee 发送路径），
  **不代表物理执行完成**；
- `partial`：部分动作被接受；
- `failed`：没有任何动作被接受；
- `confirmed`：云端收到目标设备物理状态并完成匹配后才能写入；
  网关直接上报 `confirmed` 会被丢弃并告警，不能自证物理完成。

### 自动确认规则

节点上报 `on_off` 时，云端在 **60 s** 窗口内查找
`status=dispatched/partial` 的规则执行，要求：

- `gateway_id` 相同；
- 该执行必须恰好包含 **一个** `command` 动作；多命令动作无法由
  单节点的一次状态证明整条执行完成，保持 `dispatched/partial`；
- 该 `command` 动作的 `device` 等于上报节点；
- 动作为 `on` 且状态为 1，或 `off` 且状态为 0。

只确认**最新一条**匹配执行，`toggle` 因无法仅凭最终状态推断期望值，
不参与自动确认。该确认只代表“物理状态与动作期望一致”，不是对
动作来源的唯一性证明。

命中后同时按 `execution_id` 更新关联的规则动作 `Command`：
`status=acknowledged`、写 `acknowledged_at` 与 `confirmed_at`。
这样规则执行与命令审计不会出现“执行已确认、命令仍停在 sent”的
不一致；人工命令仍走原有的唯一候选匹配逻辑。

## 云端处理

- 按 `execution_id` 幂等：重复事件直接忽略；
- 缺少 `execution_id` / `rule_id`、`status` 非法、数组字段类型错误时
  丢弃并告警；
- 输入边界：`rule_id` ≤ 80、`trigger_device` ≤ 64、`actions`/`results`
  最多 32 项且每项必须是对象、`error` 截断到 255 字符；超出直接丢弃
  事件或截断，避免数据库写入失败和超大载荷；
- 规则动作在网关本地走 ZCL，不经过云端命令 API。云端收到事件后，
  为每个 `accepted` 明确的 `command` 动作补一条 `commands` 审计行：
  - `source=rule`、`rule_id`、`execution_id` 写入命令行；
  - 开关命令 `status=sent`，等 `on_off` 遥测做物理确认；
  - 非开关命令无物理反馈，接受即 `acknowledged`；
  - 被拒绝动作记 `failed`，`error=rule_action_rejected`；
  - 目标节点必须存在且 `parent_id` 等于上报网关，否则跳过该动作，
    不影响规则执行事件入库。
- `execution_id` 可反查同一规则执行产生的命令，人工命令该字段为空。
- 存储表 `rule_executions`，查询接口：
  - `GET /api/rule-executions?gateway_id=&rule_id=&status=&offset=&limit=`
    （`status` 仅允许 `dispatched/partial/failed/confirmed`，
    `limit` 1–500，`offset` ≥0）
  - `GET /api/rule-executions/{execution_id}`
  - `GET /api/rule-executions/{execution_id}/commands`
    （按 `execution_id` 返回关联的 `commands` 审计行）

## 迁移

- 新库：启动时 `Base.metadata.create_all` 自动建表；
- 已有库：`server/mysql/migrations/2026-11-29_rule_execution.sql`
  可重复执行；
- 规则动作命令关联：`server/mysql/migrations/2026-11-29_rule_command_link.sql`
  为 `commands` 增加 `execution_id` 列与索引，可重复执行。
- 触发条件：`server/mysql/migrations/2026-11-29_rule_trigger_condition.sql`
  为 `rule_executions` 增加 `trigger_condition` 列，可重复执行。
