# IoT-Home 当前开发计划

更新时间：2026-12-16（Asia/Shanghai）
事实来源：`docs/HANDOFF_2026-12-16.md`、`docs/HANDOFF/_2026-12-16.md`、`docs/HANDOFF_2026-12-15.md`

> 旧的 `docs/PROJECT_SUMMARY.md`、`docs/PROGRESS.md`、`docs/TODO_TOMORROW.md` 只作历史记录；新工作以本文件和最新交接为准。

## 2026-12-16 增补（优先于下文）

- 正式发布收口完成：远端服务器唯一独有热修复（backend Dockerfile
  清华 PyPI 镜像）已回纳本地并提交；本地分支经临时 SSH SOCKS 隧道
  推送到 `origin/codex/gateway-oled-wifi-checkpoint`，提交
  `fdbb044`。
- 部署前服务器脏工作区已备份到
  `/root/iot-home-release-backups/20261216-2100/`；服务器从
  `1ffb079` 重置到 `fdbb044`，5 个幂等迁移全部成功，backend
  重建、grafana 重启、只读 schema 验收全部通过。
- 部署后现网复核：`/api/health` healthy、`database=ok`、
  `mqtt_connected=true`；规则 `gw-001-rule-0006` 保持
  **v18 enabled**；节点 B `gw-001-zb-b20f` 在线且 `on_off=0`；
  backend 无错误日志；服务器已跟踪工作区干净。
- 回归结果：后端 295 passed / 3 skipped / 74 subtests；前端
  19/19 + build；固件总检通过；工具主机测试 93 passed。
- `tools/deploy_server.py` 已支持 `--identity`、5 个迁移顺序执行和
  完整 schema 只读验收；后续发布使用
  `IOT_HOME_ALLOW_DIRTY=1 python tools/deploy_server.py --identity ... --confirm`
  前仍需先备份服务器脏工作区。
- 下一步：MQTT ACL/匿名关闭与跨设备隔离安全复核；轻量运维
  （数据库定时备份与恢复演练、资源/磁盘告警）；最终固件 24 小时
  长测（等后续功能稳定后）；舵机物理验收仍在范围外；服务器购买/
  迁移继续暂缓。

## 2026-12-15 增补（优先于下文）

- 24 小时长测 run4 完成：**2026-12-14 11:23:56 → 2026-12-15
  11:23:57**，覆盖 **86349.0 / 86400 s（99.94%）**；证据目录
  `backups/long-test-20261214-24h-run4/`。
- 自动分析原始结论 FAIL 是启动基线复位被计入重启：日志仅第 3 行
  启动基线 `rst:0x15`、仅一次 `Gateway ready`，后续无复位。
  分析器新增 `--baseline-reset`（忽略前 50 行内首次启动复位），
  回归 **32 passed**，提交 `21dfefe`。
- 使用 `--baseline-reset` 重跑结论 **DEGRADED**：0 重启、0 节点
  黑障、双端重叠黑障 0、RF 260/260 OK、I2C/队列/items 失败 0；
  降级项为节点 `aps_fail +9` 和网关 MQTT 黑障 1 段 **356.0 s**
  （12-14 23:02:57–23:08:53）。
- 黑障根因是外部 Wi-Fi 断连（reason=200/36/201），网关未重启，
  节点 A 上报未中断，恢复后 outbox flush 6 条；不是固件复位或
  后端热修复导致。
- 规则 0006 在 22:01 受控启用时发现延时链竞态：延时 `off` 与
  雷达重复触发 `on` 同秒，22:03:56 第二条链成功关断；22:03:53
  已停用为 **v13 disabled**，节点 B 持续 `on_off=0`。
- 22:10 用户选择固件延时链 re-arm 锁存方案。已实现
  `wait_for_clear` 与 `rule_actions_have_delay()`：延时链执行成功后
  需条件先变为 false 才允许再次触发；非延时规则行为不变。
  主机 **1/1 PASS**，gcov 行 **90.45%**、分支执行 **99.07%**，
  `cppcheck` 与网关构建通过，镜像 `0x16a480`；提交 `42dec97`，
  未 push。
- 22:22 仅对 COM6 app-only 烧录并校验哈希通过；规则 0006 启用为
  v14 后因雷达无人未触发，22:27 已停用为 **v15 disabled**。
  临时规则 0090（`on_off==0 -> on/delay 10s/off`）验证通过：
  条件持续为真 102.3 秒仅执行一次，手动解除条件后能再次触发；
  临时规则已删除，节点 B 保持 `on_off=0`。实际雷达触发未重跑，
  `wait_for_clear` 为 RAM 状态，重启会重置锁存；规则 0006 暂不启用。
- 后端容器健康。原始报告保留为 `analysis.no-baseline.*`，
  修正报告为 `analysis.json` / `analysis.md`。
- 用户已确认接受本轮 **DEGRADED** 作为 24 小时长测验收结果（单次
  外部 Wi-Fi 黑障 356 s，略超 300 s 阈值但影响可接受），按通过收口。
- 22:10 起继续收口延时链安全：`42dec97` 增加 re-arm 锁存；
  `0e0aa1a` 将锁存持久化到 NVS `arm_<slot>`；`816c5f7` 与
  `38ab806` 修复 retained `rule/set` 重放误擦锁存（同
  `rule_id + version + enabled` 视为幂等，不再比较 JSON 字节）。
  主机 **1/1 PASS**，gcov 行 **91.05%**、分支执行 **99.14%**，
  `cppcheck` 与构建通过；镜像 `0x16a940` 已仅 COM6 app-only
  烧录并回读校验。
- 23:13 临时规则 `gw-001-rule-0093` 真机重启复测 **PASS**：首轮
  `on -> delay 10s -> off` 完整 confirmed；23:13:55 硬复位网关后
  条件持续为真，超过 70 秒无重触发；临时规则已删除。
- 23:20 规则 0006（**v16 enabled**）正式链路物理验证 **PASS**：
  雷达 `radar_presence=3` 触发 `rexec-d019561d-1a30`（`on + delay
  60s`，23:20:56 confirmed，节点 B `on_off=1`）；延时链
  `rexec-565f16a4-08a0` 执行 `off + alert`，23:21:56 confirmed，
  节点 B `on_off=0`。`off` 后雷达仍为 3，观察至 23:23:10 无新
  v16 执行，锁存防重复触发生效。证据
  `backups/rule-0006-v16-verify-20261215/`。
- 节点 A OLED 不亮经用户重新插拔串口线恢复，确认是接触/枚举
  问题；期间节点 A 遥测、雷达触发均正常。
- 节点侧最大 ON 时长兜底已完成：继电器默认 10 分钟、上限 24 小时，
  首次成功 ON 开始计时，重复 ON 不延长；自动 OFF 写失败由 tick
  重试并在成功后累计 `auto_off_count`。节点 B 已接入周期 tick，
  自动关断后同步 ON/OFF 上报缓存。
- 主机继电器 **1/1 PASS**、驱动总检 PASS、静态检查 PASS；继电器
  覆盖率行 **95.21%** / 分支 **85.00%**；节点 B 构建 PASS
  （`0x7f530`，分区余量 65%），已确认 COM7 MAC 后仅 app-only
  烧录并校验哈希，未擦 Flash/NVS/Zigbee。
- 真机最大 ON 验证 **PASS**：临时停用规则 0006 后手动 ON 于
  23:40:04 确认 `on_off=1`；23:50:04 节点 B 自行上报 `on_off=0`，
  正好 600 秒，且无后续外部 OFF 命令。规则 0006 已恢复为
  **v18 enabled**，节点 B 保持 `on_off=0`，无新增误触发。证据在
  `backups/nodeb-max-on-verify-20261215/`。
