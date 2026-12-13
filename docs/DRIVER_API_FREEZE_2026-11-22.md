# 驱动 API 冻结说明与成熟度预评分（2026-11-22）

状态：**M5 已签字（2026-12-13），96/100，P0/P1 清零**

冻结基线：`d6a94eb test(node-zigbee): cover legacy sensor fallback fault paths`

签字记录：2026-12-13 用户确认继续推进 M5 收口。证据汇总器输出
`ready_for_signoff=true`、阻断 0 项；8 h 复测 PASS；按本文评分表
**96/100** 完成签字，进入规则联动阶段。

2026-11-22 补充：节点 SSD1306 已补齐 `probe/recover/get_health`，
接口预评分由 85 调整为 87。本文档不烧录、不 push；签字后按计划
进入规则联动。

2026-11-24 补充：节点 A 继电器已迁移到 `iot_actuator_relay`，
P0-01 关闭，P0/P1 清零；接口项给满分，预评分由 87 调整为 88。
同日用户确认节点 A 继电器已物理移除，节点 A 当前只有传感器；
继电器硬件验收项只在节点 B 保留，节点 A 固件暂留初始化代码。

同日补充：新增 `firmware/tests/run_sensor_coverage.ps1`，把
`iot_sensor_core` 和六个生产传感器模块的覆盖率合并成单一门禁，
自动化项由 19 调整为 20，预评分由 88 调整为 89。

2026-11-28 复评：冷启动 5/5、I2C 总线级断线/重插 2/2、LD2410C
UART 断线/重插 2/2 均已完成并进入证据汇总器；用户明确决定
**MG90S 舵机移出本轮范围**（无外部 5V），不再作为 M5 阻断项。
同时纠正一处旧扣分：`docs/NODE_DRIVER_HARDWARE_LIMITS_2026-11-22.md`
已包含引脚、电源、已知限制和替换器件说明，文档项不应再扣分。
复评分 **93/100**（当日晚间按 E3/继电器证据更新为 95/100），
P0/P1 为 0，达到计划门槛。

2026-11-29 复评：8 h 复测（00:24:30–08:24:30）**PASS** ——
覆盖 28775/28800 s，网关 0 次 `task_wdt`/`rst`/panic，节点与网关
0 次重启，双端业务黑障 0 段，APS 2717/2739 = **99.20%**；
18 次 `parent unavailable` 均在首个 probe 的 10–20 ms 内自愈。
分析器因 `aps_fail +17` 判 DEGRADED，按计划“≥99% + 无复位”门槛
计入通过。真实硬件与长测项由 17 调整为 18，总分 **96/100**。
证据：`backups/long-test-20261129-8h/`，详见
`docs/HANDOFF_2026-11-29.md`。

## 1. 结论

- 12 个生产驱动和 I2C 总线均已具备统一生命周期接口，可以冻结。
- 节点 SSD1306 已补齐 `probe/recover/get_health`；显示驱动没有 `read`，
  因为显示不产生传感器样本，明确记为 N/A。
- 唯一签名差异是 LD2410C `read()` 多一个 `timeout_ms`。
- 2026-11-29 复评分 **96/100**，已达到计划要求的 90 分，P0/P1 清零；
  2026-12-13 已完成 M5 签字收口。
- 仍保留的扣分项是**残余风险**，不是本轮阻断：MPU6500 温度缺真机
  对比；执行器掉电/供电跌落恢复未逐项实测；缺少风扇转速/WS2812
  亮度定量记录。24 h 长测已被用户接受，8 h 复测已于 2026-11-29
  PASS，均不再作为残余风险。节点 B 继电器、
  蜂鸣器、风扇、WS2812 的 E3 均已完成。MG90S 舵机按用户 2026-11-28
  决定移出范围。
  Zigbee RF 父节点丢失专项已于 2026-11-28 PASS，不再作为残余风险。

> 2026-11-24 更新：24 h 长测已完成（`backups/long-test-20261123-24h-run2/`），
> 结论 **DEGRADED**，但采样 99.80%、APS 99.55%、无重启/黑障、
> 栈 38.6% 等定量门槛满足。35 次 APS 失败中 10 次集中在 21:51:13，
> 同时 1 次 rejoin failure，节点重新入网但 uptime 未复位，
> 时间与误关 Codex 重合。用户已明确接受本次 DEGRADED 作为 24 h
> 验收证据。P0-01 已于同日关闭，生产传感器覆盖率门禁也已补齐，
> 预评分调整为 89；距 90 分仍差舵机物理、冷启动和断线/重插等
> 硬件证据。

