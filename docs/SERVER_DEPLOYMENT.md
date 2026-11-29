# IoT-Home 服务器部署文档

## 服务器信息

- 公网IP: 8.163.110.27
- 用户名: root
- 密码: 见仓库外凭据保存位置；不要写入仓库（建议使用 SSH key）

## 登录方式

### SSH 登录（免密）
ssh root@8.163.110.27
注意：免密登录，直接就是 root 用户，不需要 sudo su

### VNC 登录
- 通过阿里云控制台 VNC 连接
- 用户名：root
- 密码：见仓库外凭据保存位置；不要写入仓库（建议使用 SSH key）

## 项目信息

### IoT-Home 项目
- 仓库地址：https://github.com/qinyeniu/iot-home.git
- 项目路径：/root/iot-home
- 配置文件：/root/iot-home/server/docker-compose-minimal.yml

### 端口分配
- Mosquitto: 1883（MQTT TCP）、9001（WebSocket；明文端口不应直接暴露公网）
- MySQL: 3307
- FastAPI: 8000
- Grafana: 3000
- 公网生产前需增加 TLS/WSS、VPN 或云防火墙白名单

### 登录信息

用户名保留在本节，真实密码统一放在服务器的 `/root/iot-home/server/.env`，不要写入文档或 Git：

- MQTT 用户名: iot_user
- MySQL 用户名: iot_home
- Grafana 用户名: admin

## 启动服务

cd /root/iot-home/server
test -f .env || cp .env.example .env  # 首次部署：编辑 .env 填入真实值
docker compose -f docker-compose-minimal.yml up -d


## MQTT 认证迁移

新版本会在 Mosquitto 容器启动时从 `.env` 生成密码和 ACL。迁移过程中**不需要打开匿名访问**，避免公网设备被未授权连接。

1. 在服务器 `.env` 中配置后端/网关分离账号，并临时设置 `MQTT_ENABLE_LEGACY_ACCOUNT=true`；
2. 重建 Mosquitto，使新账号和旧 `MQTT_USER` 账号可以共存；
3. 确认 FastAPI 使用后端独立账号连接、订阅和发布命令正常；
4. 烧录包含网关独立账号的新固件，确认 MQTT、遥测和下行命令正常；
5. 将 `MQTT_ENABLE_LEGACY_ACCOUNT=false` 并再次重建 Mosquitto，移除旧账号；
6. 全程保持 `MQTT_ALLOW_ANONYMOUS=false`；
7. 验证匿名连接被拒绝、跨网关访问被拒绝，API、Grafana 和网关遥测均正常。

完整说明见 `docs/MQTT_SECURITY_HARDENING.md`。

## 规则联动迁移（2026-11-29）

本次上线包含 4 个**可重复执行**的增量迁移，顺序不能颠倒：

1. `2026-11-29_command_audit.sql`：命令审计字段；
2. `2026-11-29_rule_execution.sql`：规则执行审计表；
3. `2026-11-29_rule_command_link.sql`：命令关联 `execution_id`；
4. `2026-11-29_rule_trigger_condition.sql`：触发条件列。

在服务器执行（不要 `cat .env`，下面只引用变量）：

```bash
cd /root/iot-home/server
set -a; . ./.env; set +a

# 0) 先备份当前数据库
mkdir -p /root/iot-home/backups
docker exec iot-mysql sh -c \
  'exec mysqldump -uroot -p"$MYSQL_ROOT_PASSWORD" "$MYSQL_DATABASE"' \
  > "/root/iot-home/backups/mysql-$(date +%Y%m%d-%H%M%S).sql"

# 1) 按顺序执行迁移（任一失败立即停止）
for f in \
  2026-11-29_command_audit.sql \
  2026-11-29_rule_execution.sql \
  2026-11-29_rule_command_link.sql \
  2026-11-29_rule_trigger_condition.sql
do
  echo ">>> $f"
  docker exec -i -e MYSQL_PWD="$MYSQL_PASSWORD" iot-mysql \
    mysql -u"$MYSQL_USER" "$MYSQL_DATABASE" \
    < "mysql/migrations/$f" || exit 1
done

# 2) 同步代码后重建后端（本仓库当前分支尚未 push）
docker compose -f docker-compose-minimal.yml up -d --build backend
docker compose -f docker-compose-minimal.yml logs --tail=100 backend
```

验证接口（旧代码在迁移前对 `/api/rule-executions` 返回 404）：

```bash
curl -fsS http://127.0.0.1:8000/api/health
curl -fsS "http://127.0.0.1:8000/api/rule-executions?limit=1"
```

两条都返回 200 后，再做一次无副作用真实联动：

1. 创建规则：`zb-941c` 温度 `> 0` → `zb-9f70` 蜂鸣器
   `{"value":0}`（关闭蜂鸣器，不产生噪声）；