- 当前残余事项：正式 push/deploy 尚未执行，等用户醒后确认窗口；
  舵机物理验收移出本轮范围；最终固件 24 小时长测暂缓，等后续功能
  稳定后再跑。服务器购买/迁移按用户要求暂缓，云服务器规格仍待
  后续确认。

## 2026-12-14 增补（优先于下文）

- 当前 8 dBm、`formed2`、新短地址配置完成 8 小时长测：
  覆盖 28724.2/28800 s，0 黑障、0 重启、0 rejoin failure、
  I2C/队列/items 失败 0，RF 85/85 `ESP_OK`；仅 APS fail +3。
  分析器 DEGRADED，按计划“≥99% + 无复位/黑障”门槛计 PASS
  （带 APS 抖动备注）。证据
  `backups/long-test-20261214-8h/analysis.json`。
- 启动时发现规则 `gw-001-rule-0006` 每 30 秒触发继电器，
  已将规则禁用并关断节点 B 到 `on_off=0`；当前网关与 API
  均为 v10 `enabled=false`。
  已补“延时动作 + 自动 off”安全闭环；恢复 0006 前建议先完成
  NVS 持久化与 512 B 规则下发的实机复测。
- 2026-12-14 延时链安全收口（P0）：
  - 固件把 4 槽延时队列持久化到 NVS `dly_0..3`；网关重启后只对
    “全部为 `alert`/`off`”的安全链立即补执行，含 `on`/`fan` 等
    危险动作的链直接丢弃并清键，避免重启误动作。
  - 安全链执行失败时不再无条件清键：保留 NVS 并 30 秒后重试，
    直到命令被接受或规则被取消；避免 Zigbee 未就绪时丢掉安全
    `off`。
  - 新增 7 个主机用例：安全 `off` 恢复、危险动作不重放、NVS 满
    返回 `persist_failed`、损坏键清理、`alert`-only 恢复、非法恢复
    动作丢弃、`clear_all` 清键；另增恢复 `off` 失败后重试用例。
    规则引擎主机 **1/1 PASS**；gcov 行 **90.36%**（871 行）、
    分支执行 **99.04%**；`cppcheck` PASS。
  - 边界：NVS 持久化失败时，延时链前面的 `on` 已执行，仍可能留下
    继电器 ON；节点侧最大 ON 时长/看门狗仍是后续兜底项。
- 2026-12-14 延时关断物理验证已通过：临时规则 `delay 60000 -> off`，
  延时前 `on_off=1`，到期后 10:25:55 读到 `on_off=0` 并确认真实
  `off` 命令；临时规则 0086/0087 已删除，观察 65 s 无新增执行。
- 2026-12-14 延时中重启复测（P0）已通过：新 app-only 固件
  `0x16a380` 烧录 COM6（未擦 NVS/Zigbee）。临时规则 0089 调度
  `delay 300000 -> off` 后复位网关；重启日志先报
  `safe OFF will be applied`，首次执行因 Zigbee 未就绪失败并保留，
  30 秒后重试成功，节点 B 回到 `on_off=0`。临时规则已删除。
- 2026-12-14 512 B 规则上限（P0）：后端下发前用 `_strip_none()`
  递归裁剪 null 字段，再按裁剪后的 JSON 校验 512 B；“on + delay +
  off” 532 B 样本裁剪后 ≤512 B。新增回归用例。
- 2026-12-14 delay 契约补齐（P1）：后端 `delay_ms` 只接受
  1–86400000 的严格整数，非法值 422；前端规则页新增“延时”动作，
  按秒输入 1–86400，构造 `{type:"delay",delay_ms}`；编辑历史规则
  时兼容 `delay_ms`。前端 **19/19**、构建通过。
- 2026-12-14 执行器能力门禁（P1）：`fan`/`buzzer`/`servo`/`ws2812`
  规则动作要求目标设备 `capabilities.actuators.<name>.supported`
  为真（近 7 天遥测/已接受命令证据），否则 422；定向测试通过。
- 2026-12-14 rule_ack 状态映射修复：后端原先把
  `status=disabled` 误设为 `enabled=true`，导致规则 0006 反复
  回到启用。现按 `active/disabled/deleted/error/conflict/未知`
  分派，新增 5 个用例；远端以单文件热修复 + 仅重启
  `iot-backend` 上线，Mosquitto 未动。本地已提交 `0b0a974`，
  下次正式部署前必须纳入目标分支。
- 长测影响：后端重启约 5 秒，网关无 MQTT 断连/重启，双端
  串口日志连续；长测不重启，分析时排除
  `11:39:33–11:39:38` 后端窗口。
- 2026-12-14 11:47 远端规则契约热修复：上传
  `rule_dispatch.py`、`rules.py`、`capabilities.py`、
  `actuator_capabilities.py`，备份 `.bak.20261214-114732`；
  只重启 `iot-backend`，Mosquitto 保持运行。11:47:39 health
  healthy、MQTT connected；11:47:57 规则 0006 写入 **v11**
  `on -> delay 60000 -> off -> alert`，`enabled=false`。网关
  `op=upsert v11 stored`，后端回执 `status=disabled`，API
  仍 `enabled=false`；未出现 `rule action` / `CMD fwd`。
- 本地提交：`515413e` 后端契约、`4fc80a9` 前端延时、
  `39bdda3` 固件延时链持久化。远端仍是热修复文件，正式部署
  前必须让目标分支包含这些提交，避免被 reset 覆盖。
- 2026-12-14 回归：后端全量 **295 passed / 3 skipped / 74 subtests**；
  网关 `idf.py build` PASS，app `0x16a380`，分区余量 60%。
- 2026-12-14 11:23:56 启动 24 小时双串口长测（COM5 节点 A /
  COM6 网关），PID **43736**，计划 **2026-12-15 11:23:56** 结束；
  证据目录 `backups/long-test-20261214-24h-run4/`。启动时显式复位
  网关与节点 A，复位作为基线；本轮运行的是含 NVS 持久化与重启
  重试修复的新固件。结束自动分析进程 PID **49544**，届时生成
  `analysis.json` / `analysis.md`。

## 2026-12-13 增补（优先于下文）

- `commands.status` 线上枚举漂移已修复：MySQL 补齐
  `superseded` / `timeout`，`relay=0` 清理不再 HTTP 500；
  `tools/deploy_server.py::verify_schema()` 已增加只读枚举契约检查。
- 规则多动作下发问题已根治：同一规则连续下发 relay、fan 时，
  第一条 APS 请求可能未执行。网关已增加 node B 发送互斥和
  最小 500 ms 间隔，并只烧录 COM6 app。
- 后端 `app/services/rule_execution_ack.py` 已单文件修复并部署，
  补回完整设备 ID/短 ID 归一化；部署后健康检查正常，
  `mqtt_connected=true`。
- 真机规则 `gw-001-rule-0021` 全链路 **PASS**：
  `zb-941c temperature > 0` 触发 `zb-9f70 relay=1` + `fan mode=1`；
  执行终态 `partial`，relay 命令 `id=79` 已物理确认，
  fan 命令 `id=80` 仅接受；`on_off` 采样 `0,0,0,0,0,1`，
  复位后为 `0`。证据
  `backups/rule_pacing_e2e_v2_20261213-144629.json`。
- 回归测试已补齐：完整设备 ID + relay/fan 收敛为 `partial`；
  `rule_execution_ack.py` 覆盖率达到 **100% 行 / 100% 分支**；
  后端全量 **254 passed / 3 skipped / 53 subtests passed**。
