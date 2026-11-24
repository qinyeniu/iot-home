# 驱动 API 冻结说明与成熟度预评分（2026-11-22）

状态：**M5 预检，未签字**

冻结基线：`d6a94eb test(node-zigbee): cover legacy sensor fallback fault paths`

2026-11-22 补充：节点 SSD1306 已补齐 `probe/recover/get_health`，
接口预评分由 85 调整为 87。本文档不烧录、不 push，
不进入规则联动或云端业务。

## 1. 结论

- 12 个生产驱动和 I2C 总线均已具备统一生命周期接口，可以冻结。
- 节点 SSD1306 已补齐 `probe/recover/get_health`；显示驱动没有 `read`，
  因为显示不产生传感器样本，明确记为 N/A。
- 唯一签名差异是 LD2410C `read()` 多一个 `timeout_ms`。
- 当前预评分 **87/100**，未达到计划要求的 90 分，不能做 M5 签字。
- 差的 3 分仍主要来自真实硬件项：24 h 为 DEGRADED（待验收口径确认）、
  舵机物理动作未验证、冷启动/断线重插次数不足。补文档或补主机测试
  不能替代这些证据。

> 2026-11-24 更新：24 h 长测已完成（`backups/long-test-20261123-24h-run2/`），
> 结论 **DEGRADED**，但采样 99.80%、APS 99.55%、无重启/黑障、
> 栈 38.6% 等定量门槛满足。35 次 APS 失败中 10 次集中在 21:51:13，
> 同时 1 次 rejoin failure，节点重新入网但 uptime 未复位，
> 时间与误关 Codex 重合。预评分暂保持 87，待“DEGRADED 是否计为
> 24 h 通过”的验收口径和剩余硬件项完成后复核。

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
| 整链路 24 h 验收（2026-11-24） | **DEGRADED**：覆盖 86,193 s，采样 99.80%、APS 99.55%，无重启/黑障；21:51 一次主机侧干扰簇导致 10 次 APS 失败 + 1 次 rejoin，节点未复位 |
| 8 h 复测（2026-11-20） | **DEGRADED**：节点 21,461 次 Rejoin failure，未进入业务上报 |
| 舵机 | 命令链路 ACK 通过，物理动作未验证（硬件无法驱动） |

### 5.3 缺陷清单状态

- 按现有交接记录，M0 的 P1-01 至 P1-12 均已对应修复。
- 本轮没有逐条重放 P1 证据，因此本文不声称“P1 已清零”。
- M5 签字前必须做一次 P0/P1 逐条复核，并把证据链接写回本文件。

## 6. 90 分评分表（保守预评分）

| 维度 | 分值 | 预评分 | 依据 | 扣分原因 |
|---|---:|---:|---|---|
| 接口、分层与资源所有权 | 15 | 15 | 12 个生产驱动统一生命周期；SSD1306 已补齐 probe/recover/get_health；业务不直接操作外设 | 无 |
| 功能和数据正确性 | 20 | 19 | 数据手册向量、CRC、量程、错误 ID、ENS160 状态机、LD2410C 分帧均通过 | MPU6500 温度换算目前只有主机向量，缺真机对比 |
| 故障恢复与并发安全 | 15 | 13 | I2C 重建、OLED 释放、UART 重同步、看门狗均有实测 | 每个传感器 20 次断线/重插未完成；舵机供电跌落未测 |
| 自动化测试与覆盖率 | 20 | 19 | 16 项主机测试、节点 SSD1306 生命周期测试、执行器覆盖率门禁、旧回退覆盖率门禁 | 生产传感器覆盖率未做成单一门禁脚本 |
| 真实硬件与长测 | 20 | 12 | 动作矩阵、安全默认、故障注入、22.66 h 节点侧数据 | 无一次通过的 24 h；8 h 复测失败；舵机物理未验证；冷启动 30 次未完成 |
| 文档、诊断与可维护性 | 10 | 9 | 接线、交接、健康快照、故障日志齐全；本文补齐 API 冻结 | 缺一份合并的引脚/电源/已知限制/替换器件说明 |
| **合计** | **100** | **87** |  | **未达到 90，不能 M5 签字** |

说明：分数按“有证据才给分”计算。22.66 h 节点侧数据只能证明驱动采样稳定，
不能替代整链路 24 h 验收，因此第 5 项没有按满分计。

## 7. 距离 90 分的剩余工作

按优先级排序，完成前三项预计可到 92–93 分：

1. **24 h 长测通过（约 +4 分）**
   - 三块板保持 USB 不动、电脑不休眠；
   - 节点 `DATA`/APS 成功率 ≥99%；
   - 网关 `MQTT -> .../telemetry` 持续增长；
   - 无 WDT、panic、断言、异常重启，heap 不持续下降。
2. **舵机物理验收（约 +1 分）**
   - 外部 5 V 供电、共地、确认电平兼容；
   - 500/1500/2500 us 三点重复定位；
   - 断电/复位后回到 1500 us 安全姿态。
3. **冷启动与断线重插（约 +0.5 分）**
   - 冷启动 30 次；
   - 每个传感器 20 次断线/重插，恢复时间 ≤3 个采样周期。
4. **文档收口（约 +0.5 分）**
   - 合并引脚、电源、已知限制、替换器件说明；
   - 汇总执行器动作矩阵与故障注入报告；
   - 逐条复核 P0/P1 并附证据。

## 8. 本轮边界

- 初版只改文档；同日补充 SSD1306 接口时修改了节点驱动与主机测试，
  详见 `docs/HANDOFF_2026-11-22.md` 第十五节。
- 未改业务、未改云后端和前端。
- 未打开串口、未烧录、未擦 NVS/Zigbee、未操作宿主机 WLAN。
- 未读取 `.env`、`wifi_secrets.h`、`mqtt_secrets.h`。
- 未 push、未部署。
