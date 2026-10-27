# 新对话提示词：上位机全栈重构（2026-10-27）

> 使用方法：把本文件内容复制到新对话的第一条消息。
> 新对话 Agent 应先读仓库内相关文档，再动手。

---

# 任务：IoT 上位机全栈重构（云中介 + 本地全栈）

## 项目背景

这是 ESP32-C6 三层架构 IoT 原型项目（Zigbee 节点 → 网关 → WiFi/MQTT → 云端/本地服务）。
当前上位机只是「传感器上报 → 数据库 → 展示」的单向 demo，需要重构为工程化 IoT 全栈架构。

## 请先阅读

1. `docs/HANDOFF/README.md`（交接索引）
2. `docs/HANDOFF/_2026-10-27.md`（最新入口摘要）
3. `docs/HANDOFF_2026-10-27.md`（完整交接）
4. `docs/UPPER_COMPUTER_REFACTOR_PLAN_2026-10-27.md`（重构方案）
5. `docs/UPPER_COMPUTER_REFACTOR_DISCUSSION_2026-10-27.md`（讨论记录）
6. `server/README.md`、`server/backend/app/`（现有服务端代码）
7. `docs/SERVER_DEPLOYMENT.md`（部署文档，含服务器信息，密码在服务器 .env 不读）

## 目标架构

```
ESP32 → MQTT → 阿里云ECS(Mosquitto + FastAPI入库 + 命令API + MySQL + Grafana)
                          ↑
                          │ REST API（公网，带认证）
                  本地电脑(Spring Boot 业务后端 + Vue3 前端)
```

- 云服务器继续用 **FastAPI**（内存仅 1.6GB，跑不动 JVM+MySQL+Grafana）
- 本地新建 **Spring Boot** 业务后端（Java 17+ / Spring Boot 3.x）
- 本地新建 **Vue3** 前端（Vite + Pinia + Vue Router + Element Plus + ECharts）
- **Grafana 保留**做运维监控
- API 设计预留小程序 / 鸿蒙 App 对接

## 具体任务

### 1. 云 FastAPI 改造（复用现有代码）

在 `server/backend` 现有 FastAPI 基础上增加：
- 认证（API Key 或 JWT），供本地 Spring Boot 调用
- 命令下发 API：`POST /api/devices/{id}/commands`
- 历史数据查询 API：`GET /api/devices/{id}/telemetry?from=&to=`
- 设备状态 API：`GET /api/devices`
- 保持 MQTT 安全（账号分离 + ACL 已有）

### 2. 本地 Spring Boot 业务后端（新建）

- 目录：`server/springboot`（新建）
- 技术栈：Java 17+ / Spring Boot 3.x / Maven / MyBatis-Plus 或 JPA
- 职责：
  - 调用云 FastAPI 获取设备数据、下发命令
  - 用户管理、设备管理、场景联动规则、告警规则
  - 提供 REST API 给 Vue3 前端和移动端（预留）

### 3. 本地 Vue3 前端（新建）

- 目录：`web` 或 `frontend`（新建）
- 技术栈：Vue3 + Vite + Pinia + Vue Router + Element Plus + ECharts
- 页面：登录、设备总览、实时数据、历史曲线、设备控制面板、场景规则、告警日志

### 4. 联调

- 打通：Vue3 → Spring Boot → 云 FastAPI → MQTT → 设备 → ACK 回执 → 展示

## 硬性约束

- 全程简体中文；每轮只做一件事，做完停下汇报
- 改文件前先读文件确认行号，改完说明改了哪几行
- 不读取/不写入密码文件（wifi_secrets.h / mqtt_secrets.h / server/.env 等）
- 不部署、不重启服务器（除非用户明确要求）；本轮先在本地开发
- 不 git add -A，只显式添加相关文件
- 每次会话结束必须更新 `docs/HANDOFF_2026-10-27.md` 和 `docs/HANDOFF/_2026-10-27.md`（或当天日期文件）
- 现有 FastAPI 代码尽量复用，不要重写

## 参考

- 现有服务端：`server/backend/app/`（FastAPI + MQTT + MySQL）
- 部署文档：`docs/SERVER_DEPLOYMENT.md`
- 重构方案：`docs/UPPER_COMPUTER_REFACTOR_PLAN_2026-10-27.md`

## 第一轮建议

先阅读上述文档，梳理现有 FastAPI 的 API 结构（路由、模型、MQTT 服务），然后输出：
1. 当前 FastAPI 已有 API 清单
2. 云 FastAPI 需要新增/修改的端点清单
3. Spring Boot 项目的目录结构和依赖清单
4. Vue3 项目的目录结构和页面清单
5. 分步实施计划

确认后开始第一步（云 FastAPI 改造）。