- `superseded` 规则执行终态已补收敛：命令全部终态且无
  `pending/sent` 时收敛为 `failed/command_superseded`。失败测试先行，
  `command_timeout.py` 覆盖 **96% 行 / 96% 分支**，后端全量
  **256 passed / 3 skipped / 53 subtests passed**；已于 18:14 单文件
  部署并重启 backend，2 条 superseded 历史执行自动收敛。
- `command_ack.py` 防御分支已补齐，覆盖率达到
  **100% 行 / 100% 分支**；后端全量更新为
  **259 passed / 3 skipped / 53 subtests passed**。
- `command_timeout.py` 监控循环和终态判断分支已补齐，覆盖率达到
  **100% 行 / 100% 分支**；后端全量更新为
  **262 passed / 3 skipped / 53 subtests passed**。
- 18:15 历史回填已执行完成：4 条转
  `failed/physical_confirmation_timeout`，3 条转 `partial`；
  最终线上总量为 `confirmed=2`、`dispatched=2`、`failed=9`、
  `partial=4`。剩余 2 条 dispatched 均为仅 buzzer、规范内终态。
- 当前 M5 已签字收口，评分 **96/100**，P0/P1 清零。节点 A、B 和网关在线，
  继电器保持安全 OFF；未 push、未部署前端、未修改数据库结构。
- 遗留：剩余 2 条 `dispatched` 均为仅 buzzer 执行，按事件规范
  保持 `dispatched`，属规范内终态，不是待清理的悬空记录。
- 2026-12-13 前端规则页字段契约已修复：`Rules.vue` 改用设备
  `id`，指标改用 `lux`/`radar_presence`，并过滤网关和测试残留设备；
  动作设备进一步只显示 `capabilities.switch=true` 的节点。新增
  `web/tests/rule_contract.test.js`，`npm test` **3 passed**，
  `npm run build` 通过。
- 2026-12-13 后端开关能力门禁已补齐：`on/off/toggle/relay` 动作要求
  目标设备近 7 天上报过 `on_off`；传感器设备提交开关动作返回 422。
  后端全量 **264 passed / 3 skipped / 53 subtests passed**。
- 2026-12-13 规则动作 UI 已支持风扇：可选停止/正转/反转，构造
  `payload={mode:0|1|2}`；非法模式在纯逻辑层返回空动作。前端
  `npm test` **4 passed**，`npm run build` 通过。
- 2026-12-13 规则动作 UI 已支持蜂鸣器：可选静音/响，构造
  `payload={value:0|1}`；非法值在纯逻辑层返回空动作。前端测试
  仍为 **4 passed**，构建通过。
- 2026-12-13 规则动作 UI 已支持 WS2812 颜色：颜色选择器提交
  `payload.rgb`，编辑时兼容 `rgb` 和 `r/g/b`。前端测试
  **5 passed**，构建通过。

## 2026-12-12 增补（优先于下文）

- ACL Phase B 配网保存已成功：15:47:28 网关曾以 `iot_gateway`
  连上 Mosquitto；保存重启后于 15:49:29 再次稳定上线，
  节点 A/B 均恢复 online。
- 配网页修复已完成并通过主机测试：1024 B 分块发送、
  Captive Portal、SoftAP HT20、CN 1–13 信道、
  测试/提交断线后的状态恢复轮询。
- 默认镜像已重建为 `0x1686B0` 并只烧 COM6 app；
  NVS/Zigbee/分区表未动，启动确认读取 A/B bundle 且未进入配网。
- 17:47 `CU_0D84` 恢复后网关自动以 `iot_gateway` 重连；
  17:51 已关闭 legacy `iot_user`，Mosquitto 只保留
  `iot_backend`、`iot_gateway`，匿名与旧账号均被拒绝；
  节点 A/B 和后台业务正常。Phase B 完成。
- `reprovision` 已修复并实机验证：ACK success 后 1.5 s 重启、
  清 bundle 进入 SoftAP；19:34 已恢复默认镜像并重新 online。
- 配网页已增加 4 s 请求超时和连续失败重连提示，避免电脑掉出
  `IoT-Home-90DD` 后长期停在“正在等待设备返回测试结果”。
- 详细证据见 `docs/HANDOFF_2026-12-12.md`。

## 2026-11-30 增补（优先于下文）

- 规则继电器物理确认闭环已完成：`relay` 纳入云端开关命令，
  规则动作先 `sent`，节点 B `on_off` 回报后
  `RuleExecution=confirmed`、关联命令 `acknowledged`。
- 真机证据：`gw-001-rule-0014` → `rexec-48806094-2464`，
  动作 `zb-9f70 relay {"value":1}`，07:42:58 confirmed；
  命令 `id=32` 带 `payload` 和 `confirmed_at`；继电器已复位 OFF。
- 后端全量 **235 passed / 3 skipped / 53 subtests**；
  `command_ack` 行 95.4%/分支 90.6%，其余两个规则模块 100%/100%。
- 下一步不再扩确认范围：风扇/WS2812/蜂鸣器无物理回读，
  只能记 `dispatched/partial/failed`。
- 分账号 ACL 脚本已补齐全部运行时主题
  （`cmd_ack/alert/discovery/rule/ack/rule_event/rule/set/+`），
  新增 4 项 shell 合同测试；实际切换待维护窗口。
- 规则执行超时收敛已补齐：命令全部 failed 时，
  悬空的 `RuleExecution` 收敛为 `failed`
  （`physical_confirmation_timeout`），未完成/已确认执行不降级。
  后端全量 **241 passed / 3 skipped / 53 subtests**。
- `run_driver_checks.ps1` 全量通过；三端镜像
  网关 `0x1686B0`、节点 A `0xEE140`、节点 B `0x7EF10`。
- 分账号 ACL 已完成 Phase A：`iot_backend`/`iot_gateway`/`iot_user`
  三账号并存，后端切 `iot_backend`，匿名被拒，
  `PHASE_A_PASS=20261130-092419`。
- 根因记录：网关 MQTT 凭据实际来自 NVS，不是编译期
  `mqtt_secrets.h`；临时 override 已撤回，干净镜像 `0x1686B0`
  已烧录 COM6（仅 app），网关以 `iot_user` 重连、三端 online。
- Phase B 待维护窗口：把网关 NVS 凭据迁到 `iot_gateway`，
  再设 `MQTT_ENABLE_LEGACY_ACCOUNT=false` 并移除 `iot_user`。

## 2026-11-29 状态与 2026-12-13 M5 签字收口（优先于下文 2026-11-14 计划）

**M5 底层驱动成熟度已完成签字收口**：复评 **96/100**，P0/P1 清零，
达到计划 90 分门槛；2026-12-13 完成签字，可进入规则联动。
舵机已按用户决定移出本轮范围。

- M5 复评分 **96/100**（2026-11-29），P0/P1 已清零；评分依据见
  `docs/DRIVER_API_FREEZE_2026-11-22.md`。
- 2026-12-13 M5 签字依据：证据汇总
  `backups/m5-evidence-summary-20261128-120938/summary.json` 为
  `ready_for_signoff=true`、阻断 0 项；8 h 复测 PASS
  （`backups/long-test-20261129-8h/`）。
- 24 h 长测已完成，结论 DEGRADED；采样 99.80%、APS 99.55%、
  无重启/黑障，用户已接受作为 24 h 验收证据。
