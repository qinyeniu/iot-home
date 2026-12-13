# 规则引擎断网自洽联调测试方案（P5）

更新时间：2026-10-28
适用阶段：P5 联调（断网自洽测试 + 命令 ACK 全链路）
前置：P1 云 FastAPI 扩展 / P2 网关规则引擎 / P3 SpringBoot 规则对接 / P4 Vue3 规则界面 均已完成
状态：**待真机硬件窗口执行**；当前仅本地代码路径核对与方案确认，不烧录、不部署

## 1. 测试目标

验证产品级架构的核心承诺：**断网时网关+节点仍能完成跨节点联动与告警**，网络恢复后补发离线消息。

具体验证：

1. 规则配置经云端 → MQTT `rule/set/<rule_id>`（QoS1, retained）逐条下发到网关，网关 NVS 缓存；
2. **拔网线后**，节点遥测仍能触发网关本地规则动作（ZCL 命令），不依赖 Wi-Fi/MQTT；
3. 断网期间的 `alert`、`rule/ack`、遥测进入 outbox，重连后按序补发；
4. 命令 `cmd_ack` 全链路：上位机 → SpringBoot → 云 → MQTT → 网关 → ZCL → 节点执行 → `cmd_ack` 回执 → 云 → 前端可见；
5. `rule/ack` 回执覆盖 `active / conflict / error / deleted` 状态。

## 2. 代码路径核对（已确认，2026-10-28）

### 2.1 规则触发链路（本地，不依赖网络）

```text
Zigbee 节点上报
  → zb_handle_report_event()（main.c:2569）
  → iot_rule_engine_on_telemetry(addr)   （iot_rule_engine.c:607）
  → rule_eval_conditions() 本地条件求值
  → rule_execute_actions()（iot_rule_engine.c:373）
      ├─ command 动作 → s_cb.command_exec(addr, cmd)  → ZCL On/Off 本地入栈（不依赖 MQTT）
      └─ alert 动作   → mqtt_pub_retained("alert", ..., false)
                           → 断网时进入 mqtt_outbox_store()（main.c:1977）
```

### 2.2 离线缓冲与补发

- `mqtt_pub_retained()`（main.c:1959-1978）：非 retained 消息在断网时写入有界 FIFO outbox（`MQTT_OUTBOX_LEN=30`）；
- `mqtt_outbox_flush()`（main.c:1990）：重连后按先进先出补发；
- `zb_forward_task()` 主循环（main.c:2743）每轮调用 `mqtt_outbox_flush()`；
- 网关 retained 状态（`status_resync`）重连后由 `zb_publish_known_statuses()` 重新发布，不占用 outbox。

### 2.3 命令回执

- `gateway_handle_node_cmd()`（main.c:1536-1540）：ZCL On/Off 命令成功入栈后发布 `cmd_ack`；
- `gateway_publish_cmd_ack()`（main.c:1595-1622）：发布到 `nodes/zb-XXXX/cmd_ack`，含 `request_id/device/command/status=success`；
- 云端 P1 已订阅 `cmd_ack` 并持久化。

### 2.4 规则下发与回执

- 云端 `rule/set/<rule_id>`（QoS1, retained）→ 网关订阅 `rule/set/+` →
  `iot_rule_engine_handle_rule_set()`（iot_rule_engine.c:490）；
- 校验/持久化 NVS（`gwrules/rule_{i}`）后发布 `rule/ack`（`rule_publish_ack()`，iot_rule_engine.c:411）；
- 状态枚举：`active / conflict / error / deleted`。

## 3. 硬性边界

- 只烧录网关应用区（`idf.py -p COM6 app-flash`）；不整片擦除、不刷 bootloader/分区表；
- 不擦 Zigbee NVRAM；
- 不部署/不重启云服务器；若云 MySQL 仍故障，先修复再执行本方案；
- 打开串口监视器可能触发热复位，这是已知现象；
- 断网操作只断开网关 Wi-Fi（拔网线/关 AP），**不影响 Zigbee 本地链路**。

## 4. 前置条件检查

- [ ] 云 FastAPI 已部署且 `/api/rules` 可用（P1）；
- [ ] 云 MySQL 正常（历史 redo log 故障已恢复）；
- [ ] 网关已烧录 P2 固件（`idf.py build` 产物 bin `0x15ef80`）；
- [ ] SpringBoot 8081 运行中，`/api/rules` 可转发（P3）；
- [ ] 前端 5173 运行中，规则页面可访问（P4）；
- [ ] 至少 2 个 Zigbee 节点在线：一个传感器节点（温度），一个执行节点（继电器/开关）；
- [ ] MQTT broker 可达，`rule/set/+`、`cmd_ack`、`alert`、`rule/ack` topic 权限已放开。

## 5. 测试场景与步骤

### 场景 A：规则下发与回执（在线）

1. 前端「规则引擎」页新增规则：
   - 名称：`断网温度测试`；
   - 条件：`temperature > 30`（all）；
   - 动作：`command` → 执行节点 `on`；
   - 优先级 10，启用。
