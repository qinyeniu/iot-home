# IoT-Home 产品级系统架构设计（2026-10-28）

> 视角：产品经理 + 系统架构师
> 目标：基于现有 ESP32-C6 三层架构（Zigbee 节点 → 网关 → WiFi/MQTT → 云/本地服务），
> 输出一套**可长期演进**的产品功能划分、分层决策、规则引擎逻辑与**统一通讯协议**。
> 协议是后续一切功能（命令、规则、告警、OTA、配置、扩展设备）的地基，本次一次性定足余量。

---

## 1. 产品定位

一套「**本地优先、云端可管**」的智能家居系统：

- **本地自洽**：断网时，网关+节点仍能完成传感器采集、本地联动、告警提示；
- **云端可管**：有网时，规则/配置由上位机编辑，云端持久化并下发给网关执行；
- **远程可控**：用户通过 Web/小程序/鸿蒙 App，经云端 API 查看数据、下发命令；
- **可观测**：Grafana 面向运维（服务健康、消息积压、设备在线率），Web 面向用户（实时/历史/告警）。

---

## 2. 功能模块清单（按层级）

### 2.1 节点层（ESP32-C6 传感器/执行器节点，Zigbee End Device）

| 模块 | 说明 | 归属 |
|---|---|---|
| 传感器采集 | 温湿度/气压/光照/空气质量/雷达存在/人体移动等 | 节点 |
| 执行器控制 | 继电器/蜂鸣器/RGB/红外等本地执行 | 节点 |
| 节点内简单规则 | 单节点内「传感器 → 自身执行器」的本地闭环（如光照低→开灯） | 节点 |
| 本地控制接口 | 板载按键/旋钮/OLED 直接操作 | 节点 |
| 状态上报 | 周期性 ZCL 上报传感器 + 开关状态给网关 | 节点 |

### 2.2 网关层（ESP32-C6 Zigbee Coordinator）

| 模块 | 说明 | 归属 |
|---|---|---|
| Zigbee 组网与数据聚合 | 维护节点表、汇总各节点遥测 | 网关 |
| 遥测/状态 MQTT 上云 | 统一信封上报，离线缓冲 | 网关 |
| 命令桥接 | 云端命令 → ZCL 命令 → 节点；ACK 回执 | 网关 |
| 网关级规则引擎 | **跨节点联动、断网自洽**（核心新能力） | 网关 |
| 规则/配置缓存 | 保存云端下发的规则集（NVS/Flash 轻量存储） | 网关 |
| 本地告警 | 规则触发时本地告警 + 上报告警事件 | 网关 |
| RF 功率管理 | 射频策略查询/设置（已有） | 网关 |
| 时间同步 | NTP 校时，保证规则时间窗口与告警时间戳可信 | 网关 |

> 说明：ESP32-C6 网关 Flash 应用分区仅剩约 54KB（见 §7），规则引擎必须轻量，
> 建议后续调整为带 OTA 的分区表（factory + ota_0/ota_1）再扩展固件功能。

### 2.3 云层（阿里云 ECS：Mosquitto + FastAPI + MySQL + Grafana）

| 模块 | 说明 | 归属 |
|---|---|---|
| MQTT Broker | Mosquitto，账号分离 + ACL（已有） | 云 |
| 消息接入 | 订阅遥测/状态/回执/告警，解析统一信封 | 云 |
| 数据入库 | 设备表、指标表、命令表、告警表 | 云 |
| 设备注册/状态 | 自动注册新设备，维护在线状态（已有） | 云 |
| 命令转发 API | REST `POST /api/devices/{id}/commands` → MQTT | 云 |
| 历史数据 API | `GET /api/devices/{id}/telemetry?from=&to=` | 云 |
| 设备列表 API | `GET /api/devices`（含状态） | 云 |
| 规则配置持久化 | 规则的**唯一持久化权威存储**（只存配置，不跑实时判断） | 云 |
| 规则下发通道 | 配置变更 → MQTT `rule/set/<rule_id>` 逐条推送给网关 | 云 |
| 告警汇聚 | 汇总各网关告警，供上位机查询 | 云 |
| 认证 | API Key / JWT，供 Spring Boot 与移动端调用 | 云 |