- 8 h 复测已完成（2026-11-29 00:24–08:24），结论 **PASS**：
  覆盖 28775/28800 s，0 次 `task_wdt`/`rst`/panic、0 重启、
  双端黑障 0 段；APS 99.20%，18 次 `parent unavailable` 全部
  10–20 ms 内自愈。分析器因 `aps_fail +17` 判 DEGRADED，
  按计划“≥99% + 无复位”门槛计入通过
  （`backups/long-test-20261129-8h/`）。
- 节点 A 继电器已于 2026-11-24 物理移除，IO4 空置，当前只有传感器；
  固件暂留初始化代码，后续单独评审是否删除。节点 B 继电器仍使用
  `iot_actuator_relay`，新增 `node_relay_config` 主机测试；节点主机 8/8。
- 生产传感器覆盖率统一门禁已补齐：`run_sensor_coverage.ps1` 覆盖
  `iot_sensor_core` 和六个生产传感器模块，全部达到行 ≥90%、分支 ≥85%。
- LD2410C 恢复失败健康状态已修复：恢复失败会写入错误分类、连续失败
  和总线/超时计数；新增 UART/GPIO 双失败与超时分类主机测试。
- 生产传感器 cppcheck 统一门禁已接入 `run_driver_checks.ps1`，覆盖
  `iot_sensor_core` 与六个传感器驱动；缺失工具或静态告警会直接失败。
- 执行器覆盖率与 cppcheck 全过；动作矩阵和故障注入现状见
  `docs/M5_ACTUATOR_ACTION_MATRIX_AND_FAULT_INJECTION_2026-11-24.md`。
- 已完成验收：
  1. 冷启动 5/5 PASS（`backups/m5-cold-start-20261124-230323/`）；
  2. I2C 总线级断线 2/2（`backups/m5-bus-replug-20261126-225846/`）；
  3. LD2410C UART 断线/重插 2/2
     （`backups/m5-replug-radar-20261128-113423/`）；
  4. 证据汇总阻断 0 项
     （`backups/m5-evidence-summary-20261128-120938/`）；
  5. Zigbee RF 父节点丢失专项 PASS(E4)：节点 A 保持供电，网关断电
     约 171 s，节点无复位，恢复后重新入网并继续上报
     （`backups/m5-zigbee-parent-loss-20261128-130100/`）。
- 签字后的残余风险（不阻断进入规则联动）：
  1. MPU6500 温度真机对比；
  2. 风扇转速/WS2812 亮度定量记录；
  3. MG90S 舵机按用户 2026-11-28 决定移出本轮范围。
- 蜂鸣器和 WS2812 E3 已完成：2026-11-28 用户确认蜂鸣器响约 2 s
  后关闭、WS2812 红→绿→蓝→熄灭。**蜂鸣器 VCC 必须接 3.3V**，
  接 5V 时 3.3V 高电平无法关断、会持续响。
- 继电器 50 次真实触点已完成：2026-11-28 节点 B 恢复 `node_control`
  后执行 `m3_acceptance.py relay --node zb-9f70 --cycles 50`，
  100/100 ACK success、0 failed、41.8 s
  （`backups/m3-relay-20261128-135038/`）。
- 继电器 50 次工具（`m3_acceptance.py relay --cycles 50`，
  selftest 12 项通过）已实跑通过；节点 B 已恢复 `node_control`
  并以 `0x9f70` 入网。
- 验收工具已准备：`tools/m5_acceptance_serial.py`，用法见
  `docs/M5_HARDWARE_ACCEPTANCE_RUNBOOK_2026-11-24.md`。
- 证据汇总器已补齐：`tools/m5_evidence_summary.py` 校验门禁日志、
  5 次冷启动和六个传感器各 2 次重插；缺项、轮数不足、失败轮次或
  panic 记录直接返回非 0，并输出 JSON/Markdown。`selftest` 44 项通过，
  无硬件即可回归。2026-11-28 修复：冷启动优先选 5 轮全 PASS；
  识别 `m5-bus-replug-*` 总线级证据覆盖 aht21/bh1750/bmp280/ens160/
  mpu（不覆盖雷达）；`selftest` 增至 **60 项**。实跑汇总
  `backups/m5-evidence-summary-20261128-120938/` 阻断 0 项。
- 继电器启动安全已加固（P0-04）：`iot_relay_init()` 在
  `gpio_config()` 使能输出前预置 OFF 电平，预置失败则不使能输出，
  消除低有效继电器上电瞬间吸合的窗口；新增 3 个主机测试，
  继电器覆盖率 96.67% 行 / 86.36% 分支。
- 蜂鸣器启动安全已加固（P0-05）：节点 B 蜂鸣器为 `active_low=true`，
  原先每次上电会短鸣；`iot_buzzer_init()` 现在同样在使能输出前
  预置静音电平，新增 3 个主机测试，覆盖率 95.87% 行 / 89.71% 分支。
- 蜂鸣器关闭重试已加固（P0-06）：关闭写入失败后 `tick()` 不再永久
  放弃，而是持续重试到静音；最长鸣响计时不再被失败的重复 ON 清掉。
  `auto_off_count` 只在超时关闭真正成功后累加。
- 评分与缺陷清单：`docs/DRIVER_API_FREEZE_2026-11-22.md`；
- 引脚、供电与已知限制：`docs/NODE_DRIVER_HARDWARE_LIMITS_2026-11-22.md`。

## 0. 2026-11-14 历史计划（参考）

### 0.1 当前里程碑

当前主线是“网关配网、正常联网和外网云端控制闭环”。硬件事实状态：

- 网关已从 `qyn` 切换到 `CU_0D84`，当前正常使用 A/B bundle；
- 两次正常启动均取得 `192.168.10.112`，打印 `Gateway ready!` 并连接 MQTT；
- SoftAP 配网、H4 Wi-Fi/DHCP/MQTT 三步测试、H5 commit、H6/H7 提交后检查
  均已完成真实硬件验收；
- 提交后配网 AP 消失，114 个日志文件脱敏扫描通过；
- `CU_0D84` 下云端 `on/off` ACK 和 telemetry 均 PASS，COM6 同时确认
  命令转发与 `cluster=0x0006` 状态回报；
- 08:08 公网后端 `/api/health=healthy`，设备列表包含在线的
  `gw-001-zb-c49d` 和 `gw-001-gw-001`；08:12 起 API 反代持续返回 502。
- 4 小时双串口稳定性采集已启动，COM6 网关和 COM7 节点 B 均在正常输出。

结论：**配网与正常联网里程碑已功能完成；当前同时进入稳定性观察和工业联动
契约加固阶段。**

### 0.2 当前剩余问题

按优先级排列：

1. **P0：`CU_0D84` 4 小时稳定性采集进行中**
   - 双串口采集 PID `28512`，08:14 启动，目标时长 14400 秒；
   - COM6/COM7 已恢复输出，尚需结束后分析 Wi-Fi/MQTT/Zigbee/资源异常。
2. **P0：公网 API 当前 502，backend 不可用**
   - 22/8000/3000 端口均可达，但 8000 的 `/`、`/docs`、`/api/health`、
     `/api/devices` 全部 502；
   - 网关 MQTT telemetry 正常，问题定位在反代后的 backend；
   - 当前无可用 SSH 凭据，需临时维护窗口检查/重启 backend 容器。
3. **P1：严格 `CompleteFlow` 在换信道后的第二次测试仍不稳定**
   - `TEST_EXPIRED` 根因尚未确认；
   - 单次 `Commit` 入口已通过硬件验证，可作为当前可靠路径；
   - 后续应决定修复根因，还是将单次提交正式定义为产品配网流程。
4. **P0：公网 MQTT 安全尚未收口**
   - 关闭匿名、账号迁移、ACL、跨设备隔离和回退验证尚未部署；
   - TLS/WSS、证书和 VPN 仍需用户在场维护窗口。
