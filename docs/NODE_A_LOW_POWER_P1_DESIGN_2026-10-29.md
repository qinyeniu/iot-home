# 节点 A 低功率运行改造方案（阶段一：浅睡眠 + 外设门控）

- 更新日期：2026-10-29
- 适用固件：`firmware/node_zigbee`（节点 A：综合传感器节点，ESP32-C6 SuperMini）
- 目标：在不破坏现有功能（传感器上报、雷达、OLED、Zigbee 组网/保活/下行命令）的前提下，降低节点 A 平均功耗
- 本轮范围：**仅阶段一（P1）**：浅睡眠/降频 + 外设门控；**不做**深睡眠（P2 留待后续）

---

## 0. 与既有低功耗文档的关系

- `docs/ZIGBEE_LOW_POWER_DESIGN.md`（2026-09-26）面向**独立电池节点** `firmware/node_battery_sensor`，结论是「现网组合节点不替换、不烧录」。
- 本轮是**用户明确要求**在**当前组合节点 A（node_zigbee）** 上增量实现阶段一浅睡眠，不重写固件、不改变节点角色。
- 两者不冲突：独立电池节点继续走 SED + 深睡产品化路线；本轮组合节点 A 先做「常供电前提下的浅睡眠降耗」，为后续电池化积累实测数据。
- 阶段二（深睡眠 + Zigbee sleepy end device）将与独立电池节点方案合并评估，不在本轮实现。

---

## 1. 节点 A 实际硬件清单（用户确认，2026-10-29）

节点 A 实际拥有的外设：

| 外设 | 接口 | I2C 地址 | 供电 |
|---|---|---|---|
| ENS160 + AHT21 二合一（温湿度 + TVOC/eCO2/AQI） | I2C | ENS160=0x53、AHT21=0x38 | 3.3V 常供 |
| MPU6050 六轴 | I2C | 0x68 | 3.3V 常供 |
| BMP280 大气压强 | I2C | 0x76 | 3.3V 常供 |
| BH1750 光照 | I2C | 0x23 | 3.3V 常供 |
| LD2410C 人体雷达（5.8G，UART） | UART | — | 5V 常供 |
| SSD1306 OLED 0.96 寸 | I2C | 0x3C | 3.3V 常供 |

**节点 A 没有按钮、没有继电器开关**。当前固件中的 `button_task`（GPIO5）和继电器（GPIO4）相关代码属于历史遗留/模板残留，本轮删除按钮相关代码；继电器 GPIO4 保持释放态（高电平）即可，不作为功能。

---

## 2. 当前 6 个常驻任务的耗电来源梳理

节点 A 当前 `app_main` 创建 6 个常驻任务（`firmware/node_zigbee/main/main.c` L3218-3226）：

| 任务 | 优先级 | 周期/行为 | 主要耗电来源 | P1 处理 |
|---|---|---|---|---|
| `rf-power` | 5 | `xTaskNotifyWait(..., 60s)`，被网关 RF 命令/APS 失败/定时器唤醒 | 常驻等待；被唤醒后 Zigbee APS 收发 | 维持（命令面必须常驻） |
| `sensor` | 5 | 每 `SENSOR_INTERVAL_MS=10s` 采样 ENS160/AHT21/BH1750/BMP280/MPU6050 + ZCL 上报 | **I2C 总线每 10s 活跃一次**、传感器测量电流、Zigbee 上报射频 | **是（P1 核心）**：拉长采样间隔到 **3 分钟（180s）** + 采样间隙浅睡眠 |
| `radar-sample` | 4 | 每 500ms 读 LD2410C UART | **UART 每 500ms 唤醒 CPU**、雷达模块本身常供电（5V） | **保持持续监控**：雷达需一直工作以保证有人经过能检测到；P1 保持 500ms 轮询，供电门控留待 P2 |
| `zigbee` | 5 | `esp_zb_main_loop_iteration()` + `vTaskDelay(100ms)`，ZED `rx_on_when_idle=true` | **ZED 接收器常开（最大耗电点）**、100ms 轮询唤醒 | 本轮**不动 rx_on_when_idle**（保持 true），仅利用 tickless idle 让 CPU 空闲时进 light sleep |
| `button` | 4 | 每 20ms 轮询 GPIO5 | 常驻 20ms 轮询 | **删除**：节点 A 无按钮 |
| `oled` | 3 | 每 2s 刷新 SSD1306（I2C 0x3C） | **OLED 显示常亮 + 每 2s I2C 活跃** | P1 拉长刷新到 5s；深睡阶段可关闭 |