### 2.4 上位机层（本地 Spring Boot + Vue3）

| 模块 | 说明 | 归属 |
|---|---|---|
| 用户/登录 | Spring Security + JWT | 上位机 |
| 设备管理 | 设备树（网关 → 节点）、重命名、分组 | 上位机 |
| 实时数据 | WebSocket 或轮询展示最新遥测 | 上位机 |
| 历史曲线 | 调云端历史 API + 本地 ECharts 渲染 | 上位机 |
| 设备控制 | 下发命令并展示 ACK 回执 | 上位机 |
| 场景规则管理 | **规则编辑/启停/版本管理**（CRUD 后下发云端→网关） | 上位机 |
| 告警日志 | 查询/确认（ACK）告警 | 上位机 |
| 移动端预留 | 同一套 REST API 供小程序/鸿蒙 App 对接 | 上位机 |

---

## 3. 分层决策总表

| 功能 | 节点 | 网关 | 云 | 上位机 |
|---|:---:|:---:|:---:|:---:|
| 传感器采集 | ✅ | — | — | — |
| 执行器动作 | ✅ | — | — | — |
| 节点内简单规则（本地闭环） | ✅ | — | — | — |
| 跨节点联动规则（断网自洽） | — | ✅ | — | — |
| 规则配置存储 | 缓存当前规则 | 缓存当前规则 | **持久化权威** | 编辑/下发 |
| 规则实时判断/触发 | 本节点 | 本网关 | **不参与**（只存配置） | 不参与 |
| 命令执行 | 执行 | 转发 + 回执 | 中转 | 发起/展示 |
| 告警产生 | 可产生 | 本地产生+上报 | 汇聚存储 | 展示/ACK |
| 数据存储 | 短暂缓存 | 离线缓冲 | 长期历史 | 本地镜像/展示 |
| 设备注册发现 | 入网 | 发现+上报 | 落库 | 展示 |
| 运维监控 | — | 心跳 | Grafana | — |

**核心原则：判断靠近数据源，配置靠近用户。**
- 实时判断在节点/网关（边缘计算），网络抖动不影响本地联动；
- 云端只负责「配置的持久化、下发、启停」，不参与毫秒级条件判断；
- 上位机只负责「人机交互」，不做实时规则执行。

---

## 4. 规则引擎逻辑设计

### 4.1 规则模型（统一 JSON Schema）

规则是**跨层级通用**的结构化对象，节点、网关、云端、上位机都按同一 Schema 理解：

```json
{
  "rule_id": "gw-001-rule-0001",
  "name": "客厅无人自动关灯",
  "version": 3,
  "enabled": true,
  "priority": 100,
  "scope": "gateway",
  "target": "gw-001",
  "conditions": {
    "all": [
      {
        "type": "metric",
        "device": "zb-82cb",
        "metric": "radar_presence",
        "operator": "eq",
        "value": 0,
        "duration_sec": 300
      },
      {
        "type": "time_window",
        "timezone": "Asia/Shanghai",
        "start": "22:00",
        "end": "06:00"
      }
    ]
  },
  "actions": [
    {
      "type": "command",
      "device": "zb-2b6a",
      "command": "off",
      "payload": {}
    }
  ],
  "created_at": "2026-10-28T10:00:00+08:00",
  "updated_at": "2026-10-28T12:00:00+08:00"
}
```

字段说明：

| 字段 | 类型 | 说明 |
|---|---|---|
| rule_id | string | 全局唯一，`{gateway_id}-rule-{n}` |
| version | int | 规则版本，网关只认 `version > 当前` 的更新 |
| enabled | bool | 启停开关（云端改状态即下发） |
| priority | int | 冲突时高优先级生效（值越大越优先） |
| scope | enum | `node`（节点内）/ `gateway`（网关级） |
| target | string | 执行所在网关 ID（或节点 ID） |
| conditions | object | 条件组，支持 `all`/`any` 嵌套，留扩展 |
| actions | array | 动作列表，按顺序执行 |

条件类型预留：`metric`（指标比较）、`time_window`（时间窗口）、`device_status`（设备在线状态）、`event`（未来事件类型）。