## 2. 冻结范围

纳入冻结的生产驱动：

| 类别 | 模块 | 头文件 |
|---|---|---|
| 总线 | `iot_i2c_bus` | `firmware/common/iot_i2c_bus/include/iot_i2c_bus.h` |
| 健康/样本核心 | `iot_sensor_core` | `firmware/common/iot_sensor_core/include/iot_sensor_core.h` |
| 执行器核心 | `iot_actuator_core` | `firmware/common/iot_actuator_core/include/iot_actuator_core.h` |
| 传感器 | AHT20/AHT21 | `firmware/common/iot_sensor_aht21/include/iot_sensor_aht21.h` |
| 传感器 | BH1750 | `firmware/common/iot_sensor_bh1750/include/iot_sensor_bh1750.h` |
| 传感器 | BMP280 | `firmware/common/iot_sensor_bmp280/include/iot_sensor_bmp280.h` |
| 传感器 | ENS160 | `firmware/common/iot_sensor_ens160/include/iot_sensor_ens160.h` |
| 传感器 | MPU6050/MPU6500 | `firmware/common/iot_sensor_mpu6050/include/iot_sensor_mpu6050.h` |
| 传感器 | LD2410C | `firmware/common/iot_sensor_ld2410c/include/iot_sensor_ld2410c.h` |
| 显示 | SSD1306 | `firmware/common/iot_ssd1306/include/iot_ssd1306.h` |
| 执行器 | 继电器 | `firmware/common/iot_actuator_relay/include/iot_actuator_relay.h` |
| 执行器 | 蜂鸣器 | `firmware/common/iot_actuator_buzzer/include/iot_actuator_buzzer.h` |
| 执行器 | L9110 风扇 | `firmware/common/iot_actuator_fan/include/iot_actuator_fan.h` |
| 执行器 | MG90S 舵机 | `firmware/common/iot_actuator_servo/include/iot_actuator_servo.h` |
| 执行器 | WS2812 | `firmware/common/iot_actuator_ws2812/include/iot_actuator_ws2812.h` |

节点 A 实际使用的 SSD1306 是
`firmware/node_zigbee/components/sensors/include/ssd1306.h` 和同目录
`ssd1306.c`；`firmware/common/iot_ssd1306` 是网关路径，二者尚未合并。

不纳入冻结：

- `firmware/node_zigbee/components/sensors/` 下的旧回退驱动。它们只被
  `firmware/node_zigbee_sensor_test` 使用，不是生产路径。
- 网关侧驱动与业务模块，按 `docs/GATEWAY_DRIVER_REFACTOR_DESIGN.md` 单独管理。
- `docs/ESP32C6_NODE_AB_WIRING_2026-10-22.md` 中用户尚未提交的接线修改，
  以及 `server/backend/app/services/rule_dispatch.py` 的用户改动。

## 3. 统一接口契约

### 3.1 传感器

生产传感器统一提供六个函数：

```c
esp_err_t iot_<dev>_init(const iot_<dev>_config_t *config,
                         iot_<dev>_handle_t *out);
esp_err_t iot_<dev>_probe(iot_<dev>_handle_t handle);
esp_err_t iot_<dev>_read(iot_<dev>_handle_t handle,
                         iot_<dev>_sample_t *out);
esp_err_t iot_<dev>_recover(iot_<dev>_handle_t handle);
esp_err_t iot_<dev>_get_health(iot_<dev>_handle_t handle,
                               iot_driver_health_t *out);
esp_err_t iot_<dev>_deinit(iot_<dev>_handle_t handle);
```

| 模块 | 六函数 | `read` 特有参数 | 冻结说明 |
|---|---|---|---|
| AHT21 | 齐全 | 无 | 忙位最多重试 10 次、间隔 50 ms；CRC/未校准/超量程不发布样本 |
| BH1750 | 齐全 | 无 | one-shot 转换；饱和样本带状态，不作为普通有效值 |
| BMP280 | 齐全 | 无 | 芯片 ID 必须匹配；校准失败初始化失败，`dig_p1==0` 拒绝 |
| ENS160 | 齐全 | 无 | 额外提供 `iot_ens160_set_temp_humidity()`；`STATUS` 非 valid 时 `read` 返回错误 |
| MPU6050 | 齐全 | 无 | 生产驱动同时识别 `0x68`=MPU6050、`0x70`=MPU6500，其他 ID 拒绝；两型号用各自温度换算 |
| LD2410C | 齐全 | `uint32_t timeout_ms` | UART 读必须带超时；连续 3 次 UART 超时可回退 GPIO |