**结论**：常供电前提下，最大可控耗电点依次为：
1. Zigbee ZED 接收器常开（`rx_on_when_idle=true`）—— 但关闭会影响入网/保活/网关下行，**本轮保持 true**，只通过 tickless idle 让 Zigbee 空闲时 CPU 自动进 light sleep；
2. 传感器 10s 周期采样 + I2C 活跃；
3. OLED 每 2s 刷新；
4. 雷达 UART 每 500ms 轮询（必须持续，P1 不动）；
5. button 每 20ms 轮询（删除）。

P1 通过「拉长周期 + 浅睡眠 + 删除 button」覆盖 2/3/5，Zigbee 接收器功耗留给 P2（SED + `rx_on_when_idle=false` + 父节点缓存下行）解决。

---

## 3. 分阶段低功耗方案

### 阶段一（P1，本轮）：浅睡眠/降频 + 外设门控

- 启用 ESP-IDF Power Management（`CONFIG_PM_ENABLE=y`）+ FreeRTOS tickless idle（`CONFIG_FREERTOS_USE_TICKLESS_IDLE=y`）
- 配置 `esp_pm_config_t.light_sleep_enable = true`，CPU 空闲时自动进 light sleep
- 传感器任务改为「周期唤醒采样 → 立即休眠」，`SENSOR_INTERVAL_MS` 10s → **180s（3 分钟）**
- OLED 刷新 2s → 5s（可配置）
- **删除 button_task 及 GPIO5 初始化**（节点 A 无按钮）
- 雷达 UART 轮询保持 500ms（持续监控，保证有人经过能检测到）
- 在传感器采样间隙主动调用 `esp_light_sleep_start()` 浅睡眠（需确保 Zigbee 栈可容忍、I2C/UART 状态可恢复）
- 加日志：每次睡眠/唤醒时长、`esp_sleep_get_wakeup_cause()`、RTC 计数器
- **不动** `esp_zb_set_rx_on_when_idle(true)`，保持 ZED 接收器常开以保护入网/保活/下行

### 阶段二（P2，后续）：深睡眠 + Zigbee Sleepy End Device

- 与独立电池节点方案合并：`esp_zb_set_rx_on_when_idle(false)` + ZBOSS sleep（`zb_esp_sleep_init/process`）
- 传感器任务完成后进入 deep sleep，定时唤醒（RTC timer）或 GPIO 唤醒（雷达）
- 入网/保活/下行命令依赖父节点缓存 + 周期性 poll
- 需要实测 secure rejoin 能耗与稳定性后再实施

---

## 4. ESP32-C6 深睡/浅睡能力（sdkconfig 已确认）

`sdkconfig` 关键配置现状：

| 配置 | 当前值 | 说明 |
|---|---|---|
| `CONFIG_SOC_LIGHT_SLEEP_SUPPORTED` | `y` | 支持浅睡眠 |
| `CONFIG_SOC_DEEP_SLEEP_SUPPORTED` | `y` | 支持深睡眠 |
| `CONFIG_SOC_GPIO_DEEP_SLEEP_WAKE_VALID_GPIO_MASK` | `0` | GPIO 深睡唤醒有效掩码为 0（需查具体引脚） |
| `CONFIG_SOC_GPIO_DEEP_SLEEP_WAKE_SUPPORTED_PIN_CNT` | `8` | 支持 8 个 GPIO 深睡唤醒引脚 |
| `CONFIG_PM_ENABLE` | **未设置** | **本轮需启用** |
| `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP` | `y` | 浅睡眠时 CPU 下电 |
| `CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP` | **未设置** | 浅睡眠时外设不下电（I2C/UART 状态保持，利于恢复） |
| `CONFIG_FREERTOS_USE_TICKLESS_IDLE` | **未设置** | **本轮需启用** |
| `CONFIG_FREERTOS_HZ` | `100` | tick 100Hz |

**浅睡眠能力**：
- light sleep 下 CPU 停止、大部分数字外设时钟停止，但 RAM 保持；
- 唤醒源：定时器（PM 自动）、GPIO、UART；
- 由于 `CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP` **不启用**，I2C/UART 外设寄存器状态在浅睡眠期间保持，唤醒后无需重新初始化，对 Zigbee 栈和传感器恢复最安全。

**深睡眠能力**：
- RTC 定时器 + GPIO 唤醒；
- 深睡会丢失 RAM，需从 Flash 重启，Zigbee 网络状态依赖 NVRAM secure rejoin。

P1 只用 light sleep，不触碰 deep sleep。

---

## 5. 外设供电控制分析（硬件接线）

依据 `docs/ESP32C6_NODE_AB_WIRING_2026-10-22.md` 节点 A 接线：