动作类型预留：`command`（命令）、`delay`（延时）、`webhook`（未来）、`scene`（调用另一场景）。

### 4.2 规则下发/同步流程

```
上位机 Vue3 ──编辑──> Spring Boot ──REST──> 云 FastAPI（持久化到 MySQL）
                                              │
                                              │ MQTT rule/set/<rule_id>（QoS1，retained，逐规则）
                                              ▼
                                        网关规则引擎（校验 version → 覆盖本地缓存）
                                              │
                                              │ rule/ack（确认 version 已生效）
                                              ▼
                                         云 FastAPI 更新规则状态 = ACTIVE
```

- **新增/修改**：云端发完整规则对象（幂等，靠 `rule_id` + `version`）；
- **删除**：云端发 `{"rule_id":"...", "enabled":false, "deleted":true}`，网关删除本地规则并回执；
- **启停**：只发 `enabled` 变更（增量字段，减少网关解析开销）；
- **全量同步**：网关上线后订阅 retained `rule/set/+`，broker 逐条重放当前规则；
  删除操作保留墓碑消息，避免重启后旧规则复活；必要时云端可调用
  `POST /api/rules/resync?gateway_id={gw}` 主动重发全部未删除规则；
- **版本冲突**：网关发现本地 `version > 云端` 时上报 `rule_ack` 状态 `conflict`，云端人工处理。

### 4.3 触发执行逻辑（网关内）

```
Zigbee 遥测到达网关
   │
   ▼
网关数据总线（内存缓存最新值：device + metric + ts）
   │
   ▼
规则引擎扫描 enabled 规则（O(规则数) 轻量匹配）
   │  命中条件（含 duration_sec 持续判断）
   ▼
执行动作（本地 ZCL 命令，不依赖 MQTT）→ 记录本地执行日志
   │
   ├─ 需要上云？─ 是 → 上报 alert / telemetry 事件
   │
   ▼
周期性把「执行摘要/告警」批量上报云端
```

- **断网自洽**：条件判断与动作执行全部在网关内完成，Wi-Fi 断开不影响；
- **防抖**：同一规则在 `cooldown_sec` 内不重复触发（规则模型预留 `cooldown_sec` 字段）；
- **重启恢复**：NVS 持久化当前规则集 + 版本号，重启后直接生效。

### 4.4 告警逻辑

- 告警是规则的**动作之一**（`type: alert`）或网关自诊断产生；
- 告警事件走独立 MQTT topic（`alert`），云端落库，上位机展示/ACK；
- 告警级别：`info` / `warn` / `critical`；
- 告警内容包含：`alert_id`、`gateway_id`、`device_id`、`rule_id`、`level`、`message`、`ts`；
- 云端只汇聚，不实时判断（避免 1.6GB 内存服务器承担规则计算）。

---

## 5. 统一通讯协议设计（核心，留足余量）

### 5.1 设计目标

1. **一个协议族覆盖全部消息**：遥测、状态、命令、回执、规则、告警、配置、OTA、发现；
2. **版本化**：所有消息带协议版本字段，未来演进不破坏旧设备；
3. **幂等与去重**：`message_id` 全局唯一，云端已具备去重表；
4. **Topic 与 Payload 解耦**：Topic 只做路由，语义全部在 Payload 的 `type` + `data` 中；
5. **兼容现有实现**：当前固件/云端已用 `{prefix}/{gateway}/nodes/{node}/telemetry|status|cmd`，新协议**保持这些路径不变**，只增强 Payload 信封，平滑迁移。

### 5.2 命名空间与 Topic 模板

```
基础前缀：iot-home/{gateway_id}
```