- 旧回退 `components/sensors/mpu6050.c` 只实现 MPU6050 语义，读到 `0x70`
  会明确拒绝并提示改用 `iot_sensor_mpu6050`。这是有意行为，不是错判。
- `probe()` 成功只表示设备 ACK 或链路可用，不代表样本有效。
- `read()` 返回 `ESP_OK` 才表示 `out` 已发布有效样本；失败时不修改 `out`。

### 3.2 执行器

统一提供：

```c
esp_err_t iot_<dev>_init(const iot_<dev>_config_t *config,
                         iot_<dev>_handle_t *out);
esp_err_t iot_<dev>_set(...);        /* 风扇为 set_mode，舵机为 set_pulse_us */
esp_err_t iot_<dev>_get_state(iot_<dev>_handle_t handle, ...);
esp_err_t iot_<dev>_get_health(iot_<dev>_handle_t handle,
                               iot_actuator_health_t *out);
esp_err_t iot_<dev>_deinit(iot_<dev>_handle_t handle);
```

| 模块 | 动作接口 | 安全默认 | 冻结说明 |
|---|---|---|---|
| 继电器 | `iot_relay_set(bool on)` | 初始化后释放（OFF） | 支持 `active_low`；命令、接受、物理确认三态分离 |
| 蜂鸣器 | `iot_buzzer_set(bool on)` + `tick` | 初始化后静音 | 默认最长 5000 ms，上限 60000 ms；超时自动关闭 |
| L9110 风扇 | `iot_fan_set_mode()` + `tick` | 初始化后 STOP | 正反转切换有默认 50 ms 死区，禁止同时导通 |
| MG90S | `iot_servo_set_pulse_us()` | 初始化后 1500 us | 默认 500–2500 us，超范围拒绝；50 Hz |
| WS2812 | `iot_ws2812_set_rgb()` | 初始化发全黑帧 | 每通道限幅，默认 255；`deinit` 再发全黑 |

所有执行器都没有物理反馈：

- `confirmed` 固定为 `false`；
- `confirmation_supported` 固定为 `false`；
- 命令被接受只写入 `accepted`，不得在日志、MQTT 或前端写成“已动作”。

### 3.3 总线、健康与生命周期

- `iot_i2c_bus` 提供 `init/deinit/attach/probe/read/write/write_read/
  add_device/remove_device/reset/rebuild/lock/unlock/get_health`。
- 总线重建前必须由调用方释放所有设备；节点 A 由 OLED 任务配合释放，
  `OLED_RELEASE_TIMEOUT_MS=8000`，超时中止重建并保留句柄。
- `iot_driver_health_t` 至少记录：`online`、`last_error`、
  `consecutive_failures`、`read_ok`、`read_fail`、`invalid_samples`、
  `recover_attempts`、`recover_ok`、`bus_errors`、`timeout_errors`、
  `crc_errors`、`protocol_errors`、`last_ok_us`、`last_error_us`。
- `get_health()` 只复制快照，不做总线 I/O，不阻塞采样任务。
- 节点 SSD1306 的 `ssd1306_health_t` 记录：`online`（最近一次 I/O 是否成功）、
  `io_count`、`io_error_count`、`consecutive_io_errors`、`last_error`
  （历史最后一次错误，成功后不清零）。
- 可选的生命周期表 `iot_driver_t` 只用于统一启停/轮询；
  业务代码优先调用强类型 API，不直接操作寄存器或 HAL。

### 3.4 语义规则

1. 所有公开函数先检查空指针和句柄状态，错误返回 `esp_err_t`，不返回“猜测值”。
2. 所有等待都有上限：I2C 超时、UART 读超时、互斥锁超时、OLED 释放等待。
3. 所有数组访问先校验长度；协议解析失败不修改输出样本。
4. 初始化失败必须回滚已注册设备；`deinit` 删除设备失败时保留句柄供重试，
   不 `free()` 后留下悬空指针。