| 外设 | 供电 | 电源是否软件可控 | P1 处理 |
|---|---|---|---|
| ENS160 + AHT21 | 3.3V 常供 | **否**（模块 VIN 直接接 C6 3.3V） | 不采样 + I2C 总线空闲 |
| BH1750 | 3.3V 常供 | **否** | 不采样 + 总线空闲 |
| BMP280 | 3.3V 常供 | **否** | 不采样 + 总线空闲 |
| MPU6050 | 3.3V 常供 | **否** | 不采样 + 总线空闲 |
| LD2410C 雷达 | **5V 常供** | **否**（VCC 直接接 5V，无 GPIO 负载开关） | 保持 UART 持续轮询（持续监控）；硬件门控留待 P2 |
| SSD1306 OLED | 3.3V 常供 | **否** | 拉长刷新间隔；深睡阶段关闭 |
| 继电器模块 | 5V 常供 | GPIO4 控制（低电平吸合） | 节点 A 无继电器功能，GPIO4 保持高电平释放 |
| 板载 WS2812 | 板载 3.3V | GPIO8 可控制 | 可加关闭逻辑（可选，本轮不动） |

**结论**：当前硬件**没有**为传感器/雷达/OLED 提供软件可控的电源开关（无负载开关/MOSFET）。因此 P1 无法真正「断电」外设，只能：
1. 拉长采样/刷新周期，减少外设活跃时间；
2. 采样间隙让 I2C 总线空闲（不发起事务）；
3. 浅睡眠期间依赖 `CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP` **不启用**，外设寄存器保持，唤醒后直接可用。

真正的外设供电门控（负载开关）需要在 P2 硬件改造时增加（例如传感器 3.3V 经 GPIO 控制的 P-MOSFET，雷达 5V 经 GPIO 控制的负载开关），本轮只做软件侧能做的部分。

---

## 6. 阶段一代码实现设计（增量修改 main.c）

### 6.1 新增配置宏

```c
// 低功率 P1：采样/刷新周期拉长（默认值，可后续调）
#define SENSOR_INTERVAL_MS      180000  // 原 10000；3 分钟（用户确认）
#define OLED_REFRESH_MS         5000    // 原 2000
#define LIGHT_SLEEP_MAX_MS      500     // 单次主动浅睡眠最长时长（受雷达 500ms 轮询约束，保持短睡）
```

雷达轮询保持 500ms（`radar_sample_task` 现有值），不降低。

### 6.2 电源管理初始化（app_main 开头）

```c
#include "esp_pm.h"

static esp_err_t power_management_init(void)
{
    esp_pm_config_t pm_config = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .light_sleep_enable = true,
    };
    return esp_pm_configure(&pm_config);
}
```

### 6.3 主动浅睡眠助手（sensor_task 采样间隙调用）

```c
#include "esp_sleep.h"

static void low_power_light_sleep(uint32_t max_sleep_ms)
{
    int64_t t_before = esp_timer_get_time();
    esp_light_sleep_start();
    int64_t t_after = esp_timer_get_time();
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    ESP_LOGI(TAG, "LIGHT_SLEEP: slept=%lld ms wake_cause=%d rtc=%lld",
             (t_after - t_before) / 1000, (int)cause,
             (long long)esp_timer_get_time());
}
```

### 6.4 任务改动

- `sensor_task`：`SENSOR_INTERVAL_MS` 10s→**180s**；采样完成后调用 `low_power_light_sleep()`（例如 500ms，受雷达 500ms 轮询约束），使 CPU 在下一个 tick 前进入浅睡眠；
- `radar_sample_task`：保持 500ms 轮询（持续监控，不改）；
- `oled_task`：`OLED_REFRESH_MS` 2s→5s；
- **删除 `button_task`** 及 app_main 中 GPIO5 按键初始化；
- `zigbee_task`：**保持不变**（`rx_on_when_idle=true`），仅依赖 tickless idle 自动睡眠。

### 6.5 sdkconfig.defaults 增加

```
CONFIG_PM_ENABLE=y
CONFIG_FREERTOS_USE_TICKLESS_IDLE=y
CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP=n
```

### 6.6 日志验证

- 每次浅睡眠打印 `slept=xx ms wake_cause=yy rtc=zz`；
- 通过日志统计：唤醒原因（定时器/GPIO/UART）、实际睡眠时长占比；
- 用万用表/功率分析仪实测平均电流（如有），否则用日志推算占空比。

---

## 7. 风险与缓解

| 风险 | 缓解 |
|---|---|
| 浅睡眠期间 Zigbee 栈崩溃 | 保持 `rx_on_when_idle=true`；`CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP=n` 保持外设状态；先短睡（≤500ms）验证 |
| I2C 总线状态不可恢复 | 浅睡眠不外设下电，I2C 寄存器保持；若仍有问题，唤醒后调用 `i2c_master_bus_reset()`（已有恢复路径） |
| UART 雷达丢配置 | 浅睡眠不外设下电，UART 寄存器保持；雷达配置在 sensor_task 中已有重试逻辑 |
| 网关下行命令延迟 | 本轮保持 `rx_on_when_idle=true`，接收器常开，下行不受影响 |
| 传感器数据实时性下降 | 3 分钟采样用于长期监测；雷达保持 500ms 持续监控，存在检测不漏报 |

