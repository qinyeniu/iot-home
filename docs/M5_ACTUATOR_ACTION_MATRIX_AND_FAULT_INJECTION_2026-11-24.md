# M5 执行器动作矩阵与故障注入报告（2026-11-24）

状态：**已完成，M5 已签字（2026-12-13）**

适用范围：

- 节点 B `firmware/node_control`：继电器、蜂鸣器、L9110 风扇、MG90S
  舵机、板载 WS2812；
- 节点 A `firmware/node_zigbee`：继电器已迁移到 `iot_actuator_relay`，
  本文记录其软件与主机测试证据。

本文不把 MQTT `cmd_ack`、GPIO 写入成功或 `ACT_STATE` 快照当成物理动作
确认。所有无物理反馈的执行器仍固定 `confirmed=0`、
`confirmation_supported=0`。

## 1. 证据分级

| 级别 | 含义 | 典型证据 |
|---|---|---|
| E1 | 主机测试/fake HAL | `ctest`、fake GPIO/LEDC/RMT、覆盖率门禁 |
| E2 | 真机命令链路 | MQTT `cmd_ack`、`ACT_STATE`、遥测状态变化 |
| E3 | 真机物理确认 | 目视继电器吸合、听到蜂鸣器、看到风扇转动/灯色、舵机到位 |
| E4 | 安全专项 | 复位、网关重启、断链、供电异常下的默认状态与无重放 |

结论先行：

- E1 全部通过，执行器覆盖率和静态检查均达标；
- E2 已有多轮真机矩阵和风扇 100 次证据；
- E3 已覆盖继电器、蜂鸣器、风扇、WS2812：继电器吸合/释放和风扇
  正反转由用户目视确认；蜂鸣器经听觉确认（VCC 必须 3.3V）；
  WS2812 红/绿/蓝/黑四色由用户目视确认；仍缺转速/亮度定量记录；
- 舵机物理动作被外部 5V 供电条件阻塞；用户 2026-11-28 决定移出本轮
  范围，不再作为 M5 签字阻断项；
- 继电器复位安全、网关重启安全已通过；Zigbee 父节点丢失专项也已完成，
  节点 A 持续运行、未复位，网关恢复后重新入网并恢复遥测。

## 2. 引脚与安全默认值

节点 B：

| 执行器 | 引脚/接口 | 有效电平/协议 | 安全默认 |
|---|---|---|---|
| 继电器 | GPIO4 | 低电平吸合 | OFF，输出高 |
| 蜂鸣器 | GPIO1 | 低电平鸣叫 | OFF，输出高 |
| L9110 风扇 | INA=GPIO6、INB=GPIO7 | 两路电平组合 | STOP，两路同时高 |
| MG90S 舵机 | GPIO0 | LEDC 50 Hz | 1500 us 中位 |
| WS2812 | GPIO8 | RMT GRB | 全黑 |

节点 A：

- 继电器仍为 GPIO4、低电平吸合、3.3V 模块；
- `app_main()` 通过 `iot_relay_init()` 先写安全 OFF；
- ZCL 状态回报只取 `accepted_on && commanded_on`，不把未接受命令
  回报成 ON。

## 3. 动作矩阵

状态说明：

- `PASS(E1)`：主机测试覆盖；
- `PASS(E2)`：真机命令链路/状态快照通过；
- `PARTIAL`：E1/E2 有证据，但缺 E3 物理确认；
- `BLOCKED`：硬件条件不满足；
- `NOT RUN`：尚未执行。

### 3.1 继电器

| ID | 动作 | 预期 | 证据 | 状态 |
|---|---|---|---|---|
| R-01 | 初始化 | 默认 OFF，无非预期吸合 | `test_iot_actuator_relay.c` 初始化测试 | PASS(E1) |
| R-02 | ON | 写低，命令/接受状态为 ON | 主机测试 + MQTT 矩阵 ACK + 2026-11-28 用户目视确认吸合 | PASS(E1/E3) |
| R-03 | OFF | 写高，命令/接受状态为 OFF | 主机测试 + MQTT 矩阵 ACK + 2026-11-28 用户目视确认释放 | PASS(E1/E3) |
| R-04 | 重复 ON/OFF | 幂等，不产生额外切换 | `test_set_on_off_and_idempotent` | PASS(E1) |
| R-05 | 500 次切换 | 计数正确、无越界 | `test_500_switch_cycles` | PASS(E1) |
| R-06 | GPIO 写失败 | `accepted=false`，健康记录错误 | `test_set_reports_gpio_write_error` | PASS(E1) |
| R-07 | 复位时保持 ON | 复位后回到 OFF，无命令重放 | 2026-11-21 复位安全专项 | PASS(E4) |
| R-08 | 网关重启时保持 ON | 节点不复位、不重放命令、状态保持 | 2026-11-21 网关重启专项 | PASS(E4) |
| R-09 | 节点 A 继电器初始化/ON/OFF | 安全 OFF、active_low 正确、accepted 回报 | `node_relay_config` 主机测试 | PASS(E1) |
| R-10 | 50 次真实触点动作 | 计数正确、无粘连/误吸合/复位异常 | 2026-11-28 `tools/m3_acceptance.py relay --node zb-9f70 --cycles 50`：100/100 ACK success、0 failed、41.8 s（`backups/m3-relay-20261128-135038/`）；吸合/释放已由用户目视确认 | PASS(E2/E3) |