5. 配置结构体内存由调用方持有；驱动只在 `init` 时复制需要的字段。
6. SSD1306 的 `framebuffer` 和 `scratch_buffer` 由调用方提供，必须互不重叠；
   该驱动不是多任务并发安全的，只允许单任务调用。

### 3.5 冻结例外

| 例外 | 现状 | 处理 |
|---|---|---|
| SSD1306 无 `read()` | 显示驱动不产生传感器样本 | 明确为 N/A，不算接口缺口 |
| LD2410C `read()` 多一个超时参数 | UART 读必须由调用方给出等待上限 | 保留；这是唯一允许的签名差异 |
| `common/iot_ssd1306`（网关）无 `get_health()` | 节点 A 使用 `components/sensors` 副本；网关路径未合并 | 不在节点 M5 范围；网关驱动重构时统一 |
| 舵机物理动作未验证 | 命令链路 ACK 通过，当前硬件无法驱动舵机 | 不作为接口例外；作为硬件验收缺口 |
| 旧回退驱动不满足统一契约 | 仅测试工程使用 | 不纳入生产冻结；不得被节点主工程引用 |

## 4. 冻结后的变更规则

- 允许：不改变签名和语义的缺陷修复，但必须先有失败测试，再实现。
- 允许：新增可选 API 或新增字段到结构体尾部，但必须同时更新本文档、
  主机测试和调用方。
- 不允许：静默改变 `read()` 的有效性语义、错误码含义、安全默认状态、
  执行器确认语义或健康计数口径。
- 不允许：业务代码绕过驱动直接写 GPIO/I2C/UART/RMT/LEDC 寄存器。
- 任何接口变更必须重跑 `firmware/tests/run_driver_checks.ps1`，并更新
  当天交接文档。

## 5. 证据清单

### 5.1 自动化

| 证据 | 结果 |
|---|---|
| `firmware/tests/run_driver_checks.ps1 -SkipFirmwareBuild` | 16 项主机测试 + 旧回退覆盖率门禁全部通过（`ALL DRIVER CHECKS PASSED`） |
| 节点主机测试 | 7/7，新增 `ssd1306_lifecycle` 覆盖 NULL、初始化快照、probe/recover/flush 失败与恢复 |
| `firmware/tests/run_actuator_coverage.ps1` | 7 个执行器/命令模块行覆盖 ≥90%、分支 ≥85% |
| `firmware/tests/run_legacy_sensor_coverage.ps1` | aht21 98.53/90.91、bmp280 99.09/90.48、ens160 98.88/91.67、mpu6050 98.53/88.24 |
| 生产传感器 gcov（2026-11-14/15 交接记录） | 已测模块行覆盖 91.7%–100%，分支覆盖 100% |
| `cppcheck` | 节点 A、OLED 相关文件 0 告警 |
| 固件构建 | 节点 A `0xedbb0`（余 35%）、节点 B `0x7ebd0`（余 66%） |

### 5.2 真实硬件

| 证据 | 结果 |
|---|---|
| I2C SDA 拔插故障注入（2026-11-22） | 连续 3 轮 `err_mask=31` 后自动重建，`i2c_reinits=1`，插回后 5 s 内恢复，无重启/panic |
| OLED 共享总线释放 | 重建前释放成功，无 `delete bus failed` / `OLED did not release` |
| LD2410C 噪声/半帧 | 噪声假帧头、丢字节、跨周期半帧均能重同步；golden frame 通过 |
| 节点 B 动作矩阵（2026-11-21） | 风扇含入 1105/1105 ACK、0 failed；跳过风扇 905/905 ACK、0 failed |
| 节点 B 安全默认 | `relay OFF, buzzer OFF, fan STOP, servo 1500us, RGB black`；`confirmed=0` |
| 22.66 h 节点侧长测（2026-11-19） | 节点采样 99.82% APS、0 I2C 失败、0 队列失败 |
| 整链路 24 h 验收（2026-11-19） | **FAIL**：节点物理拔插重启 2 次；网关遥测 0 条（缓冲截断缺陷，后已修复） |
| 整链路 24 h 验收（2026-11-24） | **DEGRADED，用户已接受**：覆盖 86,193 s，采样 99.80%、APS 99.55%，无重启/黑障；21:51 一次主机侧干扰簇导致 10 次 APS 失败 + 1 次 rejoin，节点未复位 |
| 8 h 复测（2026-11-20） | **DEGRADED**：节点 21,461 次 Rejoin failure，未进入业务上报 |
| 8 h 复测（2026-11-29） | **PASS（附 APS 说明）**：覆盖 28775/28800 s，0 次 `task_wdt`/`rst`/panic、0 重启、双端黑障 0 段；APS 99.20%，18 次 `parent unavailable` 全部由首个 probe 在 10–20 ms 内恢复；分析器因 `aps_fail +17` 判 DEGRADED，按计划 ≥99% + 无复位门槛计入通过 |
| 舵机 | 命令链路 ACK 通过，物理动作未验证（硬件无法驱动） |

