# IoT-Home 本地业务后端（Spring Boot）

本地电脑运行的业务后端，负责：
- 调用云 FastAPI 获取设备数据、下发命令（云 API 带 `X-API-Key` 认证）
- 本地业务：用户管理、场景联动规则、告警日志
- 提供 REST API 给 Vue3 前端和未来小程序/鸿蒙 App

## 技术栈

- Java 21 / Spring Boot 3.3.5 / Maven
- MyBatis-Plus 3.5.7（本地业务库）
- Spring Security + JWT（本地用户认证）
- WebClient（调用云 FastAPI）
- Springdoc OpenAPI（接口文档）

## 目录结构

```
server/springboot/
├── pom.xml
├── .mvn/apache-maven-3.9.9/       # 本地 Maven（无需全局安装）
└── src/main/java/com/iothome/
    ├── config/        # 云 API 属性、Security 配置
    ├── controller/     # Auth / Device / Scene / Alert
    ├── service/        # 云 API 客户端、用户服务
    ├── mapper/         # MyBatis-Plus Mapper
    ├── entity/        # User / Device / SceneRule / AlertLog
    ├── dto/           # 统一 Result、登录、命令 DTO
    ├── security/        # JWT 工具 + 过滤器
    └── common/         # 全局异常、业务异常
```

## 快速开始

### 1. 准备 MySQL 本地库

```sql
-- 连接本地 MySQL（如 Docker 中 3307 端口）
CREATE DATABASE iot_home_local DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
-- 然后执行 src/main/resources/db/schema.sql 建表
```

### 2. 配置环境变量

```bash
# 云 FastAPI 地址（默认 http://8.163.110.27:8000）
export CLOUD_FASTAPI_BASE_URL=http://8.163.110.27:8000
# 云 FastAPI 的 API Key（与云 .env 的 API_KEYS 一致）
export CLOUD_FASTAPI_API_KEY=your-api-key
# 本地 MySQL 密码
export MYSQL_PASSWORD=your-mysql-password
# JWT 密钥（生产必须改）
export JWT_SECRET=your-long-random-secret
```

### 3. 构建与运行

```bash
# 编译（使用项目内置 Maven）
.mvn\apache-maven-3.9.9\bin\mvn.cmd clean package

# 运行
java -jar target\iot-home-springboot-0.1.0.jar
```

### 4. 测试

```bash
.mvn\apache-maven-3.9.9\bin\mvn.cmd test
# 使用 H2 内存库，无需 MySQL
```

## API 概览

| 方法 | 路径 | 说明 | 认证 |
|---|---|---|---|
| POST | /api/auth/login | 登录获取 JWT | 无 |
| GET | /api/devices | 设备列表（透传云 API） | JWT |
| GET | /api/devices/{id} | 设备详情 | JWT |
| GET | /api/devices/{id}/telemetry | 历史遥测（from/to/metric） | JWT |
| POST | /api/devices/{id}/commands | 命令下发 | JWT |
| GET | /api/scenes | 场景规则列表 | JWT |
| POST | /api/scenes | 新增场景规则 | JWT |
| PUT/DELETE | /api/scenes/{id} | 修改/删除场景规则 | JWT |
| GET | /api/alerts | 告警日志 | JWT |
| POST | /api/alerts | 新增告警 | JWT |

- 统一返回格式：`{ "code": 0, "message": "ok", "data": ... }`
- 登录后请求头：`Authorization: Bearer <token>`
- 接口文档：`http://localhost:8080/swagger-ui.html`

## 与云 FastAPI 的关系

```
Vue3 → Spring Boot (8080) → 云 FastAPI (8000, X-API-Key) → MQTT → ESP32
```

- Spring Boot 是业务层，云 FastAPI 是数据中介
- 设备数据不在本地存储，实时查询透传云 API
- 本地库只存用户、场景规则、告警日志

## 默认账号

- 用户名：`admin` / 密码：`admin123`（见 schema.sql，生产必须修改）