说明：用户已于 2026-11-28 目视确认节点 B 继电器吸合/释放，E3 通过；
真实触点动作次数由 500 次降为 **50 次**，已执行并通过：100 次
跳变全部 ACK `success`，无失败、无复位；节点 A 继电器已物理移除，
不再做真机动作验收。

### 3.2 蜂鸣器

| ID | 动作 | 预期 | 证据 | 状态 |
|---|---|---|---|---|
| B-01 | 初始化 | 默认静音；使能输出瞬间即为静音电平 | `test_init_defaults_to_off`、`test_init_preloads_silence_before_enabling_output` | PASS(E1) |
| B-02 | ON 1 s | 到点自动关闭 | `test_on_off_and_remaining`、`test_auto_off_and_refresh` | PASS(E1) |
| B-03 | 重复触发 | 刷新剩余时间，不阻塞任务 | 主机测试 | PASS(E1) |
| B-04 | GPIO 失败 | 保持安全 OFF，健康记录错误 | `test_gpio_error_keeps_safe_state` | PASS(E1) |
| B-05 | 100 次鸣叫 | 计数/状态一致 | `test_100_beep_cycles` | PASS(E1) |
| B-06 | 复位 | 默认静音 | 2026-11-21 复位默认值逐项取证 | PASS(E2/E4) |
| B-07 | 关闭写失败 | `tick()` 持续重试直至静音；超时关闭成功才计数 | `test_auto_off_gpio_error`、`test_tick_retries_manual_off_after_gpio_error`、`test_tick_auto_off_survives_failed_repeat_on` | PASS(E1) |
| B-08 | 真机鸣叫与关闭 | 响约 2 s 后关闭，不再常响 | 2026-11-28 用户听觉确认；`BUZZER commanded=1/0 accepted=1`，ACK 2/2 success；蜂鸣器 VCC 由 5V 改为 3.3V 后通过 | PASS(E3) |

未完成：

- 长时间鸣叫的温升/驱动电流记录。

### 3.3 L9110 风扇

| ID | 动作 | 预期 | 证据 | 状态 |
|---|---|---|---|---|
| F-01 | 初始化 | 默认 STOP | `test_init_stops_fan` | PASS(E1) |
| F-02 | 正转 | INA/INB 组合正确 | `test_forward_and_reverse_from_stop` | PASS(E1) |
| F-03 | 反转 | 先死区再反向 | `test_direction_change_uses_dead_time` | PASS(E1) |
| F-04 | 停止 | 取消 pending，回到 STOP | `test_stop_cancels_pending` | PASS(E1) |
| F-05 | 非法模式 | 拒绝，不改变安全状态 | `test_invalid_mode_and_idempotent` | PASS(E1) |
| F-06 | GPIO 失败/重试 | 记录错误并保持安全状态 | `test_gpio_errors_and_retry`、`test_pending_tick_gpio_error_retries` | PASS(E1) |
| F-07 | 100 次主机循环 | 计数/状态一致 | `test_100_cycles` | PASS(E1) |
| F-08 | 100 次真机正转/停止 | 205/205 ACK、uptime 未复位 | 2026-11-21 风扇专项 | PASS(E2) |
| F-09 | 复位 | 默认 STOP | 2026-11-21 复位默认值逐项取证 | PASS(E2/E4) |
| F-10 | 目视确认转动 | 正转/反转/停止与命令一致 | 2026-11-28 用户目视确认 | PASS(E3) |

风险记录：

- 合并矩阵中曾在第一条 `fan forward` 触发 Brownout（复位原因 9）；
  风扇单独 100 次复测通过，说明当时 USB 5V 供电处于临界状态；
- 串口在风扇运行时几乎全部丢包，判断为电机 EMI 干扰 USB-JTAG，
  不是固件停摆；
