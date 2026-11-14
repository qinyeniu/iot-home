# IoT-Home 工业化联动差距审计

更新时间：2026-11-14（Asia/Shanghai）

## 1. 审计范围

本审计只读核对当前工作区的固件、云 FastAPI、Spring Boot、Vue 页面和数据库
模型，目标是回答两个问题：

1. 为什么现在能看到传感器数据，但数据与控制节点还没有形成可靠联动？
2. 离“可试点、可运维、可追责”的工业化成品还缺什么？

本轮未操作宿主机 WLAN，未打开串口，未烧录固件，未修改业务代码，也未读取
任何密码文件或 `.env` 内容。

## 2. 总体判断

当前系统已经完成“连接原型”和“点对点手动控制原型”，但还不是工业化联动
产品。更准确地说：

- 网关联网、SoftAP 配网、MQTT、Zigbee 入网、telemetry 主链路已成立；
- 云端 `on/off` 到网关再到节点 B 的手动控制链路已用真实硬件验证；
- 网关有本地规则引擎骨架、云侧有规则 CRUD、节点 B 有多个执行器；
- 但设备身份、点位能力、规则 ID、执行回执、物理状态和审计记录没有形成
  同一套契约，因此“规则数据驱动真实控制”的主闭环仍不可信。

按工业试点视角估算当前成熟度（不是认证结论）：

| 能力域 | 当前估计 | 说明 |
|---|---:|---|
| Wi-Fi/MQTT/Zigbee 连通 | 80% | 主链路和自动恢复已验证，但仍有 API 502、APS 资源等运维问题 |
| 传感器采集与历史数据 | 70% | 遥测能入库和展示，缺少统一点位语义与质量标记 |
| 设备身份与能力模型 | 20% | 自动注册几乎全部写成 `sensor`，发现能力没有持久化 |
| 规则配置与本地执行 | 25% | 有规则 CRUD 和固件骨架，但当前前后端设备 ID/指标契约不一致 |
| 命令闭环与物理确认 | 35% | 手动 on/off 可验证，缺少 request_id、执行上下文和通用执行器确认 |
| 告警、审计与追责 | 20% | 有表结构和日志，但没有完整“触发 -> 动作 -> 结果 -> 物理状态”链路 |
| 安全、升级、运维 | 15% | JWT/API Key 只是基础，MQTT ACL/TLS、OTA、迁移和运行手册未闭环 |

## 3. 当前真正可用的链路

1. 节点 A 传感器数据经 Zigbee 到网关，再由网关发布到
   `iot-home/gw-001/nodes/zb-<addr>/telemetry`。
2. 云 FastAPI 消费 telemetry、写 `metrics`，前端通过 Spring Boot 代理查询。
3. 云端手动 `on/off` 命令经 MQTT 到网关，再转换为 ZCL On/Off 命令发给
   节点 B。
4. 节点 B 每 10 秒回报继电器 On/Off 状态，网关转发 `on_off` telemetry；
   云侧可由该物理状态确认开关命令。
5. 网关本地规则引擎能把规则缓存到 NVS，并在 Zigbee telemetry 更新时扫描
   规则；云端 rule_set 和 rule_ack 通道已存在。

以上证明“通道”存在，但不能证明“任意传感器规则已经能控制任意执行器”。

## 4. P0 断点

### P0-1 没有统一的设备与点位模型

证据：

- `server/backend/app/models/database.py` 的 `Device.type` 只有
  `gateway/sensor/switch`，没有点位、端点、读写权限和执行器状态模型。
- `server/backend/app/services/mqtt.py` 在 telemetry、status、discovery 和
  RF telemetry 自动注册时几乎统一使用 `"sensor"`。
- `server/backend/app/services/capabilities.py` 只根据最近 7 天出现过的
  metric 反推能力，无法表达“哪个 endpoint 的哪个点位可写、命令值域是什么”。
- `firmware/common/iot_zb_node_model/include/iot_zb_node_model.h` 的节点缓存
  只有传感器字段和单个 `onoff_value`，没有设备角色、端点能力或执行器状态。

影响：

- 前端无法可靠判断哪个设备是传感器、开关、组合节点或执行器；
- 规则页只能让用户选择任意设备，不能做能力校验；
- 新节点接入后依赖人工经验的 ID/指标约定，不能规模化。

### P0-2 规则设备 ID 契约不一致

证据：

- `web/src/views/Rules.vue` 下发完整云设备 ID，例如
  `gw-001-zb-c49d`。
- `firmware/gateway/components/iot_rule_engine/iot_rule_engine.c` 只接受
  `zb-c49d` 形式：条件查询和动作执行都使用 `sscanf(device, "zb-%hx")`。
- `server/backend/app/services/rule_dispatch.py` 当前只裁剪规则字段，没有把
  云设备 ID 转换为网关本地短 ID。