| 类别 | Topic 模板 | 方向 | QoS | Retain | 说明 |
|---|---|---|---|---|---|
| 遥测 | `iot-home/{gw}/nodes/{node}/telemetry` | 节点→网关→云 | 1 | 否 | 传感器数据（现有不变） |
| 状态 | `iot-home/{gw}/nodes/{node}/status` | 双向 | 1 | 是 | 在线/离线（现有不变） |
| 命令 | `iot-home/{gw}/nodes/{node}/cmd` | 云→网关 | 1 | 否 | 命令下发（现有不变） |
| 命令回执 | `iot-home/{gw}/nodes/{node}/cmd_ack` | 网关→云 | 1 | 否 | 命令执行结果 |
| 网关遥测 | `iot-home/{gw}/telemetry` | 网关→云 | 1 | 否 | 网关自身指标（心跳/信号） |
| 规则下发 | `iot-home/{gw}/rule/set/{rule_id}` | 云→网关 | 1 | 是 | 逐规则新增/更新/删除/启停；删除保留墓碑 |
| 规则请求 | `iot-home/{gw}/rule/get` | 网关→云 | 1 | 否 | 上线全量请求 |
| 规则列表 | `iot-home/{gw}/rule/list` | 云→网关 | 1 | 是 | 全量规则快照 |
| 规则回执 | `iot-home/{gw}/rule/ack` | 网关→云 | 1 | 否 | 规则生效/冲突/失败 |
| 告警 | `iot-home/{gw}/alert` | 网关→云 | 1 | 否 | 告警事件 |
| 配置 | `iot-home/{gw}/config/set` | 云→网关 | 1 | 是 | 网关级配置（上报周期等） |
| 配置回执 | `iot-home/{gw}/config/ack` | 网关→云 | 1 | 否 | 配置生效确认 |
| 设备发现 | `iot-home/{gw}/discovery` | 网关→云 | 1 | 是 | 节点入网/离网/能力上报 |
| OTA | `iot-home/{gw}/ota/notify` | 云→网关 | 1 | 是 | OTA 升级通知（未来） |
| OTA 进度 | `iot-home/{gw}/ota/progress` | 网关→云 | 1 | 否 | OTA 进度/结果（未来） |

> **余量设计**：`{gw}` 之后统一为 `/{category}/{subtopic}` 结构，新增能力（如 `scene`、`schedule`、`group`）只需新增 category 路径，不改变协议版本；所有命令类消息均带 `request_id` 回执关联。

### 5.3 消息信封（统一 Payload 结构）

所有 MQTT 消息统一信封，当前 `message_id` 保留：

```json
{
  "proto": "1.0",
  "message_id": "gw-001-20261028-3f9a2c",
  "type": "telemetry",
  "ts": "2026-10-28T10:00:00.000+08:00",
  "data": { }
}
```

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| proto | string | 是 | 协议版本，当前 `"1.0"`，语义化兼容（见 §5.8） |
| message_id | string | 是 | 全局唯一，`{来源}-{时间戳}-{随机}`，云端幂等去重 |
| type | string | 是 | 消息类型，见 §5.4 枚举 |
| ts | string | 是 | ISO8601 带时区时间戳 |
| data | object | 是 | 业务数据体，按 type 定义 |
| seq | int | 否 | 同一来源递增序号，便于检测乱序/丢包（遥测可选） |

### 5.4 消息类型枚举（type 字段）

```
telemetry  遥测（传感器/开关状态/网关指标）
status     设备在线状态
cmd        命令下发
cmd_ack    命令回执
rule_set   规则下发
rule_get   规则请求
rule_list  规则快照
rule_ack   规则回执
alert      告警事件
config_set  配置下发
config_ack 配置回执
discovery  设备发现/能力
ota_notify OTA 通知（预留）
ota_progress OTA 进度（预留）
```

> 所有枚举在 `proto` 版本内向后兼容：**新增 type 不改变版本号**，旧实现忽略未知 `type` 并打日志。

### 5.5 关键消息 data 定义

#### telemetry（遥测）

```json
{
  "proto": "1.0", "message_id": "...", "type": "telemetry", "ts": "...",
  "data": {
    "device": "zb-82cb",
    "metrics": {
      "temperature_c": 26.5,
      "humidity_pct": 58.2,
      "radar_presence": 1
    }
  }
}
```

- `device`：节点短标识（`zb-82cb`），网关 ID 由 topic 决定，云端拼成 `gw-001-zb-82cb`；
- `metrics` 键名统一为**小写下划线**，值只允许数字/布尔/短字符串；
- 保留现有遥测字段兼容（如 `on_off`、`tx_power_dbm`）。

#### cmd（命令下发，云→网关）