- 用户已目视确认风扇转动；仍缺转速/风量定量记录和外部 5V 供电下的
  长时间温升数据。

### 3.4 MG90S 舵机

| ID | 动作 | 预期 | 证据 | 状态 |
|---|---|---|---|---|
| S-01 | 初始化 | 1500 us 安全中位 | `test_init_enters_safe_pose` | PASS(E1) |
| S-02 | 500/1500/2500 us | 脉宽限幅正确 | `test_set_pulse_and_clamp`、`test_clamp_and_duty_math` | PASS(E1) |
| S-03 | 重复同脉宽 | 幂等，不重复写 | `test_idempotent_pulse` | PASS(E1) |
| S-04 | LEDC 失败 | 报错并回到安全姿态 | `test_ledc_error_paths`、`test_deinit_safe_and_retry` | PASS(E1) |
| S-05 | 100 次主机移动 | 计数/状态一致 | `test_100_moves` | PASS(E1) |
| S-06 | 复位 | 1500 us | 2026-11-21 复位默认值逐项取证 | PASS(E2/E4) |
| S-07 | 500/1500/2500 us 物理定位 | 目视到位、无堵转/掉电 | 需要外部 5V、共地 | OUT-OF-SCOPE |
| S-08 | 复位后物理回到 1500 us | 目视确认 | 需要外部 5V、共地 | OUT-OF-SCOPE |

结论：舵机命令链路可用、物理动作未确认。用户已于 2026-11-28 明确
决定将 MG90S 移出本轮范围（当前无外部 5V），因此不再作为 M5 签字
阻断项；恢复外部供电后再单独验收。

### 3.5 WS2812

| ID | 动作 | 预期 | 证据 | 状态 |
|---|---|---|---|---|
| W-01 | 初始化 | 发送全黑帧 | `test_init_sends_black_frame` | PASS(E1) |
| W-02 | 设置 RGB | GRB 编码正确、颜色限幅 | `test_color_math`、`test_set_rgb_and_clamp` | PASS(E1) |
| W-03 | RMT 超时/错误 | 报错、保持安全状态 | `test_transmit_and_timeout_errors` | PASS(E1) |
| W-04 | 100 帧 | 计数/状态一致 | `test_100_frames` | PASS(E1) |
| W-05 | 复位 | 默认全黑 | 2026-11-21 复位默认值逐项取证 | PASS(E2/E4) |
| W-06 | 灯色目视确认 | 红/绿/蓝/黑与命令一致 | 2026-11-28 用户目视确认红→绿→蓝→熄灭，ACK 4/4 success | PASS(E3) |

未完成：

- 全亮电流和长时间点亮温升记录。

## 4. 故障注入矩阵

| ID | 注入 | 预期 | 证据 | 状态 |
|---|---|---|---|---|
| FI-01 | 继电器 GPIO 写失败 | 不标记 accepted，健康记录 `IOT_ACTUATOR_ERR_GPIO` | `test_set_reports_gpio_write_error` | PASS(E1) |
| FI-02 | 继电器 deinit 写 OFF 失败 | 重试并返回错误，不静默成功 | `test_deinit_turns_off_and_retries`、`test_deinit_reports_off_failure` | PASS(E1) |
| FI-03 | 蜂鸣器 GPIO 失败 | 保持静音，健康记录错误 | `test_gpio_error_keeps_safe_state` | PASS(E1) |
| FI-04 | 蜂鸣器 tick 异常 | 自动关闭路径不阻塞 | `test_auto_off_gpio_error`、`test_tick_guards` | PASS(E1) |
| FI-05 | 风扇 GPIO 失败 | 重试并保持 STOP，不产生直通 | `test_gpio_errors_and_retry` | PASS(E1) |
| FI-06 | 风扇 pending 期间 tick 失败 | 重试，下一次 tick 恢复 | `test_pending_tick_gpio_error_retries` | PASS(E1) |
| FI-07 | 舵机 LEDC 写失败 | 报错并回到安全姿态 | `test_ledc_error_paths` | PASS(E1) |
| FI-08 | WS2812 RMT 超时 | 报错并保持安全状态 | `test_transmit_and_timeout_errors` | PASS(E1) |
| FI-09 | `node_control` 非法命令/长度 | 拒绝，不越界、不执行 | `test_node_control_command` | PASS(E1) |
| FI-10 | 节点 B 复位时继电器 ON | 复位后 OFF，无命令重放 | 2026-11-21 复位安全专项 | PASS(E4) |
| FI-11 | 网关重启时继电器 ON | 节点不复位、不重放、状态保持 | 2026-11-21 网关重启专项 | PASS(E4) |
| FI-12 | 合并矩阵中风扇启动 | 不应 Brownout | 2026-11-21 观察到复位原因 9 | OBSERVED |
| FI-13 | Zigbee 断链/父节点丢失 | 无额外执行器动作，恢复后状态一致 | 节点 A 复位/重入网 3/3 PASS（`backups/m5-zigbee-rejoin-20261128-124948/`）；RF 父节点丢失专项 PASS（`backups/m5-zigbee-parent-loss-20261128-130100/`）；无命令重放由 FI-11 覆盖 | PASS(E4) |
| FI-14 | 节点 A 继电器 GPIO 写失败 | accepted=false，健康记录错误 | `node_relay_config` | PASS(E1) |