影响：

- 即使规则保存和下发成功，网关也会把条件和动作中的设备解析为未知；
- 动作目标无法执行，或者规则永远不命中。

### P0-3 前后端规则字段和指标名不一致

证据：

- `web/src/views/Rules.vue` 用 `d.deviceId` 生成下拉项，但 FastAPI/
  Spring Boot 返回的设备对象主键是 `id`。
- 页面指标列表使用 `illuminance`、`radar`，网关规则引擎使用 `lux`、
  `radar_presence`。
- 页面没有按 `capabilities` 过滤触发源和动作目标。

影响：

- 设备下拉可能为空；
- 即使手工填入设备，光照和雷达条件也不能匹配实际 telemetry；
- 用户可以保存“看起来正常、运行时不生效”的规则。

### P0-4 通用命令没有可靠 request_id

证据：

- `server/backend/app/models/database.py` 的 `Command` 没有 `request_id`、
  来源、规则关联、错误码或物理确认时间。
- `server/backend/app/routers/devices.py` 的通用 `send_command()` 创建
  `Command` 后调用 `publish_command()` 时没有生成或传入 `request_id`。
- `server/backend/app/services/mqtt.py` 的 `_handle_cmd_ack()` 只能按
  `device_id + sent 窗口` 匹配最近未完成命令，存在并发误关联风险。

影响：

- `cmd_ack success` 主要表示 Zigbee 栈接受了命令，不等于执行器已完成；
- 多次快速点击、重试、规则动作和人工动作并发时，无法精确追责；
- 无法实现工业场景需要的幂等、重试、超时和操作审计。

### P0-5 规则执行没有完整审计闭环

证据：

- 当前 `rule_ack` 只表示规则配置已缓存/启用，不表示规则被触发或动作完成。
- `firmware/gateway/components/iot_rule_engine/iot_rule_engine.c` 可直接执行
  command/alert，但没有持久化统一的 rule execution event。
- 云端没有 `RuleExecution` 或等价事件表，无法关联规则版本、触发快照、
  命令 request_id、实际动作和最终物理状态。

影响：

- 页面无法回答“这条规则何时触发、产生了什么命令、是否真的执行成功”；
- 故障复盘只能靠串口日志拼接，不能用于工业运维和审计。

### P0-6 节点 B 只有继电器状态可确认

证据：

- `firmware/node_switch_zigbee/main/main.c` 提供
  relay/buzzer/fan/servo/ws2812 命令处理。
- 但周期回报只发送 ZCL On/Off 继电器的 `on_off`，蜂鸣器、风扇、舵机、
  RGB 的最终状态没有上报。

影响：

- 云端“下发成功”不能证明风扇、蜂鸣器或舵机已经动作；
- 规则只能可靠控制继电器，无法形成多执行器的工业化状态闭环。

### P0-7 场景和告警存在两套数据源

证据：

- 云 FastAPI 的 `alerts` 表接收 MQTT alert；但 Spring Boot
  `AlertController` 读写本地库的 `local_alert_log`，两者不是同一数据源。
- `SceneRule` 存在本地 Spring Boot 的 `local_scene_rule`，但当前执行链仍以
  云 FastAPI 的 `rules` 为准；场景页面保存的 `trigger/action` 只是文本，
  没有执行器。
- `SceneRule` 注释也明确写着“后续扩展定时扫描逻辑”。

影响：

- 页面上的场景规则不会自动转化为网关可执行规则；
- 网关真正上报告警后，页面未必能看到；
- 用户会误以为“页面保存了场景/告警已闭环”，实际只是本地记录。

## 5. P1 工业化缺口

1. 规则能力不足：目前最多 8 条规则、每条 JSON 512 字节；没有
   `duration_sec`、时间窗、冷却、迟滞、互锁、优先级抢占和重试。
2. 动作能力不一致：MQTT 通用命令路径支持节点 B 多执行器，但本地规则
   callback 固定为 `gateway_send_onoff_cmd`，规则动作实际上只能走开关命令。
3. 没有统一点位质量：缺少 stale、offline、invalid、calibration、unit 等
   数据质量字段。
4. 数据库没有版本化迁移：FastAPI 启动用 `create_all`，不适合工业升级和
   回滚。
5. 没有面向现场的诊断：规则命中率、最后执行、失败码、重试次数、物理确认
   延迟、网关离线期间事件补传都没有统一视图。
6. 安全仍是开发级：Spring Boot 存在默认 JWT 回退值，FastAPI CORS 允许
   `*`，MQTT ACL/TLS、设备证书、角色权限和操作审计尚未部署。
7. OTA、配置版本、回滚、备份恢复、设备更换和故障隔离尚未形成产品流程。

## 6. 推荐的工业化闭环

先做一个能验收的真实纵向切片，不要继续横向堆页面：

