# 上位机架构重构讨论（2026-10-27）

## 用户想法（原始记录）

用户希望把上位机改造成「云电脑作为数据储存与命令下发中介」的模式，受华为云 + 鸿蒙 HiLink 架构启发：

```
末端节点 --TCP/UDP--> 华为云(IoT平台) --请求/下发--> 鸿蒙App
```

参考这种模式，用户希望：
1. **云电脑（云服务器）作为中介**：存储数据 + 中转命令下发
2. **本地电脑跑前后端服务**：从云拉数据 / 发命令，**减轻云服务器压力**
3. 架构更**工程化**，像真正的产品架构

## 用户技术栈（2026-10-27 确认）

- 前端：**Vue3**（已学）
- 后端：**Java Spring Boot**（已学）
- 移动端：**小程序**、**鸿蒙应用开发**（已学）
- 目标：成为**物联网全栈技术人员**

## 现有架构（改造前）

```
ESP32节点 -> MQTT(1883) -> FastAPI(订阅入库) -> MySQL -> Grafana / REST API
                ^                                    |
                |___________ 命令下发 ____________|
```

- 部署：阿里云 ECS 8.163.110.27，**内存约 1.6GB**，Docker Compose（Mosquitto + MySQL + FastAPI + Grafana）
- 本地：同一套 Docker Compose 开发
- 现状问题：目前只是「传感器 -> 数据库 -> 展示」的单向上报 demo，没有成熟的产品架构

## 最终确认决策（2026-10-27 用户全部确认）

1. **云平台**：继续用现有**阿里云 ECS**（8.163.110.27），不迁移华为云 IoTDA
2. **数据入库**：**云服务器入库**——云上 FastAPI 订阅 MQTT 写 MySQL，本地随时拉取，设备离线不丢数据
3. **命令下发**：**云服务器提供命令 API**——本地调用云API → 云发布 MQTT → 设备执行
4. **前端**：**自研 Dashboard（Vue3）** + 保留 Grafana 监控
5. **方案 A**：云上继续用 **FastAPI**（轻量，适配 1.6GB 内存）；本地用 **Spring Boot** 做业务后端 + **Vue3** 前端
6. **前端部署**：先**本地跑**（npm run dev），后续再部署到云服务器（Nginx 托管）
7. **移动端**：现在**不做小程序/鸿蒙 App**，但 REST API 设计预留，将来可直接对接

## 目标架构（方案A）

```
ESP32 -> MQTT -> 阿里云ECS(Mosquitto+FastAPI入库+命令API+MySQL+Grafana)
                                  ^
                                  | REST API（公网）
                          本地电脑(Spring Boot业务后端 + Vue3前端)
```

- 设备 → 云：MQTT 上报，FastAPI 订阅入库
- 云 → 设备：FastAPI 命令 API → MQTT 下发
- 本地 Spring Boot：调用云 API 拿数据/发命令，做业务逻辑（用户/场景/告警）
- 本地 Vue3：调 Spring Boot 显示数据、控制设备
- Grafana：保留，做时序监控
- API 预留：Spring Boot REST API 设计为可被小程序/鸿蒙 App 直接调用

## 文档与提示词

- 重构方案：`docs/UPPER_COMPUTER_REFACTOR_PLAN_2026-10-27.md`
- 新对话提示词：`docs/UPPER_COMPUTER_REFACTOR_PROMPT_2026-10-27.md`