2. 保存后观察：
   - 云端返回 `mqtt_op=upsert`、`mqtt_published=true`；
   - 网关串口日志出现 `rule_set` 解析与 NVS 保存；
   - 网关发布 `rule/ack`，云端 `rule_ack` 订阅收到 `status=active`。
3. 前端列表显示版本 `v1`、下发状态 `upsert/已发布`。

**通过标准**：上述 3 步全部满足。

### 场景 B：断网自洽（核心）

1. 制造高温：加热传感器节点或临时修改上报阈值，使温度 > 30；
2. **断开网关 Wi-Fi**（拔网线或关 AP），记录断开时间；
3. 等待节点下一次上报（默认周期）；
4. 观察执行节点：继电器/开关应**仍被本地触发**（ZCL 命令经 Zigbee 下发）；
5. 观察网关日志：出现 `rule 断网温度测试 action command: ...`，**无 MQTT 依赖错误**；
6. 断网期间产生的 `alert`（若配置）与遥测应进入 outbox，不丢失。

**通过标准**：
- 断网期间执行节点被本地触发 ≥ 1 次；
- 网关无重启、无 panic；
- 日志无 MQTT 相关致命错误。

### 场景 C：重连补发

1. 恢复 Wi-Fi（插回网线/开 AP）；
2. 等待网关重连 MQTT；
3. 观察：
   - `mqtt_outbox_flush()` 日志显示补发条数；
   - 云端收到断网期间缓冲的遥测与 `alert`；
   - 网关 retained 状态 `status_resync` 重新发布。

**通过标准**：
- outbox 补发条数与断网期间产生消息数一致（≤ 30）；
- 云端遥测/告警无缺失。

### 场景 D：命令 ACK 全链路

1. 前端「设备控制」页对执行节点下发 `on`/`off`；
2. 依次经过：SpringBoot → 云 `/api/devices/{id}/commands` → MQTT → 网关 → ZCL → 节点；
3. 网关发布 `cmd_ack`（`nodes/zb-XXXX/cmd_ack`）；
4. 云端订阅收到并持久化；
5. 前端命令状态展示（P4 已含下发状态列，命令 ACK 实时展示为可选增强）。

**通过标准**：`cmd_ack` 在云端可见，`request_id` 与下发命令一致，`status=success`。

### 场景 E：规则版本冲突与删除

1. 云端修改规则（version+1）→ 网关收到 `upsert`，`rule/ack` 返回 `active`；
2. 手工在网关 NVS 写入更高 version（模拟冲突）→ 网关返回 `conflict`；
3. 前端删除规则 → 云端 `mqtt_op=delete`，网关收到 `delete` 后删除本地规则并回执 `deleted`。

**通过标准**：`rule/ack` 状态与预期一致，NVS 缓存与云端最终一致。

## 6. 日志采集与自动判读

建议使用现有串口采集工具：

```powershell
cd C:\Users\HJB\Documents\iot-home
python tools/capture_serial_no_reset.py COM6 backups/p5-offline-YYYYMMDD/gateway.log 900 --overwrite
python tools/capture_serial_no_reset.py COM5 backups/p5-offline-YYYYMMDD/node.log 900 --overwrite
```

日志关键字：

- 规则触发：`rule .* action command`；
- 规则回执：`rule/ack`、`status=active|conflict|error|deleted`；
- 告警：`alert:`、`alert_id`；
- 离线缓冲：`MQTT publish rejected; buffering telemetry`、`MQTT outbox flushed`；
- 命令回执：`cmd_ack`、`request_id`。

## 7. 通过标准汇总

1. 场景 A：规则下发 + `rule/ack active` 成功；
2. 场景 B：断网期间本地动作触发成功，网关稳定；
3. 场景 C：重连后 outbox 补发成功，云端无缺失；
4. 场景 D：`cmd_ack` 全链路成功；
5. 场景 E：版本冲突/删除回执符合协议；
6. 全程网关无重启、无 panic、无内存错误。

## 8. 回退方法

若规则引擎固件异常：

```powershell
cd C:\Users\HJB\Documents\iot-home\firmware\gateway
idf.py build
idf.py -p COM6 app-flash
```

回退到 P2 之前的默认行为需要重新构建不含规则引擎的固件（当前 P2 已并入主固件，回退需从 git 历史恢复 `main.c` 与组件）。

## 9. 风险与说明

- 云 MySQL 历史故障（redo log）若未恢复，场景 A/D 无法执行，需先修复；
- 断网期间 alert 依赖 `command` 之外的 `alert` 动作配置，需在规则中显式添加；
- 规则引擎最多缓存 8 条规则、单条 JSON ≤ 512B，超出会回执 `error/cache full`；
- 相同规则 30s cooldown，测试时需等待冷却或调整条件；
- 命令回执目前只覆盖 ZCL On/Off 路径，RF 功率命令暂不回执。