说明：FI-12 的 Brownout 是 USB 5V 供电临界导致，不是软件把命令接受
伪装成物理确认；风扇单独 100 次复测通过，但外部 5V 供电仍是推荐配置。

### 4.1 节点 A 复位/重入网 3/3（2026-11-28）

- 方法：RTS 复位 COM5 节点 A，每轮等待启动、重新入网、`META/DATA`；
  同时监控 COM6 网关。
- 证据：`backups/m5-zigbee-rejoin-20261128-124948/`。
- 结果：
  - 3/3 轮均出现 `connected (device reboot)`、`short addr=0x941c`、
    `META`、`DATA`；
  - 网关 3 次记录 `Device announced again! addr=0x941c`，uptime 连续，
    无复位、无 panic、无 uptime 回退；
  - 每轮启动 `META valid=31 err=NOT_READY`（雷达尚未就绪），
    约 6 s 后 `DATA` 正常上报，属启动期预期状态。
- 边界：这是“节点复位后重新入网”，不等于“节点持续运行、父节点
  突然消失”的 RF 断链；该缺口随后由 4.2 的父节点丢失专项补齐。

### 4.2 Zigbee 父节点丢失专项 PASS（2026-11-28 13:01）

- 方法：节点 A 保持 USB 供电，父节点网关断电约 171 s 后恢复；
  双口记录器全程保持 `COM5` 打开，记录 `COM6` 消失、重新枚举和恢复。
- 证据：`backups/m5-zigbee-parent-loss-20261128-130100/`
  （`node.log`、`gateway-before.log`、`gateway-after.log`、
  `summary.json`、`summary.md`）。
- 节点 A：
  - 6 次 `parent unavailable event`、5 次 `active parent-link probe`
    和 115 行 ZBOSS `Rejoin failure`；
  - `META up_ms` 为 706608 → 736868 → 767128 → 797388 → 980448 →
    993348 ms，单调增长；最大间隔 183060 ms，对应父节点离线窗口；
  - `ESP-ROM`/`rst:0x`/`boot: ESP-IDF`/panic/看门狗/Brownout 均为 0；
  - 日志中的 `Zigbee: connected (device reboot)` 是 ZBOSS 重入网路径
    输出，不能据此判定节点复位；同一时刻 `up_ms` 连续。
- 网关：13:01:54 失去 `COM6`，13:04:45 重新枚举；重启后
  `Device joined! addr=0x941c`，随后 `META_RX` 2 次、遥测 4 次。
- 结论：**PASS(E4)**。节点 A 在父节点丢失期间未复位，恢复后重新入网
  并继续上报；节点 B 当前不在线，执行器无重放状态由 FI-11 的网关
  重启专项覆盖，不在本次重复注入。

## 5. 自动化与覆盖率

2026-11-24 运行：

```powershell
powershell -ExecutionPolicy Bypass -File .\firmware\tests\run_actuator_coverage.ps1
powershell -ExecutionPolicy Bypass -File .\firmware\tests\run_actuator_static_checks.ps1
```

结果：

| 模块 | 行覆盖 | 分支覆盖 | 结果 |
|---|---:|---:|---|
| `iot_actuator_core` | 100.00% (136) | 97.44% (39) | PASS |
| `iot_actuator_relay` | 96.47% (85) | 85.71% (42) | PASS |
| `iot_actuator_buzzer` | 95.69% (116) | 89.39% (66) | PASS |
| `iot_actuator_fan` | 95.41% (196) | 88.68% (106) | PASS |
| `iot_actuator_servo` | 97.90% (143) | 96.05% (76) | PASS |
| `iot_actuator_ws2812` | 97.73% (132) | 87.18% (78) | PASS |
| `node_control_command` | 100.00% (69) | 100.00% (36) | PASS |