```json
{
  "proto": "1.0", "message_id": "cloud-...", "type": "cmd", "ts": "...",
  "data": {
    "request_id": "req-20261028-0001",
    "command": "on",
    "payload": {},
    "timeout_sec": 30
  }
}
```

- `request_id`：命令唯一标识，回执必须原样带回；
- 兼容现有 `{"command":"on","request_id":"..."}` 顶层字段（网关当前实现可继续解析）。

#### cmd_ack（命令回执，网关→云）

```json
{
  "proto": "1.0", "message_id": "gw-...", "type": "cmd_ack", "ts": "...",
  "data": {
    "request_id": "req-20261028-0001",
    "device": "zb-2b6a",
    "command": "on",
    "status": "success",
    "detail": "zcl_seq=42",
    "executed_at": "2026-10-28T10:00:01.000+08:00"
  }
}
```

- `status` 枚举：`success` / `failed` / `timeout` / `unsupported` / `node_offline`；
- 云端以 `request_id` 更新命令状态（pending → sent → acknowledged/failed）。

#### rule_set（规则下发，云→网关）

```json
{
  "proto": "1.0", "message_id": "cloud-...", "type": "rule_set", "ts": "...",
  "data": {
    "op": "upsert",
    "rule": { "...规则对象见 §4.1..." }
  }
}
```

- 主题：`iot-home/{gw}/rule/set/{rule_id}`，每个 `rule_id` 独立一级 topic；
- `op` 枚举：`upsert`（新增/更新，带 version 乐观锁）/ `delete`（删除）/ `enable` / `disable`；
- `delete`/`enable`/`disable` 时 `rule` 可只含 `rule_id` 与变更字段。
- 发布使用 QoS1 + retained；`delete` 同样保留墓碑，网关重连后据此清理本地副本。

#### rule_ack（规则回执，网关→云）

```json
{
  "proto": "1.0", "message_id": "gw-...", "type": "rule_ack", "ts": "...",
  "data": {
    "rule_id": "gw-001-rule-0001",
    "version": 3,
    "status": "active",
    "message": ""
  }
}
```

- `status` 枚举：`active`（已生效）/ `conflict`（版本冲突）/ `error`（解析失败）/ `deleted`。

#### alert（告警）

```json
{
  "proto": "1.0", "message_id": "gw-...", "type": "alert", "ts": "...",
  "data": {
    "alert_id": "gw-001-alert-0001",
    "device": "zb-82cb",
    "rule_id": "gw-001-rule-0001",
    "level": "warn",
    "message": "客厅无人持续 5 分钟",
    "metrics_snapshot": { "radar_presence": 0 }
  }
}
```

#### discovery（设备发现/能力）

```json
{
  "proto": "1.0", "message_id": "gw-...", "type": "discovery", "ts": "...",
  "data": {
    "device": "zb-82cb",
    "event": "joined",
    "capabilities": ["temperature", "humidity", "radar", "on_off"],
    "fw_version": "1.2.0",
    "zb_addr": "0x82cb"
  }
}
```

- `event`：`joined` / `left` / `capability_changed`；
- 能力列表是后续页面动态渲染设备卡片的依据（**重要余量**）。

#### config_set（网关配置）

```json
{
  "proto": "1.0", "message_id": "cloud-...", "type": "config_set", "ts": "...",
  "data": {
    "telemetry_interval_sec": 30,
    "rule_cooldown_sec": 60,
    "timezone": "Asia/Shanghai"
  }
}
```

### 5.6 设备 ID 规范（全局唯一）

| 对象 | ID 格式 | 示例 |
|---|---|---|
| 网关 | `gw-{三位编号}` | `gw-001` |
| 节点（短地址） | `{网关ID}-zb-{hex4}` | `gw-001-zb-82cb` |
| 节点（产品名，兼容旧） | `{网关ID}-{sensor\|switch\|combined}-{n}` | `gw-001-sensor-01` |
| 规则 | `{网关ID}-rule-{4位}` | `gw-001-rule-0001` |
| 告警 | `{网关ID}-alert-{4位}` | `gw-001-alert-0001` |
| 命令请求 | `req-{yyyyMMdd}-{4位}` | `req-20261028-0001` |