```text
节点 A 温度/雷达
  -> 网关本地规则命中
  -> 节点 B 继电器/风扇动作
  -> 节点 B 回报物理状态
  -> 云端记录 rule_execution + command + telemetry
  -> 页面显示触发、动作、结果和耗时
```

### 6.1 统一设备/点位契约

建议区分三种标识：

- 云端设备 ID：`gw-001-zb-c49d`，全局唯一；
- 网关本地 ID：`zb-c49d`，仅用于 Zigbee 规则和命令；
- 点位键：`relay.on_off`、`fan.mode`、`servo.pulse_us`、`sensor.lux`。

最小点位字段：

```json
{
  "key": "relay.on_off",
  "kind": "actuator",
  "value_type": "bool",
  "unit": null,
  "readable": true,
  "writable": true,
  "command": "on|off|toggle",
  "state_metric": "on_off"
}
```

规则配置始终保存云端设备 ID；在 `rule_dispatch` 最靠近网关的一层统一转换为
短 ID，并在返回给前端时保留云端 ID。转换必须有单元测试，不能靠页面约定。

### 6.2 命令状态语义

建议把命令生命周期拆清楚：

```text
queued -> sent -> accepted -> confirmed
                    |             |
                    +-> failed / timeout / superseded
```

- `sent`：已发布到 MQTT；
- `accepted`：网关/Zigbee 栈接受请求；
- `confirmed`：收到目标执行器的物理状态；
- `failed/timeout`：带稳定错误码和详情。

每个命令必须携带唯一 `request_id`，并记录来源：

```text
source_type = manual | rule | schedule | system
source_id   = user/rule_execution id
rule_id     = 可空
event_id    = 可空
```

### 6.3 规则执行事件

新增 `RuleExecution` 记录，至少包含：

- `event_id`、`rule_id`、`rule_version`；
- 触发设备、条件快照、condition 命中时间；
- 动作列表、每个动作的 target/point/desired value；
- 产生的 `request_id` 和 command id；
- 执行状态、错误码、重试次数；
- 网关本地时间、云端接收时间、物理确认时间。

`rule_ack` 继续只表示规则配置同步，不承担执行结果。

### 6.4 节点 B 状态回报

增加一个统一的状态包，事件变化时立即上报，心跳时周期上报：

```json
{
  "relay": 1,
  "buzzer": 0,
  "fan_mode": 1,
  "servo_pulse_us": 1500,
  "rgb": 0,
  "fault": 0,
  "boot_id": "..."
}
```

云端以物理状态作为最终事实来源；网关 `cmd_ack` 只能标记 accepted，不能直接
标记 confirmed。

### 6.5 告警与场景收口

- 将 `SceneRule` 合并到统一 `Rule`，或明确废弃，避免两套规则；
- 告警只保留一个权威存储，Spring Boot 页面查询云 FastAPI 的告警接口，
  或由同步任务写入本地只读投影；
- 告警记录关联 `rule_execution_id`、device、point、rule、command 和 ACK；
- 页面增加“最后触发、最后成功、失败原因、确认人、确认时间”。

## 7. 实施顺序

### 阶段 A：契约修复（先做）

1. 修正 `Rules.vue` 的 `d.id`、`lux`、`radar_presence` 和能力过滤。
2. 在 `rule_dispatch` 做完整设备 ID -> 短设备 ID 的递归转换并补单测。
3. 规则 API 校验目标设备属于同一网关、动作点位可写、指标存在。
4. 修正固件解析兼容两种 ID 形式，避免升级期间断链。

验收：保存一条“节点 A 雷达有 presence -> 节点 B relay on”的规则，串口看到
规则命中、Zigbee 下行和节点 B 真实状态回报；云端能看到完整执行记录。

### 阶段 B：设备和点位

1. 增加 Device 角色/能力字段和 Point 表。
2. gateway 发布 retained discovery，后端持久化能力。
3. 页面按 capabilities 动态渲染传感器和执行器卡片。
4. 节点 B 上报全部执行器状态。

### 阶段 C：闭环审计

1. Command 增加 `request_id/source/error/confirmed_at`，建立唯一索引。
2. 新增 RuleExecution 和告警关联。
3. 网关离线上报缓存，重连后幂等补传。
4. 页面增加命令和规则执行时间线。

### 阶段 D：工业运维

1. 数据库迁移、备份恢复、保留策略和灰度回滚。
2. MQTT ACL/TLS、设备身份、RBAC、操作审计。
3. OTA、版本清单、健康诊断、告警通知和维护模式。
4. 形成现场验收脚本和故障演练。

## 8. 当前下一步

建议不要在现阶段继续扩展页面数量。下一步先完成阶段 A 的一条真实链路，
以“规则命中 -> 动作 accepted -> 节点 B 物理状态 confirmed -> 云端审计可见”
为完成标准，再进入设备/点位模型和工业运维建设。
