# IoT-Home Initial Baseline

Date: `2026-11-08`
Status: `initial dual-baseline snapshot`

## 1. 用途

为后续固件、服务器和前端工作提供产品与架构共同基线；后续任务必须先对照本快照和最新交接文档。

## 2. 当前权威文档

- `AGENTS.md`
- `docs/HANDOFF/README.md`
- `docs/HANDOFF/_2026-11-08.md`
- `docs/HANDOFF_2026-11-08.md`
- `docs/IOT_SYSTEM_ARCHITECTURE_2026-10-28.md`
- `docs/SOFTAP_PROVISIONING_API_CONTRACT.md`
- `docs/PROVISIONING_SESSION_DESIGN.md`
- `docs/PROVISIONING_HTTP_ADAPTER_DESIGN.md`
- `docs/PROVISIONING_WIFI_TEST_INTEGRATION_DESIGN.md`
- `docs/LOCAL_PROVISIONING_CREDENTIALS_DESIGN.md`

## 3. 产品基线

### 3.1 当前事实

- ESP32-C6 Zigbee 节点、网关、Wi-Fi/MQTT、FastAPI/MySQL 三层原型。
- 网关负责 Zigbee 聚合、云端命令桥接、RF 功率管理、本地规则和本地界面。
- 节点 A 负责多传感器采集，节点 B 负责多执行器控制。
- 电池 SED 是独立实验固件，硬件续航尚未验收。

### 3.2 非目标

- 不在没有硬件确认的情况下改变已验证 Zigbee 网络参数。
- 不把凭据写入日志、文档或命令参数。
- 不在当前 8 小时长稳期间烧录或打开 COM6/COM7。

## 4. 架构基线

### 4.1 当前事实

- 网关默认启动路径是现有编译配置/NVS bundle + Wi-Fi STA + MQTT + Zigbee Coordinator。
- 配网主机组件 S0/S1/S2 已存在并有主机测试。
- 真实 SoftAP、`esp_http_server`、配网页面、候选 Wi-Fi/MQTT 测试和 bundle commit 尚未接入网关运行时。

### 4.2 非协商边界

- 配网正常运行路径必须默认关闭。
- 配网测试配置只存在 RAM，不得在测试失败或取消时写 NVS。
- 只有测试通过后显式 `/commit` 才允许写 A/B bundle。
- 配网硬件故障不得破坏原 STA/MQTT 配置或 Zigbee NVRAM。
- 测试状态、响应和日志不得回显密码。

## 5. 当前风险

- 网关应用分区当前剩余 60%，HTTP server、页面和运行时仍会增加体积。
- 当前 8 小时长稳占用 COM6/COM7，配网硬件验收必须排在长稳之后。
- `firmware/node_zigbee/components/sensors/ld2410c_uart.c` 有未提交的偏移修正。

## 6. 对齐用途

- 产品行为与验收先对产品基线。
- 文件归属、组件边界、持久化与兼容先对架构基线。
- 同时影响产品流程和运行时边界时按 `scope: both` 处理。