> 现有 `split_device_id()` 已兼容旧格式，新协议继续沿用。

### 5.7 消息幂等与可靠性

| 机制 | 实现 |
|---|---|
| 去重 | 云端 `ProcessedMessage` 表按 `message_id` 唯一，重复消息丢弃 |
| QoS | 遥测/状态/命令/回执/规则/告警全部 QoS1，命令至少一次 |
| 命令超时 | 云端 `COMMAND_TIMEOUT_SECONDS=30` 后标记 timeout，回执到达后更新 |
| 离线缓冲 | 网关已有 outbox，断网期间缓冲遥测，重连后按序补发 |
| retained | 状态、规则快照、配置、发现用 retained，新订阅者立即拿到当前态 |

### 5.8 协议版本策略

- **`proto` 采用 `主.次` 语义化版本**：
  - 主版本变化 = 不兼容（topic 或信封结构破坏性变更），需固件/云端同步升级；
  - 次版本变化 = 向后兼容（仅新增 type/字段），旧设备忽略未知字段继续工作；
- **当前 `1.0`**，未来新增 `type`（如 `schedule`、`group`、`ota`）只升次版本到 `1.1`；
- 云端在设备注册表记录每个网关/节点的 `proto` 与 `fw_version`，便于按版本下发兼容消息；
- **向下兼容**：网关同时解析「旧顶层字段命令」与「新信封命令」，过渡期两端共存。

---

## 6. 分步实施路线

| 阶段 | 内容 | 产出 |
|---|---|---|
| P0（当前） | 冻结本文档：协议 v1.0、规则 Schema、Topic 表 | 本文档 |
| P1 | 云 FastAPI：统一信封解析 + cmd_ack/alert/discovery 订阅 + 规则配置 REST | 云 API 扩展 |
| P2 | 网关：命令回执 cmd_ack、规则引擎（轻量）、NVS 规则缓存 | 固件 v1.1 |
| P3 | Spring Boot：规则 CRUD 增加版本/启停、调用云 API 下发规则、告警查询 | 上位机后端 |
| P4 | Vue3：场景规则编辑升级（版本/启停/优先级）、告警实时展示、命令回执展示 | 前端 |
| P5 | 联调：断网自洽测试（拔网线规则仍触发）、命令 ACK 全链路 | 测试报告 |
| P6（未来） | OTA、设备能力发现驱动动态 UI、移动端对接 | 扩展 |

---

## 7. 关键约束与风险

### 7.1 网关资源（重要）

- Flash 应用分区：当前 bin 约 1418KB / 分区 1472KB，**仅剩约 54KB（3.6%）**；
- 新增规则引擎 + 协议信封 + NVS 规则缓存预计需 30~60KB，**超出当前余量**；
- **建议**：升级为 `factory + ota_0 + ota_1` 分区（各约 1.5MB），配合 OTA 平滑升级；或先裁剪 RF 调试命令等非核心代码腾出空间。
- RAM：静态 ~198KB / 512KB，free heap ~176KB，规则引擎需控制在 ~20KB 以内并做压力测试。

### 7.2 云端资源

- 云服务器仅 1.6GB 内存，**规则实时判断不下放云端**（已由架构规避）；
- 告警/遥测大批量时注意 MySQL 写入压力，建议批量入库 + 队列（现有 worker 队列已具备）。

### 7.3 安全

- MQTT 账号分离 + ACL 已有，新增 `rule/set/<rule_id>`、`config/set` topic 需在 ACL 中**只允许云端发布**；
- 命令、规则、配置消息建议带 `request_id`，云端校验来源；
- REST API 统一 API Key/JWT，移动端预留 OAuth2 扩展。

---

## 8. 结论

- **功能分层**：采集/执行在节点，跨节点联动与断网自洽在网关，配置权威与数据汇聚在云，人机交互在上位机；
- **规则引擎**：边缘执行 + 云端配置，统一 JSON Schema，版本化下发，断网可用；
- **协议 v1.0**：保持现有 topic 不变，增加统一信封与 `cmd_ack / rule_* / alert / discovery / config / ota` 类型，
  通过 `proto` 版本 + 未知字段忽略策略，**为未来所有通讯留足余量**。