### 5.3 缺陷清单状态

复核日期：2026-11-24。方法：逐条读生产代码和对应主机测试，并运行
`firmware/tests/run_driver_checks.ps1 -SkipFirmwareBuild`；结果为
`ALL DRIVER CHECKS PASSED`。状态定义：

- `CLOSED`：原缺陷已被代码和测试/实测证据关闭；
- `REDEFINED`：原缺陷描述的行为被有意改成更合适的安全策略，需保留说明；
- `OPEN`：仍有明确缺口，不能计入清零。

| ID | 状态 | 代码与测试证据 | 复核说明 |
|---|---|---|---|
| M0-P0-01 | CLOSED | AHT21/BH1750 默认切到 `iot_sensor_aht21`/`iot_sensor_bh1750`；节点 A 继电器现在由 `main.c:1328-1349` 调用 `iot_relay_set()`，状态回报取 `main.c:1351-1357` 的 accepted 状态，ZCL 入口在 `main.c:1453`；启动时 `main.c:4421-4425` 以 `GPIO4 + active_low` 初始化并先写安全 OFF；`node_zigbee/CMakeLists.txt` 与 `main/CMakeLists.txt` 已依赖 `iot_actuator_relay`；新增 `test_node_relay_config.c:31-115` 覆盖安全默认、ON/OFF 电平、GPIO 失败不伪装接受和 20 次切换 | 节点 A 继电器已走统一执行器契约，命令/接受/确认三态分离；P0-01 关闭。2026-11-24 用户确认节点 A 继电器已物理移除，代码路径保留但无硬件；继电器物理验收只在节点 B 进行。 |
| M0-P0-02 | CLOSED | `node_control/main/main.c:132-195` 分开打印 commanded/accepted/confirmed；快照 `:205-267` 含 `confirmation_supported`；`iot_actuator_core.c:100-101` 固定 `confirmed=false`、`confirmation_supported=false`；`test_iot_actuator_core.c:71-79`、`test_iot_actuator_relay.c:83-84` 断言 | 命令接受不再伪装成物理确认；无反馈器件明确标记不支持确认。 |
| M0-P0-03 | CLOSED | `firmware/node_control/` 已存在，含 `CMakeLists.txt`、`main/main.c`、`main/node_control_command.c`、`tests/host/test_node_control_command.c` | 节点 B 已有独立工程和命令解析主机测试，原先的工程边界缺口关闭。 |
| M0-P0-04 | CLOSED | `iot_actuator_relay.c:62-87` 在 `gpio_config()` 使能输出前先 `gpio_set_level()` 预置 OFF 电平；预置失败直接返回且不使能输出；`test_iot_actuator_relay.c:91-139` 用 `fake_gpio_level_at_config()` 断言使能瞬间电平、覆盖预置失败和配置后写失败 | 低电平有效继电器在引脚刚使能为输出时会因默认电平 0 吸合；现已无启动瞬间吸合窗口，该项关闭。 |
| M0-P0-05 | CLOSED | `iot_actuator_buzzer.c:77-99` 同样在 `gpio_config()` 前预置静音电平，预置失败不使能输出；`test_iot_actuator_buzzer.c:243-296` 覆盖使能瞬间电平、预置失败和配置后写失败 | 节点 B 蜂鸣器为 `active_low=true`，原先每次上电都会在使能输出到写静音之间响一下；现已消除。 |
| M0-P0-06 | CLOSED | `iot_actuator_buzzer.c:140-182` 新增 `sounding/off_pending` 状态：关闭写失败后每个 `tick()` 继续重试，超时关闭成功才累加 `auto_off_count`；`test_iot_actuator_buzzer.c:203-274` 覆盖自动关闭失败重试、人工关闭失败重试和重复 ON 失败后仍按时自动关闭 | 原先关闭写失败后 `tick()` 因 `accepted_on=false` 永久跳过重试，蜂鸣器可能一直响；该项关闭。 |
| M0-P1-01 | CLOSED | `iot_sensor_bmp280.c:379-382` 严格匹配芯片 ID；测试 `test_iot_sensor_bmp280_lifecycle.c:201-212`、`:528-537` | 错误 ID 初始化/恢复均拒绝，不再继续输出伪数据。 |
| M0-P1-02 | CLOSED | `iot_sensor_bmp280.c:421-423` 拒绝 `dig_t1==0` 或 `dig_p1==0`；`:469-471` 补偿前再次拒绝；测试 `:230-240`、`:546-558` | 校准失败会回滚初始化；除零路径不再返回 `ESP_OK`。 |
| M0-P1-03 | CLOSED | `iot_sensor_ens160.c:121-125` 严格匹配 `PART_ID=0x0160`；初始化 `:275-287` 校验失败即移除设备并返回；测试 `test_iot_sensor_ens160.c:39-48` | 错误 PART_ID 不再进入标准模式。 |
| M0-P1-04 | CLOSED | `iot_sensor_ens160.c:127-162` 将 DATAERR、STATVALID、warmup/startup、NEWDAT 分别映射为 `PROTOCOL`/`NOT_READY`；测试 `test_iot_sensor_ens160.c:53-128`、`:162-171` | 无效空气质量样本不会以 `ESP_OK` 发布。 |
| M0-P1-05 | **REDEFINED** | `iot_sensor_mpu6050.c:173-197` 显式接受 `0x68`=MPU6050、`0x70`=MPU6500，其他 ID 拒绝；`:199-215` 按型号选择温度公式；测试 `test_iot_sensor_mpu6050.c:57-93`、`:152-177` | 实测模块为 **MPU6500（WHO_AM_I=0x70）**，不是 MPU6050。原缺陷“容忍 0x70”因此重定义为“显式识别两种型号”，不是回归；0x71 等未知 ID 仍拒绝。 |
| M0-P1-06 | CLOSED | `iot_sensor_aht21.c:80-112` CRC8/帧校验；`:114-145` 忙位、校准位、CRC、量程；测试 `test_iot_sensor_aht21.c:38-66`、`:95-145`、`:356-415` | 直接替换内联实现所需的行为已补齐，错误帧不发布样本。 |
| M0-P1-07 | CLOSED | `iot_sensor_ld2410c.c:79-186` 状态机校验 `F4F3F2F1`、长度、`0xAA`、`0x55` 和 `F8F7F6F5` 帧尾；`:188-251` 解码前再次校验；`test_iot_sensor_ld2410c.c:104-232` 覆盖半帧、坏尾、最大帧和重同步 | 变长帧和坏帧重同步已覆盖，不再按固定 23 字节盲切。 |
| M0-P1-08 | CLOSED | `iot_sensor_ld2410c.c:253-305` UART 单所有者与释放；`:356-430` 参数校验/初始化回滚；`:535-595` recover/get_health/deinit；测试 `test_iot_sensor_ld2410c_lifecycle.c:255-267` 重复 init 返回 `ESP_ERR_INVALID_STATE`，`:209-252` 覆盖读错误恢复 | 全局单例被明确约束为单 UART 所有者；生命周期和重复初始化保护齐全。 |
| M0-P1-09 | **REDEFINED** | `iot_i2c_bus.c:453-477` reset 成功/失败分别计数；`:258-289` 只对超时有界重试，NACK 不盲目重试；测试 `test_iot_i2c_bus.c:525-561`、`:890-915`；节点 A 对 BMP/ENS/MPU 在任一次读错误后进入设备级 recover，AHT/BH 连续 3 次失败触发总线重建（`main.c:4138-4167`） | 策略重定义为：NACK 优先视为设备级故障，避免 reset 共享总线打断其他器件；超时才 reset，reset 失败有统计；连续故障再重建。生产路径不再只记录日志。 |
| M0-P1-10 | CLOSED | `main.c:613-722` 重建前依次 deinit AHT21/BH1750/BMP280/MPU/ENS160 并释放总线；`:855-897` 重建前请求 OLED 释放且 8 s 超时；`:4201-4218` OLED 确认释放后重建；2026-11-22 真机 SDA 拔插实测无删除失败/重启 | BMP/ENS/MPU 不再直接置 NULL 泄漏句柄；OLED 并发使用已通过释放握手关闭。 |
| M0-P1-11 | CLOSED | 六个传感器均提供 `get_health` 并记录 `online/last_error/consecutive_failures/read_ok/read_fail/invalid_samples/bus_errors/timeout_errors/last_ok_us`；例如 `iot_sensor_bmp280.c:352`、`iot_sensor_ens160.c:441`、`iot_sensor_mpu6050.c:447`、`iot_sensor_ld2410c.c:575`；LD2410C `recover` 失败现同步记录错误分类和连续失败 | 统一健康快照已落地，主机测试断言健康计数；2026-11-24 补齐 LD2410C 恢复失败健康状态。 |
| M0-P1-12 | CLOSED | `firmware/tests/run_driver_checks.ps1` 串起 16 项主机测试、旧回退覆盖率门禁、生产传感器覆盖率门禁和 `run_sensor_static_checks.ps1`；2026-11-24 全量运行通过；节点主机 8/8，生产传感器合并覆盖率 core 100.00/97.77、aht21 95.16/91.43、bh1750 97.73/97.06、bmp280 96.35/95.83、mpu6050 94.33/92.31、ens160 94.63/93.66、ld2410c 95.84/88.84；7 个传感器 cppcheck 全通过 | 主机测试、fake I2C HAL、覆盖率与静态检查入口均存在并可重复运行；生产传感器不再只有分散测试而没有统一门禁。 |