---

## 8. 本轮不做

- 不修改 `esp_zb_set_rx_on_when_idle(true)`；
- 不做 deep sleep；
- 不烧录/不部署（仅编译验证）；
- 不修改密码文件；
- 不 `git add -A`。


## 9. P1 实施记录（2026-10-29 编译验证通过）

- 代码已按 6.1-6.5 增量修改 `firmware/node_zigbee/main/main.c`（未重写）。
- `LIGHT_SLEEP_MAX_MS` 最终定为 **500ms**（原设计 5000ms）：因 `radar_sample_task` 每 500ms 唤醒 CPU，主动浅睡眠上限取 500ms 可被雷达 tick 容忍；更长的空闲由 FreeRTOS tickless idle 在 `xTaskNotifyWait` 剩余约 179.5s 内自动补足。
- 编译验证：`idf.py build` 通过，`iot-home-zigbee-node.bin` = 0xe93d0（app 分区 37% 空闲）；唯一警告为既有的 `esp_zb_main_loop_iteration is deprecated`，与本次改动无关。
- 未烧录、未部署、未改密码文件、未 `git add -A`。

## 10. 调试模式（方案 1，2026-10-29 追加）

### 10.1 背景
- ESP32-C6 的 USB-Serial/JTAG 在 light sleep 期间不可用（C6 无 USB 唤醒 API），导致：
  - 串口大部分时间静默，LIGHT_SLEEP 日志和传感器上报日志难以捕获；
  - 打开串口可能触发复位，且浅睡眠下 esptool 无法稳定连接。
- 用户决定：**当前先配置「方案 1 调试模式开关」**；**后续版本稳定后切换为「方案 2（唤醒后加短暂日志冲刷延迟）」**。

### 10.2 实现
- 新增 irmware/node_zigbee/main/Kconfig.projbuild：
  - CONFIG_NODE_A_DEBUG_MODE（bool，默认 n = 低功耗模式）。
- main.c power_management_init()：
  - #ifdef CONFIG_NODE_A_DEBUG_MODE → .light_sleep_enable = false（仅降频，不浅睡眠，串口持续可用）；
  - #else → .light_sleep_enable = true（低功耗浅睡眠）。
  - 启动日志打印当前模式：POWER: debug mode ON / low-power mode。
- main.c low_power_light_sleep()：
  - #ifdef CONFIG_NODE_A_DEBUG_MODE → 直接返回（不主动浅睡眠）；
  - #else → 原有 500ms 浅睡眠逻辑。
- sdkconfig.defaults：追加 # CONFIG_NODE_A_DEBUG_MODE is not set（默认低功耗）。

### 10.3 使用方式
- 默认编译 = 低功耗模式（浅睡眠 + tickless idle，串口大部分静默）。
- 需要串口调试时：idf.py menuconfig → Node A Low Power → Debug mode → y，重新编译烧录。
  - 调试模式下 CPU 保持最大频率、不浅睡眠，串口始终可读。

### 10.4 后续切换方案 2（稳定后）
- 待低功耗固件稳定、不再需要频繁串口调试后：
  1. 移除 CONFIG_NODE_A_DEBUG_MODE 调试模式开关（删除 Kconfig.projbuild 及相关 #ifdef）；
  2. 在 low_power_light_sleep() 唤醒后加短暂 TaskDelay(pdMS_TO_TICKS(50))，让 LIGHT_SLEEP 日志和传感器上报日志可靠冲刷到 USB 串口；
  3. 功耗影响：每 180s 多 50ms 活跃 ≈ 0.03% 占空比，可忽略。
- 切换时机：以本项目交接文档 docs/HANDOFF_2026-10-29.md 中的验证记录为准（连续多轮 3 分钟上报稳定、无 I2C/UART/Zigbee 异常）。

### 10.5 编译验证（2026-10-29 22:10）
- idf.py build 通过（IDF_SKIP_CHECK_SUBMODULES=1 跳过 ESP-IDF git submodule 检查）。
- 产物：iot-home-zigbee-node.bin = 0xe9450（955472 B），app 分区 37% 空闲。
- CONFIG_NODE_A_DEBUG_MODE 默认未设置（低功耗模式）。
- 注意：ESP-IDF 5.5.4 在 bootloader 子项目 CMake 时可能因 git submodule 结构报 fatal；设置 IDF_SKIP_CHECK_SUBMODULES=1 可跳过。