5. **P0：网关主动下行 APS 资源问题未根治**
   - 历史 4 小时观察为 DEGRADED，出现 `ESP_ERR_NO_MEM`；
   - 需要硬件长测定位 ZBOSS APS 资源、rejoin 和周期 QUERY 的关系。
6. **P1：应用分区余量紧张**
   - 新功能必须先构建评估，不能继续无预算叠加。
7. **P1：计划、Aegis 勾选和仓库工作区仍有漂移**
   - 本轮已更新当前计划；Aegis 旧计划仍保留历史勾选状态；
   - 大量未跟踪测试日志和备份需要后续分类归档，不做批量清理。

### 0.2.1 08:26 工业化联动审计结论

完整审计见 `docs/INDUSTRIALIZATION_GAP_AUDIT_2026-11-14.md`。当前已验证的是
“数据上报/展示”和“手动 on/off”，不能把现有规则页视为可靠闭环。必须先修复：

- 设备/点位能力模型：自动注册不能继续把所有节点写成 `sensor`；
  discovery capabilities 必须持久化，并表达 endpoint、读写权限和值域。
- 规则契约：前端完整设备 ID 与网关 `zb-xxxx` 解析不一致；`d.deviceId`、
  `illuminance`、`radar` 也要改为真实字段 `id`、`lux`、`radar_presence`。
- 命令审计：Command 增加 `request_id/source/rule_id/error/confirmed_at`；
  `cmd_ack` 只表示 accepted，物理状态回报才能 confirmed。
- 规则执行：新增 RuleExecution，串起触发快照、动作、命令、物理状态和错误。
- 执行器反馈：节点 B 除继电器外，buzzer/fan/servo/ws2812 也必须回报真实状态。
- 数据源收口：Spring Boot 的 SceneRule、AlertLog 不能与云 FastAPI 的
  Rule、Alert 各自成为“看似可用”的第二套真相。

### 0.3 下一阶段顺序

#### 阶段 0：`CU_0D84` 稳定性与外网回归（立即）

1. 等待 4 小时双串口采集结束并运行 `analyze_long_test.py`；
2. 先恢复 backend 502，再继续 `/api/health`、`/api/devices` 和设备在线验证；
3. 串口采集结束后单独运行云端 `on/off`，核对 ACK、telemetry 和 COM6 转发；
4. 记录 Wi-Fi 重连、MQTT 重连、Zigbee rejoin 和 API 慢请求。

#### 阶段 1：配网流程收口

1. 复核 `TEST_EXPIRED` 与换信道二次流程；
2. 保留已验证的单次提交入口；
3. 更新 Aegis 计划和硬件验收手册，明确正式用户流程。

#### 阶段 2：RF/APS 可靠性

1. 只烧录 COM6 应用区进行定向硬件短测；
2. 观察 `ESP_ERR_NO_MEM` 前后 ZBOSS signal、APS repair、rejoin 和 QUERY；
3. 通过后再安排 4-8 小时长测，不以重启策略掩盖资源问题。

#### 阶段 2.5：工业联动纵向切片（新增，紧接稳定性收口）

1. [部分完成] 规则设备 ID 归一化、前端设备字段/指标名、动作设备
   能力过滤、后端开关能力门禁、风扇/蜂鸣器/WS2812 动作 UI 已完成
   （2026-12-13）；显式执行器能力模型已加入
   `capabilities.actuators`（继电器物理确认，其余为命令接受确认；
   舵机 500–2500 us、安全 1500 us），舵机实机配置仍待后续；
2. 用一条真实规则验收：节点 A 雷达/温度 -> 网关本地规则 -> 节点 B
   继电器/风扇 -> 节点 B 物理状态 -> 云端 RuleExecution/Command；
3. 在串口、MQTT、API 和页面四处核对同一 `request_id/event_id`；
4. 禁止用“命令已下发”替代“执行器已确认”；
5. 通过后才进入设备点位模型和多执行器 UI 扩展。

#### 阶段 3：MQTT 安全部署

1. 关闭匿名并部署 ACL；
2. 验证后端、网关、拒绝匿名和跨设备隔离；
3. 保留回退窗口，再移除旧账号；
4. TLS/WSS、证书和 VPN 最后推进。

#### 阶段 4：电池节点与低功耗

1. 使用独立实验板验证电池节点入网和周期上报；
2. 实测 sleep/poll/report 电流与漏电来源；
3. 再决定负载开关、poll 周期和 deep sleep 策略。

#### 阶段 5：产品化扩展

Web 认证与权限、多节点能力模型、ATPC 实测、OTA、PCB 和外壳。

### 0.4 阶段 0 验收标准

- 2-4 小时无业务黑障、异常重启或凭据泄露；
- 周期 telemetry 持续，云端开关 ACK 与状态回报一致；
- Wi-Fi/MQTT/Zigbee 偶发重连后能自动恢复；
- 后端健康接口稳定，设备在线时间持续刷新；
- 至少一条真实规则完成“触发 -> 动作 -> 物理状态 -> 云端审计”闭环；
- 所有结果写入当日交接并显式提交。

## 1. 历史进度（截至 2026-09-26）

系统是三层架构：Zigbee 节点 → ESP32-C6 网关 → Wi‑Fi/MQTT → FastAPI/MySQL/Grafana。

> 10:08 状态：4 小时双端长测运行中；S2 配网命令队列、owner gate、event adapter 和 phase/timeout 已完成离线验证。因电脑热点未广播，用户 QUERY/SET 序列等待网络恢复后继续。
>
> 15:08 状态：4 小时长测严格 FAIL（最后 5 次 RF 下发均为 ESP_ERR_NO_MEM）；但实验 ON 本地 RF 控制台 QUERY/SET 0/SET -10/AUTO 硬件序列 PASS，正常拔节点后网关不重启 PASS。节点接回后的 secure rejoin 尚待确认。
>
> 15:46 状态：节点已自动 secure rejoin 到 0x82cb，三项遥测恢复并持续 8 轮，CQ-4e 完成；后续重点回到长测中的 RF ESP_ERR_NO_MEM 对照分析。

### 1.1 已经验证的主链路

1. **Zigbee 链路**
   - 网关为 coordinator，节点为 end device；
   - channel `26`，PANID `0xd989`；
   - 当前节点短地址 `0x82cb`；
   - 节点复位后 authenticated secure rejoin 已验证。

2. **传感器与远程开关**
   - 现网单节点集成 AHT20、BH1750、继电器和本地按键；
   - on/off/toggle 远程控制已打通；
   - on_off 状态可随遥测/状态回报。

3. **RF 功率策略**
   - 00:36 旧短序列中 AUTO 当次确认超时，fresh QUERY 确认真实状态为 `auto/-10 dBm`；
   - 03:33 已只烧录 RF 发送失败后退避网关，03:36 新短序列 QUERY → SET 0 → SET -10 → AUTO 全部匹配确认；
   - 06:38 已只烧录 generation guard 网关应用区；06:40 短序列 QUERY → SET 0 → SET -10 → AUTO 全部匹配确认，fresh QUERY 同样为 `auto/-10 dBm`；
   - 07:25 干净 4 小时长测已完成，结论 DEGRADED：业务连续，但 RF 37 次中 4 次 `ESP_ERR_NO_MEM`；
   - 后续 4–8 小时长测应在 CQ-2/CQ-3 硬件短测后再安排；
   - 后端 RF policy REST API 和 Grafana 功率/模式面板已完成，但公网后端仍未部署这部分 API；
   - 01:17 CQ-4d 已接入后台 timeout/send failure；硬件短测仍待 CQ-4e。
   - 15:08 CQ-4e：本地 RF 控制台 QUERY → SET 0 → SET -10 → AUTO 硬件序列全部匹配确认；正常拔掉节点后网关连续约 189 秒不重启。10:06 长测严格 FAIL：37 次 RF 下发中 5 次 `ESP_ERR_NO_MEM`，接回节点 secure rejoin 待确认。
   - 15:46 节点接回后在网关 uptime 40901 ms 自动 secure rejoin 到 `0x82cb`，三项遥测恢复并持续 8 轮；CQ-4e 插拔恢复验证完成。