复核结论：

- P0-01 已关闭（节点 A 继电器迁移到 `iot_actuator_relay`）；
  2026-11-24 又发现并关闭 P0-04（继电器初始化前预置 OFF，消除
  低有效继电器上电瞬间吸合窗口）和 P0-05（蜂鸣器初始化前预置
  静音，消除节点 B 每次上电误鸣），以及 P0-06（蜂鸣器关闭写失败
  后持续重试，避免最长鸣响保护被绕过），因此 **P0/P1 已清零**；
- P1-01 至 P1-12 中，除 P1-05、P1-09 为有证据的策略重定义外，其余均关闭；
- 2026-11-28 已完成冷启动 5/5、I2C 总线 2/2、雷达 2/2；用户决定
  舵机移出本轮范围。2026-11-29 8 h 复测 PASS。复评分 **96/100**，
  M5 达到 90 分门槛。

## 6. 90 分评分表（保守预评分）

| 维度 | 分值 | 预评分 | 依据 | 扣分原因 |
|---|---:|---:|---|---|
| 接口、分层与资源所有权 | 15 | 15 | 12 个生产驱动统一生命周期；SSD1306 已补齐 probe/recover/get_health；节点 A 继电器已接入 `iot_actuator_relay` | 无；P0-01 已关闭 |
| 功能和数据正确性 | 20 | 19 | 数据手册向量、CRC、量程、错误 ID、ENS160 状态机、LD2410C 分帧均通过 | MPU6500 温度换算目前只有主机向量，缺真机对比 |
| 故障恢复与并发安全 | 15 | 14 | I2C 重建、OLED 释放、UART 重同步、看门狗均有实测；I2C 总线级 2/2 覆盖 5 个传感器，雷达 UART 2/2 | 执行器掉电/供电跌落恢复未逐项实测；MG90S 已按用户决定移出范围 |
| 自动化测试与覆盖率 | 20 | 20 | 16 项主机测试、节点 SSD1306 生命周期测试、执行器覆盖率门禁、旧回退覆盖率门禁、生产传感器覆盖率统一门禁 | 无；生产传感器覆盖率门禁已补齐 |
| 真实硬件与长测 | 20 | 18 | 24 h DEGRADED 已被用户接受（采样 99.80%、APS 99.55%、无重启/黑障）；**8 h 复测 PASS（2026-11-29：0 复位/0 黑障、APS 99.20%、覆盖 28775/28800 s）**；冷启动 5/5；I2C 总线 2/2；雷达 2/2；继电器、风扇、蜂鸣器、WS2812 E3 全部确认（2026-11-28，蜂鸣器 VCC 必须 3.3V）；继电器 50 次真实触点 100/100 ACK success；动作矩阵、安全默认、故障注入、22.66 h 节点侧数据 | 缺风扇转速/WS2812 亮度定量记录；MG90S 已移出范围 |
| 文档、诊断与可维护性 | 10 | 10 | 接线、交接、健康快照、故障日志齐全；`NODE_DRIVER_HARDWARE_LIMITS_2026-11-22.md` 已合并引脚、电源、已知限制和替换器件说明；本文补齐 API 冻结 | 无 |
| **合计** | **100** | **96** |  | **已达到 90 分门槛，P0/P1 清零，M5 已签字** |

