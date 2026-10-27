# 上位机全栈重构方案（2026-10-27）

## 一、重构目标

把现有「ESP32 → MQTT → FastAPI → MySQL → Grafana」的单向上报 demo，重构为「**云服务器做数据中介 + 本地全栈业务**」的工程化 IoT 架构，体现物联网闭环（传感器上报 → 云端存储 → 业务决策 → 命令下发 → 设备执行）。

## 二、用户技术栈

- 前端：Vue3（已学）
- 后端：Java Spring Boot（已学）
- 移动端：小程序、鸿蒙应用开发（已学，本次不做但预留 API）

## 三、现状与约束

### 现有系统
- ESP32-C6 网关（COM6）通过公网 MQTT(1883) 接入阿里云 ECS
- 云服务器：阿里云 ECS 8.163.110.27，**内存约 1.6GB**
- 现有 Docker 服务：Mosquitto(1883) + MySQL(3307) + FastAPI(8000) + Grafana(3000)
- 固件已有：传感器上报、命令下发、ACK回执、设备状态监控、RF策略

### 硬约束
- 云服务器内存 1.6GB，跑不动 Spring Boot(JVM ~500MB) + MySQL + Grafana
- 因此云服务器继续用轻量 FastAPI，Spring Boot 放本地

## 四、目标架构

```
┌─────────┐   MQTT    ┌───────────────────────────────┐
│ ESP32   │◄────────►│  阿里云 ECS（1.6GB）            │
│ 节点A/B │           │  Mosquitto（消息中转）           │
└─────────┘           │  FastAPI（MQTT入库+命令API）    │
                      │  MySQL（数据存储）              │
                      │  Grafana（监控，可选保留）       │
                      └───────────────┬───────────────┘
                                      │ REST API（公网，带认证）
                       ┌──────────────▼───────────────┐
                       │  本地电脑                      │
                       │  Spring Boot（业务逻辑后端）     │
                       │  Vue3 Dashboard（前端）        │
                       │  (预留)小程序/鸿蒙App API      │
                       └──────────────────────────────┘
```

## 五、模块划分

### 1. 云服务器（FastAPI 薄层，改造现有）

- 职责：MQTT 订阅入库、设备在线状态、命令下发 API、历史数据查询 API
- 现有代码：`server/backend`（FastAPI，已实现大部分）
- 改造点：
  - 增加**认证**（API Key / JWT），供本地 Spring Boot 调用
  - 增加**命令下发 REST API**（POST /api/devices/{id}/commands）
  - 增加**历史数据查询 API**（GET /api/devices/{id}/telemetry?from=&to=）
  - 增加**设备状态 API**（GET /api/devices）
  - 保持 MQTT 安全（账号分离 + ACL，已有）

### 2. 本地 Spring Boot 业务后端（新建）

- 技术栈：Java 17+ / Spring Boot 3.x / Maven / MyBatis-Plus 或 JPA
- 职责：
  - 调用云 FastAPI 获取设备数据、下发命令
  - 业务逻辑：用户管理、设备管理、场景联动规则、告警规则、历史查询
  - 提供 REST API 给 Vue3 前端和小程序/鸿蒙（预留）
- 建议目录：`server/springboot`（新）

### 3. 本地 Vue3 前端（新建）

- 技术栈：Vue3 + Vite + Pinia + Vue Router + Element Plus + ECharts
- 页面：
  - 登录页
  - 设备总览（卡片：温度/湿度/光照/气压/空气质量/雷达）
  - 实时数据（WebSocket 或轮询）
  - 历史曲线（ECharts，调 Spring Boot API）
  - 设备控制面板（继电器开关、舵机角度、WS2812颜色、蜂鸣器、语音）
  - 场景联动规则配置（如：光照低→开灯）
  - 告警日志
- 建议目录：`web` 或 `frontend`（新）

### 4. Grafana（保留）

- 继续作为运维监控看板，查看历史趋势、排障
- 不参与业务控制

## 六、数据流

### 上报链路
ESP32 传感器 → MQTT topic → FastAPI 订阅 → MySQL → (本地 Spring Boot 调云 API 查询) → Vue3 展示

### 命令下发链路
Vue3 点击按钮 → Spring Boot API → 云 FastAPI 命令 API → MQTT topic → ESP32 执行 → 回执 ACK → FastAPI 更新状态 → Spring Boot/Vue3 显示结果

## 七、API 设计（预留移动端）

- Spring Boot 提供 REST API，设计为可被小程序/鸿蒙 App 直接调用
- 统一返回格式：`{ code, message, data }`
- 认证：JWT（登录后获取 token，后续小程序/鸿蒙复用）
- 示例端点：
  - `POST /api/auth/login`
  - `GET /api/devices`
  - `GET /api/devices/{id}/telemetry`
  - `POST /api/devices/{id}/commands`
  - `POST /api/scenes`（联动规则）
  - `GET /api/alerts`

## 八、实施步骤（建议顺序）

1. 云 FastAPI 改造：加认证 + 命令 API + 历史数据 API（可先用 curl 验证）
2. 新建 Spring Boot 项目：搭骨架、调通云 API
3. 新建 Vue3 项目：搭骨架、登录、设备列表
4. 前后端联调：实时数据 + 命令下发 + 历史曲线
5. 场景联动规则（可选，可在 Spring Boot 实现定时扫描 + 调云 API 发命令）
6. 部署：Vue3 构建后可选部署到云服务器 Nginx；Spring Boot 可选部署（需升级内存）

## 九、注意事项

- 不读取/不写入密码文件（wifi_secrets.h / mqtt_secrets.h / server/.env 等）
- 不部署、不重启服务器（除非用户明确要求）；本方案先在本地开发
- 不 git add -A，只显式添加相关文件
- 每轮只做一件事，做完更新交接文档
- 现有 FastAPI 代码是 Python，重构时尽量复用，不要重写

## 十、参考文档

- 现有服务端：`server/README.md`、`server/backend/app/`
- 部署文档：`docs/SERVER_DEPLOYMENT.md`
- 讨论记录：`docs/UPPER_COMPUTER_REFACTOR_DISCUSSION_2026-10-27.md`