4. **事务一致性**
   - 网关命令响应与节点主动 REPORT 序号边界已分离；
   - confirmed 必须匹配 request_id、模式、功率和 deadline；
   - 链路陈旧只终止本次请求，不清除 durable desired mode/manual power。

5. **网关健康与并发**
   - 非 Zigbee callback 中的 APS/ZCL 请求已通过 ZBOSS lock 串行化；
   - 健康重启只在“长期无有效子节点帧 + 持续 MAC no-buffer 风暴 + 事件数量/持续时间达标”时触发；
   - 2026-09-25 已再次实测：正常拔掉节点不会导致网关重启。

### 1.2 夜间新增的离线能力

1. **双日志长测分析器**
   - `tools/analyze_long_test.py` 可同时读取节点/网关日志，输出 `PASS / DEGRADED / FAIL / INCOMPLETE`；
   - 可识别网关 RF 下发明确失败、结果未知及连续失败；
   - 定向测试：`21 passed`，独立代码复审 **Approve**。

2. **NVS A/B 完整配置接口**
   - 新增 `cfg_a`、`cfg_b`、`cfg_commit` 三个 NVS blob；
   - 保存时先写非活动数据槽并提交，再切换 durable marker；
   - 带 schema、长度和 CRC32 校验；
   - 当前 `main.c` 尚未调用，运行时行为不变。

3. **电池传感器阶段 3**
   - 独立 `firmware/node_battery_sensor` 工程已支持 60 秒采集 AHT20/BH1750 和标准 ZCL 上报；
   - Zigbee 入网后按需初始化 I2C，采样和 APS 请求提交后释放 I2C；
   - 已离线构建和复审，未烧录。

4. **SoftAP 配网资产**
   - 静态页面：`docs/provisioning/softap-prototype.html`；
   - 接口契约：`docs/SOFTAP_PROVISIONING_API_CONTRACT.md`；
   - 页面 gzip 后约 5.7 KB；网关应用分区剩余约 67 KB，只能按最小 HTTP/SoftAP 分阶段接入；
   - 02:05 已新增 RAM-only 配网会话内核：单测试、5 分钟过期、输入校验、快照与限流；
   - 02:40 已新增离线 HTTP 适配器：四个接口路由、JSON 映射、状态码、全请求限流、敏感 scratch 清理；当前仍未启动 SoftAP/HTTP。
   - 03:23 会话内核已新增 QUEUED 状态和 queue/start 接口，TTL 从入队开始；真实 provisioning task、APSTA 和 Wi‑Fi 连接尚未接入。
   - 09:44 已新增静态深度 2 的 iot_provisioning_command 命令队列，覆盖 START/CANCEL/WIFI_EVENT/TIMER_TICK、stale generation 和槽位清理；真实 provisioning task 尚未接入。

5. **RF policy Flash 去重**
   - 相同 `mode/mpwr` 已存在时跳过 `nvs_set/nvs_commit`；
   - 缺键、读取错误或值变化时保守写入；
   - 离线构建与复审通过，**尚未烧录**。

6. **RF 远程/周期事务 generation guard**
   - 周期节流检查、占用和策略版本快照在同一把 RF 状态锁内完成；
   - 用户 QUERY/SET/AUTO 会更新 policy generation；
   - 周期快照若在预留 Zigbee 序号前被用户命令 overtaken，会跳过旧发送，不再占用第二个有效序号；
   - 网关 bin `0x15f540`，SHA256 `D748CE3C635F9E2A7AFCD05BB9FCF4047AE3DCC6A200FCD2059C037D1320DFBB`，复审 **Approve**；06:38 已只烧录网关应用区，短序列 **PASS**。

7. **RF 单队列 CQ-2a（实验路径，默认 OFF）**
   - 用户 QUERY / MANUAL SET / AUTO SET 在实验 ON 时通过有界队列提交；
   - `rf-dispatch` 单一消费者检查来源和 TTL 后复用现有成熟发送函数；
   - 周期 QUERY、reconcile、自动功率 SET 尚未入队，完整发送所有权收敛仍需 CQ-2b/CQ-3；
   - 已提供 submit/dequeue、栈高水位日志、短测判读脚本和硬件短测手册；
   - 实验 ON bin `0x1604e0`（4% 分区余量），默认 OFF bin `0x15f540`（5% 分区余量）；
   - 独立复审最终 **Approve**；跨 tick deadline Low 已修复，High/Medium/Low 均为 0。

8. **节点诊断 NVS 低磨损保存**
   - `rfctl/txp2` 已保存相同值时跳过 Flash 写入；
   - 保存与功率变更共用互斥锁，当前功率只快照一次；
   - NVS 失败保留 dirty，安静 60 秒超时后低频补试；
   - 节点 bin `0xdb190`，SHA256 `7349CF157F59B336B0D14D7F44624B1903179B9923F688A455BB6610D22C853C`，复审 **Approve**，尚未烧录。

9. **On/Off 陈旧目标保护**
   - RF QUERY/SET/AUTO 只校验 active child；
   - on/off/toggle 额外要求 180 秒内有 join/announce 或有效 ZCL report；
   - 不写 NVS、不改 active 状态；离线构建通过，**尚未烧录**；
   - MQTT negative ACK 和能力校验仍待前后端联动设计。

10. **RF 私有命令队列 CQ-1（默认关闭）**
   - 新增 `rf_command_queue.c/.h` 与主机测试，封装 FIFO、意图合并、generation/backoff/waiting/deadline 判断；
   - FreeRTOS 生命周期使用 Queue Set、私有 stop/done 信号、消费者自删除和静态 state mutex，已关闭 start/stop/submit 竞态；
   - 新增独立目标测试工程 `firmware/gateway/tests/target_lifecycle/`，离线构建 PASS；真实硬件运行留待后续硬件窗口；
   - 默认 `RF_COMMAND_QUEUE_ENABLED=OFF`，`main.c` 未调用，设备运行路径不变；
   - 普通模式与 `-DNDEBUG` 主机测试均 PASS；网关临时 ON 构建通过后已恢复 OFF，复审 **Approve**。
11. **凭据输入校验阶段 1a（未接入运行路径）**
    - 新增主机可测试的长度、NUL、ASCII C0/DEL 控制字符和 MQTT UTF-8 校验；
    - 通用文本 API 使用显式容量，避免未终止输入造成越界读取；
    - Wi‑Fi SSID/密码按 octet string 处理，MQTT 字段拒绝非法 UTF-8、surrogate 和 Unicode C1 控制字符；
    - 普通模式与 -DNDEBUG 主机测试均 PASS；独立复审 **Approve**；
    - 当前不接入 main.c、不改变 NVS 格式，后续 SoftAP 请求解析层应先复用该校验。