说明：分数按“有证据才给分”计算。2026-11-28 午间复评为 93 分；
同日 `8bd7273` 按继电器 50 次与 E3 证据把表格更新为 95 分，
以表格口径为准。2026-11-29 8 h 复测 PASS 后，真实硬件与长测项
17→18，总分 **96/100**。仍保留 4 分扣减：MPU6500 温度真机对比
1 分、执行器掉电恢复 1 分、风扇转速/WS2812 亮度定量 2 分。

## 7. 复评后的剩余工作与签字收口

2026-12-13 签字收口结论：

- 评分 **96/100**，P0/P1 清零；
- `backups/m5-evidence-summary-20261128-120938/summary.json`：
  `ready_for_signoff=true`，阻断 0 项；
- 8 h 复测 PASS（`backups/long-test-20261129-8h/`）；
- MG90S 按用户决定移出本轮，不作为签字条件。

已完成，不再阻断：

1. **P0-01 / P0-04 / P0-05 / P0-06（2026-11-24 关闭）**
   - 节点 A 继电器迁移到 `iot_actuator_relay`，启动预置 OFF；
   - 蜂鸣器启动预置静音、关闭失败持续重试；
   - `node_relay_config` 通过，节点 A/B 构建通过，cppcheck 0 告警。
2. **24 h 长测（已完成，用户已接受 DEGRADED）**
   - 覆盖 86,193 s，采样 99.80%、APS 99.55%；
   - 无重启/黑障，heap 稳定，栈 38.6%；
   - 21:51 集中事件与误关 Codex 重合，已记录为主机侧干扰。