- 执行器覆盖率门禁：`ALL ACTUATOR COVERAGE GATES PASSED`；
- 执行器静态检查：`ALL ACTUATOR STATIC CHECKS PASSED`（7 个源文件，
  cppcheck 0 告警）；
- `run_driver_checks.ps1` 全量检查通过，节点主机 8/8；
- 生产传感器覆盖率统一门禁已补齐，不属本报告范围，详见
  `docs/HANDOFF_2026-11-24.md`。

## 6. M5 签字检查表

- [x] 驱动 API 冻结，P0/P1 清零；
- [x] 主机测试、覆盖率、cppcheck 通过；
- [x] 24 h 长测 DEGRADED 已被用户接受；
- [x] 继电器复位安全；
- [x] 网关重启安全；
- [x] 冷启动 5 次（降标后）已完成 5/5；
- [x] 每个传感器 2 次断线/重插（降标后）已完成；
- [ ] 舵机 500/1500/2500 us 物理定位与复位安全姿态（用户决定移出范围）；
- [x] 继电器、风扇 E3 物理确认（2026-11-28 用户目视）；
- [x] 蜂鸣器、WS2812 E3 物理确认（2026-11-28 用户听觉/目视）；
- [x] 继电器 50 次真实触点动作（用户 2026-11-28 将 500 次降为 50 次，
  100/100 ACK success）；
- [x] Zigbee 断链安全专项（节点复位/重入网 3/3 + RF 父节点丢失
  专项 PASS）；
- [x] 本报告签字并更新评分（2026-12-13 96/100）。

当前复评分 **96/100**，P0/P1 清零，达到 90 分门槛，M5 已完成签字。
签字依据：证据汇总
`backups/m5-evidence-summary-20261128-120938/summary.json` 为
`ready_for_signoff=true`、阻断 0 项；8 h 复测 PASS
（`backups/long-test-20261129-8h/`）。
继电器和风扇 E3 已由用户目视确认；节点 A 复位/重入网 3/3 通过。
Zigbee 父节点丢失专项也已通过，继电器 50 次真实触点已完成
（100/100 ACK success）。蜂鸣器听觉确认和 WS2812 四色目视确认
也已完成（蜂鸣器 VCC 改 3.3V 后解决关断电平兼容问题）。残余
风险仅剩 MPU6500 温度真机对比和转速/亮度定量记录，
不阻断本轮进入规则联动开发。

## 7. 证据位置

真机矩阵与安全专项：

- `backups/m3-matrix-run2-20261121.log`
- `backups/m3-matrix-nofan-20261121.log`
- `backups/m3-nodeb-matrix-400s.log`
- `backups/m3-fan-post.log`
- `backups/m3-fan-100-serial.log`
- `backups/m3-reset-safety.log`
- `backups/m3-gateway-restart-safety.log`
- `backups/m3-com7-recover.log`
- `backups/m5-zigbee-parent-loss-20261128-130100/`

交接记录：

- `docs/HANDOFF_2026-11-21.md` 第十一节；
- `docs/HANDOFF_2026-11-22.md` 执行器健康快照与 M5 预检部分；
- `docs/NODE_DRIVER_HARDWARE_LIMITS_2026-11-22.md`。

主机测试：

- `firmware/common/iot_actuator_relay/test/test_iot_actuator_relay.c`
- `firmware/common/iot_actuator_buzzer/test/test_iot_actuator_buzzer.c`
- `firmware/common/iot_actuator_fan/test/test_iot_actuator_fan.c`
- `firmware/common/iot_actuator_servo/test/test_iot_actuator_servo.c`
- `firmware/common/iot_actuator_ws2812/test/test_iot_actuator_ws2812.c`
- `firmware/node_control/tests/host/test_node_control_command.c`
- `firmware/node_zigbee/tests/host/test_node_relay_config.c`

## 8. 下一步

1. ~~蜂鸣器、WS2812 的目视/听觉确认~~（已完成，2026-11-28）；
2. ~~继电器 50 次真实触点动作~~（已完成，100/100 ACK success）；
3. 舵机在恢复外部 5V 后单独验收，不计入本轮 M5 签字；
4. MPU6500 温度真机对比和转速/亮度定量记录，完成后
   再更新评分、交接和残余风险状态。

冷启动和传感器重插的自动记录工具及操作步骤见
`docs/M5_HARDWARE_ACCEPTANCE_RUNBOOK_2026-11-24.md`：

```powershell
python tools/m5_acceptance_serial.py selftest
python tools/m5_acceptance_serial.py cold-start --port COM5 --cycles 30
python tools/m5_acceptance_serial.py sensor-replug --port COM5 `
  --sensor aht21 --cycles 20
```