12. **MQTT Broker URI 格式校验阶段 1b（未接入运行路径）**
    - 新增 `mqtt/mqtts/ws/wss`、IPv4/DNS host、端口、WebSocket 路径的离线格式校验；
    - 拒绝 URI userinfo、fragment、非法端口、非法 percent-encoding 和不支持的 IPv6 literal；
    - `mqtts/wss` 仅作语法预留，不自动配置 TLS/WSS/VPN；
    - 普通与 `-DNDEBUG` 主机测试 PASS；网关默认 OFF 构建 PASS，bin 仍 `0x15f540`；
    - 独立复审 **Approve**，最终 High/Medium/Low 均为 0。

13. **Flash 写入节流策略阶段 B1（未接入运行路径）**
    - 新增批量条数、数据年龄、最小写入间隔、小时/每日预算的纯 C 策略；
    - 强制模式只能跳过批量/年龄/间隔，不能突破写入预算；
    - 支持 32 位毫秒计数回绕；普通与 `-DNDEBUG` 主机测试 PASS；
    - 未写 Flash、未改分区表、未改变 RAM outbox；独立复审 **Approve**。

14. **电池低功耗路线与唤醒调度（未接入运行路径）**
    - 新增电池低功耗路线，先实测电流、对齐 sample/poll、门控外设，再评估 deep sleep；
    - 新增纯 C 唤醒策略，输出入网、poll、采样、合并唤醒和本地事件；
    - 普通与 `-DNDEBUG` 主机测试 PASS，覆盖过期 deadline、tick 回绕和本地事件合并；不改变现网节点/前后端 API；
    - 独立复审最终 **Approve**，High/Medium/Low 均为 0。

15. **CQ-2b 纯发送计划（实验 ON，尚未接入）**
    - 新增消费者发送计划：QUERY waiting/接管、MANUAL 未知先查、AUTO 使用当前功率；
    - MANUAL/AUTO 可清理旧 waiting；计划模块不调用 FreeRTOS、ZBOSS 或 NVS；
    - 主机普通/`-DNDEBUG` 测试 PASS；实验 ON、默认 OFF、target_lifecycle 构建 PASS；
    - 独立复审 **Approve**，High/Medium/Low 均为 0。

8. **CQ-3/CQ-4b 后台 RF 策略与队列集成（实验路径，默认 OFF）**
   - 已完成后台准入、QUERY、SET、组合执行计划、网关运行态 adapter 和完成/超时/失败状态策略；
   - CQ 全量普通与 `-DNDEBUG` 主机测试 10/10 PASS，独立复审 Approve；
   - 新增 `docs/RF_CQ_4_INTEGRATION_CONTRACT.md`，明确锁顺序、命令身份、MQTT 节流、资源预算和硬件短测边界；
   - CQ-4b 已在实验 ON 下接入 `main.c`：后台 QUERY/SET 提交同一 RF 队列，提交失败可回滚 ownership；默认 OFF 现网路径不变。

## 2. 历史风险与分析（截至 2026-09-26；以第 0 节为准）
### P0（历史证据）：烧录前 2 小时节点出现网关下行持续失败

01:01 已启动双串口被动长测。02:02 的 1 小时节点为 `DEGRADED`；03:02 的 2 小时快照已变为 `FAIL`：

- 节点/网关无重启；
- 无 assert/panic；
- 无观察缺口；
- 无 MAC no-buffer；
- 节点遥测持续到达，2 小时内 MQTT 遥测发布 606 次；
- 节点累计新增 7 次 APS 失败；
- 网关 RF QUERY 下发在 uptime 9412 秒后连续 47 次返回 `ESP_ERR_NO_MEM`。

这说明“节点 → 网关 → MQTT”的上行仍可用，但“网关 → 节点”的主动 APS 下发在该时段持续不可用。该 FAIL 是烧录 backoff 版本前的历史证据；后续短测与 07:25 的干净 4 小时观察均未再出现连续 47 次失败，但 4 小时结论仍为 DEGRADED，不能判定 APS 资源问题已根治。

### P0：网关主动下行 APS 资源异常

`ESP_ERR_NO_MEM` 是 `esp_zb_aps_data_request()` 返回的本地资源/缓冲错误，不是节点返回的错误，也不是已观测到的 `ZB_ESP_MAC: No buffer` 日志。可能与 ZBOSS 1.6.0 长时间重复加密 APS 事务后的内部缓冲释放、父/子链路状态或内部资源碎片有关。当前不做猜测性升级、重启策略或协议栈版本替换；这些需要用户在场的硬件维护窗口验证。

### P0：公网 MQTT 匿名/弱权限风险

公网 MQTT 曾观察到匿名连接。ACL 配置虽已写好，但未部署前风险仍在。部署必须选择用户明确允许的维护窗口，避免影响游戏或当前网络。

### P1：应用分区余量紧张

默认 OFF 网关应用分区仅剩约 5%（约 `0x10ac0` 字节）；实验 ON 队列固件约剩 4%（`0xdeb0` 字节）。SoftAP/HTTP、页面和校验逻辑继续叠加前必须先构建验收，不能直接加入完整 HTTP 配网功能。

### P1：NVS A/B 接口尚未硬件验证

A/B bundle 与启动路径已离线编译，但尚未验证真实硬件上的 save → restart → load、写入失败、异常 marker、掉电恢复和 legacy 回退。当前不得直接烧录或加入 SoftAP/HTTP。

### P1：RF 后台命令等待 CQ-4e 硬件短测

当前 generation guard 已在 COM6 运行，06:40 短序列未见重复帧或旧事务重放；正常物理拔节点也已通过。CQ-4b 已让实验 ON 的周期后台 QUERY/SET 进入同一队列，CQ-4c 已完成匹配 REPORT 的 confirmed/report_received、pending 清理和节点自发上报确认，CQ-4d 已完成 timeout/send failure、SET pending 保持和负向 MQTT 5 分钟节流。

下一步只剩 CQ-4e：等待硬件窗口，只烧 COM6 应用区短测。每个阶段均需主机测试、静态检查、离线构建和独立复审。

### P1：仓库工作区较乱

当前仍有大量未跟踪串口日志、临时脚本、固件备份和实验工程。它们包含实测证据，后续应先分类再归档或删除，不做批量清理。

## 3. 历史阶段建议（截至 2026-09-26；以第 0 节为准）

### 阶段 A：4 小时长测已结束，结论 DEGRADED

1. COM6 已运行 generation guard；06:40 短序列和 fresh QUERY 结论 **PASS**；
2. 正常物理拔节点已复测：网关不重启，仅出现预期断链提示；
3. 07:25:08 启动的干净 4 小时双串口观察覆盖 14,400.3 秒；
4. 最终结论 **DEGRADED**：无重启、panic、观察缺口或业务黑障，但网关 RF 37 次中 4 次返回 `ESP_ERR_NO_MEM`；
5. 单队列主要解决发送所有权和并发重复提交，不承诺必然修复 ZBOSS 内部 APS 资源问题；
6. 后续硬件窗口重点观察失败前后 ZBOSS signal、APS repair、rejoin 与周期 QUERY 的关系；
7. 节点 NVS 低磨损固件暂不烧录，等待明确维护窗口。

### 阶段 A2：CQ-4d 已提交，硬件窗口等待 CQ-4e

1. CQ-4b 已在实验 ON 下让后台 QUERY/SET 复用同一 RF 队列；
2. CQ-4c 已接入后台 REPORT 的 CQ-3f 完成策略，不冒用用户 request_id；
3. CQ-4d 已处理 timeout/send failure、SET pending 保持和负向 MQTT 5 分钟节流；
4. 默认 OFF 现网路径不变；默认 bin `0x15f540`，实验 ON bin `0x162150`；
5. CQ-4e 已只烧录 COM6 网关应用区，节点已 secure rejoin，后台 QUERY seq=1/2 成功；
6. 用户 QUERY → SET 0 → SET -10 → AUTO 等待电脑热点恢复后继续；
7. 完整短测手册仍见 `docs/RF_CQ_SHORT_TEST_RUNBOOK.md` 和 `docs/RF_CQ_4_INTEGRATION_CONTRACT.md`；
8. 硬件窗口只烧录 COM6 应用区；不与 SoftAP、NVS A/B 运行时接入、TLS/VPN 或前后端改动混做。