3. **生产传感器覆盖率统一门禁（2026-11-24）**
   - 七个模块全部达到行 ≥90%、分支 ≥85%，已接入
     `run_driver_checks.ps1`。
4. **冷启动与断线重插（2026-11-28 完成）**
   - 冷启动 5/5：`backups/m5-cold-start-20261124-230323/`；
   - I2C 总线 2/2：`backups/m5-bus-replug-20261126-225846/`；
   - 雷达 UART 2/2：`backups/m5-replug-radar-20261128-113423/`；
   - 汇总：`backups/m5-evidence-summary-20261128-120938/`，阻断 0 项。
5. **文档收口（2026-11-28 确认）**
   - `docs/NODE_DRIVER_HARDWARE_LIMITS_2026-11-22.md` 已合并引脚、
     电源、已知限制和替换器件说明；
   - 执行器动作矩阵与故障注入报告已完成。

签字后仍建议补做（不影响 90 分门槛）：

1. **节点 B 执行器 E3 物理确认**：继电器吸合和风扇转动已由用户于
   2026-11-28 目视确认；剩余蜂鸣器发声、WS2812 灯色。
2. ~~继电器 50 次真实触点动作~~（已完成：2026-11-28 节点 B
   100/100 ACK success，`backups/m3-relay-20261128-135038/`）。
3. **MPU6500 温度真机对比**：与 AHT21 同环境温度交叉核对。
4. ~~8 h 复测~~（**已完成 2026-11-29：PASS**，0 复位/0 黑障，
   APS 99.20%，`backups/long-test-20261129-8h/`）。
5. **MG90S 舵机**：按用户 2026-11-28 决定移出本轮范围；恢复外部 5V
   后再单独验收，不作为 M5 签字条件。

Zigbee 断链专项已补齐：节点 A 复位/重入网 3/3
（`backups/m5-zigbee-rejoin-20261128-124948/`），RF 父节点丢失
PASS(E4)（`backups/m5-zigbee-parent-loss-20261128-130100/`）；
执行器无命令重放由网关重启专项 FI-11 覆盖。

## 8. 本轮边界

- 初版只改文档；同日补充 SSD1306 接口时修改了节点驱动与主机测试，
  详见 `docs/HANDOFF_2026-11-22.md` 第十五节。
- 未改业务、未改云后端和前端。
- 未打开串口、未烧录、未擦 NVS/Zigbee、未操作宿主机 WLAN。
- 未读取 `.env`、`wifi_secrets.h`、`mqtt_secrets.h`。
- 未 push、未部署。