2. 等至少一个节点 A 遥测周期（约 30 s）；
3. 查询 `GET /api/rule-executions?rule_id=<规则ID>`，确认
   `status=dispatched`、`trigger_condition` 指向温度条件；
4. 查询 `GET /api/rule-executions/{execution_id}/commands`，
   确认存在关联 `command` 审计行；
5. 删除测试规则，确认后续不再新增执行记录。

蜂鸣器没有物理状态回读，只能验证到 `dispatched`；不要把它标记为
`confirmed`。只有 relay 等有物理状态回报的执行器才允许进入
`confirmed`。

也可以直接用仓库脚本自动完成上述 5 步：

```bash
python3 tools/rule_link_smoke.py
```

- 默认创建“`zb-941c` 温度 > 0 → `zb-9f70` 蜂鸣器关闭”；
- 等待 `/api/rule-executions` 出现执行记录，并查询关联 commands；
- 无论成功失败都会删除测试规则；
- 旧代码未部署时返回退出码 2，并明确打印
  `/api/rule-executions 404`；
- 蜂鸣器若被标成 `confirmed`，脚本判定失败；
- 可用 `--timeout`、`--interval`、`--gateway`、`--trigger-device`、
  `--target-device` 调整，`--keep-rule` 仅用于排障。

## MySQL 连接耗尽排查（2026-11-29）

症状：`/api/health` 返回 200，但 `/api/devices`、`/api/rules`
长时间无响应；`docker ps` 显示 `iot-mysql ... (unhealthy)`。

先只读确认连接数：

```bash
docker exec iot-mysql sh -c \
  'MYSQL_PWD="$MYSQL_ROOT_PASSWORD" mysql -uroot -e "SHOW STATUS LIKE \"Threads_connected\"; SHOW STATUS LIKE \"Max_used_connections\"; SHOW VARIABLES LIKE \"max_connections\";"'
```

如果 `Threads_connected` 接近 `max_connections`，先做运行时恢复：

```bash
docker update --memory 320m --memory-swap 640m iot-mysql
docker exec iot-mysql sh -c \
  'MYSQL_PWD="$MYSQL_ROOT_PASSWORD" mysql -uroot -e "SET GLOBAL max_connections=30"'
docker compose -f docker-compose-minimal.yml restart backend
sleep 20
curl -fsS 'http://127.0.0.1:8000/api/devices?limit=1' >/dev/null && echo DEVICES_OK
```

永久配置（本仓库已改，需同步到服务器后重建）：

- compose MySQL：`--max_connections=30`、`memory: 320M`；
- Grafana MySQL datasource：`maxOpenConns: 5`、`maxIdleConns: 2`；
- backend：连接池 `5+5`、`pool_timeout=10`、
  `pool_pre_ping=True`、`pool_recycle=1800`；
- `/api/health`：2 秒超时的 `SELECT 1` 探测，返回
  `database: ok/down` 和 `status: healthy/degraded`。

### 资源预算复核（2026-11-29）

故障当天 `free -m`：总内存 1608 MB、已用 828 MB、可用 572 MB
（含可回收 cache）。生产使用 `docker-compose-minimal.yml`，
各容器内存上限合计 606 MB：

| 容器 | 内存上限 | 说明 |
|---|---:|---|
| `iot-mosquitto` | 30M | 当前连接量很小 |
| `iot-mysql` | 320M | `innodb_buffer_pool_size=48M` |
| `iot-backend` | 160M | 单 uvicorn worker，连接池上限 10 |
| `iot-grafana` | 96M | 仅一个 MySQL 数据源，`maxOpenConns=5` |

峰值数据库连接估算：backend 10 + Grafana 5 + 健康检查 1 +
人工运维 1 = 17。`max_connections=30` 留 13 个余量，
既覆盖峰值，也避免在小机器上放开过多按连接分配的内存。

MySQL 单连接常驻缓冲约 1–1.5 MB（`thread_stack` 约 280 KB，
read/sort/join/read_rnd 各 256 KB）。30 连接约 30–45 MB，
叠加基础进程与 48 MB buffer pool，峰值预计 180–220 MB，
低于 320M 上限。

容器上限合计 606 MB，加宿主/Docker/SSH 约 300–350 MB，
最坏约 950 MB，仍可保留 600 MB 以上，满足维护计划
“至少保留 250–350 MB”的红线。因此保留 MySQL 320M，
只把 `max_connections` 从 50 下调到 30；Grafana 维持 96M，
不按可选的 `docker-compose-resource-guard.yml` 抬到 160M。
若后续看板加载出现 OOM，再单独评估升到 128M。

## 停止服务

cd /root/iot-home/server
docker compose down

## 查看状态

docker compose ps
docker stats