### 阶段 A3：CQ-5/S1 已完成，真实接入仍需等待

1. S0 新增独立组件 `firmware/common/iot_provisioning_session`，只保存在 RAM，负责单测试上下文、字段校验、5 分钟过期、通过后快照和请求限流；
2. S1 新增独立组件 `firmware/common/iot_provisioning_http`，支持 `/status`、`/test`、`/commit`、`/cancel` 的路由、JSON 映射和状态响应；
3. 所有 POST /test 均在协议解析前限流，畸形 JSON、415、413、空 body 和字段错误都不能绕过；
4. Content-Type 接受 `application/json` 和 `application/json; charset=utf-8`；通用错误 body 使用 `state=error`，字段校验使用 `state=test_failed`；
5. commit handler 未注册时返回 501；handler 失败时会话进入 `error`，不会伪装 committed；响应和日志不回显密码；
6. 组件非线程安全，真实 HTTP 集成必须单任务调用或加锁；
7. 默认 OFF bin 仍为 `0x15f540`，实验 ON bin 仍为 `0x162150`；
8. S2 设计已完成并复审 Approve（C/H/M/L=0）：见 `docs/PROVISIONING_WIFI_TEST_INTEGRATION_DESIGN.md` 和 `docs/PROVISIONING_WIFI_INTEGRATION_REVIEW_20260926.md`；会话 QUEUED 状态、静态命令队列、Wi‑Fi owner gate、event adapter 和 phase/timeout 均离线完成；下一步按 I1–I8 小阶段集成；真实 `/commit` 必须等待 A/B Bundle 硬件验证。
9. I1 已完成：新增 `firmware/common/iot_provisioning_worker`，用 RAM-only 状态机管理未来 provisioning-task 的 STOPPED/STARTING/RUNNING/STOPPING；当前不创建任务、不接入 `main.c`、不启动 SoftAP、不调用 Wi‑Fi/MQTT、不写 NVS。
10. I1 已通过主机 GCC analyzer、`-DNDEBUG`、cppcheck 和独立复审；复审提出的加锁契约已补入接口。默认 OFF/实验 ON 固件大小保持 `0x15f540`/`0x162150`。
11. I3 已完成：在普通 Wi‑Fi 路径中接入静态 mutex 和 `iot_wifi_owner_state_t`；owner 固定初始化为 NORMAL，当前没有路径 acquire PROVISION。
12. I3 已在 reconnect loop、RF health scan、boot watchdog、手动 disconnect/connect、Wi‑Fi stop/start、STA_START、STA_DISCONNECTED 和 STA_GOT_IP 前加入闸门；默认现网行为保持。
13. I3 默认 OFF 固件大小 `0x15fa80`，实验 ON `0x162660`，均剩余 4% 应用分区；独立代码复审 Approve。
14. 已完成 I4 前置的普通恢复 in-flight/quiesce 协调器：`firmware/common/iot_provisioning_recovery_quiesce`，可阻止配网 owner 获取期间普通长时扫描或破坏性恢复动作介入。
15. 协调器已覆盖操作登记、静默请求 BUSY/重试、破坏性尾部 fail-closed、取消、重置，以及 operation_id 全启动周期严格单调和不复用；独立复审 Approve。
16. 当前协调器尚未接入 `main.c`，默认 OFF/实验 ON 固件大小保持 `0x15fa80`/`0x162660`；下一步按小阶段将其接入 RF health scan，再考虑 owner acquire。

17. I4a 已完成：实验 ON 下 RF health scan 已接入恢复静默协调器；默认 OFF 现网行为不变。
18. 破坏性 deep-sleep 尾部已改为 coordinator 的显式 tail claim，在同一把配网锁内原子完成；只有 claim 成功才执行 recovery。
19. I4a 主机 analyzer/`NDEBUG`/cppcheck、完整默认 OFF/实验 ON 构建和独立复审均通过；实验 ON 固件为 `0x162a10`。下一步等待 14:06 长测结束后进入 CQ-4e 硬件短测。

### 阶段 B：验证 NVS A/B Bundle（需要硬件维护窗口）

1. 只烧录网关应用区，不刷 bootloader/分区表，不擦 Zigbee NVRAM；
2. 测试 save → load → restart → load；
3. 测试写入失败/取消/旧配置仍可用；
4. 验证离线接入的启动优先级：bundle > legacy keys > build default；
5. 验证异常 marker/CRC 回退和写入期间掉电恢复；
6. 验证通过后再考虑接入 SoftAP。

### 阶段 C：MQTT 安全部署（需要用户在场和维护窗口）

执行顺序：

1. 先部署“关闭匿名 + 新旧账号迁移共存 + ACL”；
2. 验证后端、网关、匿名拒绝和跨设备访问；
3. 保留短期回退能力；
4. 再移除旧账号；
5. TLS/WSS、证书和 VPN 后续由用户在场时教学式配置。

相关手册：

- `docs/ALIYUN_MQTT_ACL_DEPLOYMENT_RUNBOOK.md`
- `docs/ALIYUN_SERVER_MAINTENANCE_PLAN.md`

### 阶段 D：电池节点实测与硬件决策

1. 使用独立实验板烧录 `node_battery_sensor`，不得替换现网 COM5 组合节点功能；
2. 验证入网、PAN/Extended PAN ID、短地址、60 秒三项上报；
3. 用功率分析仪或低功耗电流表记录 sleep/poll/report 电流；
4. 区分 I2C 控制器、传感器 VCC、I2C 上拉、LED/USB 芯片等漏电；
5. 根据实测决定是否增加负载开关、调整 keep-alive/poll 或进入 deep sleep。

### 阶段 E：产品功能扩展

长稳定、凭据和电池实测之后再推进：

1. Web 控制界面的认证、TLS/VPN、CORS 和写操作权限；
2. “传感器 + 开关”组合设备能力模型；
3. 多节点短地址、能力、LQI、功率和命令状态；当前离线网关会拒绝非 selected RF node 的 RF 命令，防止全局 RF 状态误控；
4. 远距离/隔墙 ATPC 实测；
5. PCB、外壳和量产化设计。

## 4. 当前操作红线

- 未经用户明确同意，不切换网卡、不开关热点、不改安全组；
- 不 push、不部署或重启远程服务器，除非用户明确要求；
- 不修改阿里云 DNS、证书、MQTT Broker、TLS/WSS、VPN；
- 不整片擦 Flash、不擦 Zigbee NVRAM、不刷 bootloader/分区表；
- 不把电池实验固件烧入现网 COM5 组合节点，除非用户明确确认替换功能；
- 不读取、不打印、不落文档任何密码文件或真实凭据；
- 不使用 `git add -A`；
- 打开 COM5/COM6 前要意识到可能触发热复位。

## 5. 阿里云与后续运维备注

- 用户服务器为**阿里云 ECS**，公网 IP 在现有固件/工具配置中使用；
- MQTT 安全部署、TLS/WSS 和 VPN 暂不自动执行；
- 服务器资源需要保留余量，避免后端、MySQL、MQTT、Grafana 或日志占满磁盘/CPU；
- 所有部署必须准备回退步骤，并避开用户使用网络的时间。








