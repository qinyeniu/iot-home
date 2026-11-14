# IoT-Home 节点底层驱动基线（M0）

日期：2026-11-14（Asia/Shanghai）

状态：M0 第一轮基线冻结。本文只记录现状、评分口径、缺陷和最小测试骨架，
不代表 M0 已完成，也不进入 M1 实现。

## 1. 本轮结论

- 已检查工作区：当前有 3 个已跟踪文件处于未提交修改状态，另有大量历史
  未跟踪日志、备份和构建目录。
- 已核对节点 A/B 现有驱动、节点 A 的 `main.c` 内联实现和现有主机测试。
- 已按 LD2410C 数据手册 V1.00 确认 `ld2410c_uart.c` 的帧偏移候选修改
  正确，保留该修改，未回滚。
- 已建立节点 A 的首个主机测试骨架，直接包含生产解析器并验证
  `F4 F3 F2 F1` 目标基本信息帧。
- 当前基线估算约 26/100；主要缺口不是单个寄存器读写，而是驱动契约、
  错误 ID 拒绝、故障恢复、统一健康状态和自动化测试。

## 2. 硬件与资源所有权基线

### 2.1 节点 A

| 器件 | 接口/地址 | ESP32-C6 引脚 | 供电 | 电平/默认 | 当前代码位置 |
|---|---|---|---|---|---|
| AHT21（ENS160 模块自带） | I2C `0x38` | SDA=IO2、SCL=IO3 | 3.3V | 原独立 AHT20 已拆下 | `main.c` 内联 AHT20 路径 |
| BH1750 | I2C `0x23` | SDA=IO2、SCL=IO3 | 3.3V | ADDR 悬空；连续 H 分辨率 `0x10` | `main.c` 内联 |
| BMP280 | I2C `0x76` | SDA=IO2、SCL=IO3 | 3.3V | CSB 接 3.3V、SDO 接 GND | `components/sensors/bmp280.c` |
| ENS160 | I2C `0x53` | SDA=IO2、SCL=IO3 | 3.3V | 模块默认地址 | `components/sensors/ens160.c` |
| MPU6050 | I2C `0x68` | SDA=IO2、SCL=IO3 | 3.3V | AD0 接 GND | `components/sensors/mpu6050.c` |
| LD2410C UART | UART0，256000 8N1 | 雷达 TX→IO14（ESP RX）；雷达 RX→IO20（ESP TX） | 5V | 3.3V TTL；C6 控制台走 USB Serial/JTAG | `components/sensors/ld2410c_uart.c` |
| LD2410C OUT | GPIO 输入 | IO0 | 5V 模块供电 | 高=有人 | `components/sensors/ld2410c.c` |
| 继电器 | GPIO 输出 | IO4 | 3.3V 模块 | 低电平吸合；启动先拉高 | `main.c` 内联 |
| OLED SSD1306 | I2C `0x3C` | SDA=IO2、SCL=IO3 | 3.3V | 与传感器共享 I2C0 | `components/sensors/ssd1306.c` |

节点 A 的 I2C 总线由 `firmware/node_zigbee/main/main.c` 创建和拥有，当前
只显式创建 AHT20/BH1750 两个设备句柄；BMP280、ENS160、MPU6050 在
`sensor_task` 中懒初始化。OLED 由独立任务共享同一总线。

### 2.2 节点 B

当前工作区没有 `firmware/node_control`。节点 B 的执行器代码位于
`firmware/node_switch_zigbee/main/main.c`，尚未拆成独立驱动组件。

| 执行器 | 引脚 | 供电 | 有效电平/安全状态 | 当前实现 |
|---|---|---|---|---|
| 继电器 | IO4 | 3.3V | 低电平吸合；默认释放（高） | `node_switch_zigbee/main/main.c` 内联 |
| 蜂鸣器 | IO1 | 5V | 低电平响；默认静音（高） | 内联 |
| L9110 风扇 | INA=IO6、INB=IO7 | 5V | 低电平有效；两路同时高=停止 | 内联 |
| MG90S 舵机 | IO0 | 5V 外部，必须共地 | 50Hz，500–2500us；安全姿态待定义 | 内联 LEDC |
| 板载 WS2812 | IO8 | 板载 | GRB/RMT；启动应熄灭或进入定义状态 | 内联 RMT |

### 2.3 资源所有权

- `I2C_NUM_0`：节点 A 传感器与 OLED 共享，当前没有统一总线互斥/引用计数。
- `UART_NUM_0`：由 LD2410C UART 驱动独占，控制台使用 USB Serial/JTAG。
- `GPIO4`：节点 A 继电器；`GPIO0`：雷达 OUT；节点 B 复用为舵机信号。
- 当前没有统一的设备句柄所有权和重建顺序，总线重建时各驱动句柄的生命周期
  由 `main.c` 手工维护。

## 3. LD2410C 帧偏移候选修改确认

### 3.1 数据手册帧布局

依据 `tools/tests/ld2410c_protocol_full.txt` 中数据手册 V1.00 第 17–18 页：

| 相对帧首偏移 | 字段 | 说明 |
|---:|---|---|
| 0–3 | 帧头 | `F4 F3 F2 F1` |
| 4–5 | 帧内数据长度 | 小端，目标基本信息为 `0D 00` |
| 6 | 数据类型 | `0x02` 目标基本信息 |
| 7 | 数据区头 | `0xAA` |
| 8 | 目标状态 | 0 无人、1 运动、2 静止、3 运动+静止 |
| 9–10 | 运动目标距离 | 小端，cm |
| 11 | 运动目标能量 | 0–100 |
| 12–13 | 静止目标距离 | 小端，cm |
| 14 | 静止目标能量 | 0–100 |
| 15–16 | 探测距离 | 小端，cm |
| 17 | 数据区尾 | `0x55` |
| 18 | 校验 | `0x00` |
| 19–22 | 帧尾 | `F8 F7 F6 F5` |

总长 23 字节，与 `LD2410C_UART_FRAME_BODY_LEN=15`、
`LD2410C_UART_FRAME_LEN=23` 一致。

### 3.2 结论

候选修改把目标状态、运动距离、运动能量、静止距离、静止能量、探测距离的
偏移从 `6/7/9/10/12/13` 调整为 `8/9/11/12/14/15`，**与数据手册一致，
应保留**。

原偏移实际指向数据类型 `0x02`、数据区头 `0xAA` 和运动距离低字节，会造成
目标状态、距离和能量整体错位；这不是显示层问题，而是协议解析错误。

### 3.3 已加回归测试

`firmware/node_zigbee/tests/host/test_ld2410c_uart_parser.c` 使用一帧
数据手册布局的黄金帧：

- 目标状态 3；
- 运动距离 150 cm、能量 60；
- 静止距离 80 cm、能量 45；
- 探测距离 150 cm。

测试直接包含生产 `ld2410c_uart.c`，逐字节喂入状态机并断言解析结果；
同时断言上述偏移常量和帧长度。若偏移回退到旧值，测试会失败。

### 3.4 仍未覆盖的协议边界

当前解析器只支持 23 字节目标基本信息帧，尚未校验长度字段、数据类型、
`0xAA`、`0x55` 和校验字节；工程模式长帧、命令 ACK 和错误帧不能可靠区分。
该缺口列入 P1，计划在 M2 的 LD2410C 收口中补纯解析器和模糊测试。

## 4. 驱动评分表（基线估算）

评分维度沿用
`docs/LOW_LEVEL_DRIVER_MATURITY_PLAN_2026-11-14.md` 第 8 节。下表是当前
基线的粗略估算，仅用于跟踪，不作为 M5 验收分数。

| 模块 | 当前实现 | 已有能力 | 关键缺口 | 估算分 |
|---|---|---|---|---:|
| AHT20/AHT21 | `main.c` 内联 + 未使用的 `aht21.c` | 忙位、校准位、CRC、量程、重试 | 无独立驱动契约、probe/recover/health；`aht21.c` 反而缺 CRC/量程 | 35 |
| BH1750 | `main.c` 内联 | 连续 H 模式、超时/总线恢复 | 无 probe/recover/health；饱和样本无标记 | 30 |
| BMP280 | `bmp280.c` | 初始化、校准读取、温压补偿 | 错 ID 仅告警；校准/除零未拒绝；无 recover/health | 25 |
| ENS160 | `ens160.c` | PART_ID、模式、状态、eCO2/TVOC | 错 ID 仅告警；invalid/data_error 不作为错误；无 recover/health | 20 |
| MPU6050 | `mpu6050.c` | WHO_AM_I、唤醒、六轴/温度 | 错 ID 仅告警；量程配置未验证；无 recover/health | 20 |
| LD2410C UART | `ld2410c_uart.c` | 帧偏移已修正、环形缓冲、状态机、超时 | 无长度/类型/校验；全局单例；无 health/recover/deinit/并发保护 | 35 |
| LD2410C GPIO | `ld2410c.c` | 基本输入、有效电平配置 | 无 probe/recover/health；无中断/去抖策略 | 20 |
| SSD1306 | 节点副本 + `common/iot_ssd1306` | 初始化、分块写、重试、共享总线 | 两份实现；节点版无 probe/recover/health；总线重建有竞态 | 40 |
| 继电器（节点 A） | `main.c` 内联 | 安全默认、Zigbee 状态回报 | 无独立驱动/health；命令状态不等于物理确认 | 25 |
| 节点 B 执行器 | `node_switch_zigbee/main/main.c` 内联 | 继电器/蜂鸣器/风扇/舵机/WS2812 基本控制 | 无 `node_control`、无独立驱动、无健康/安全状态测试 | 15 |
| 节点 A 装配 | `main.c` | I2C 重建、懒初始化、Zigbee 上报 | 无统一样本元数据/健康快照；句柄生命周期手工维护 | 25 |

简单平均约 **26/100**。距离 90 分的主要差距集中在接口分层、错误 ID 拒绝、
故障恢复、主机测试和硬件长测，而不是单次读数是否正确。

## 5. 缺陷清单

### P0（阶段级阻断）

| ID | 缺陷 | 证据 | 影响 | 计划 |
|---|---|---|---|---|
| M0-P0-01 | AHT20/BH1750/继电器核心仍内联在 `main.c`，没有统一驱动契约 | `main.c:580`、`main.c:616`、`main.c:680`、`main.c:790` | 无法独立测试、替换、恢复和统一获取健康状态 | M1/M2/M3 |
| M0-P0-02 | 执行器只记录“命令已下发”，没有物理反馈确认 | `main.c:790`、`node_switch_zigbee/main/main.c:96` | 云端/规则可能把 ACK 或命令状态误认为物理动作完成 | M3 |
| M0-P0-03 | 没有 `firmware/node_control` 工程，节点 B 执行器代码内联在 `node_switch_zigbee` | 工作区不存在 `firmware/node_control`；`node_switch_zigbee/main/main.c:511` | 无法形成可维护的执行器驱动交付边界 | M3 |

### P1（进入 90 分前必须清零）

| ID | 缺陷 | 证据 | 影响 | 计划 |
|---|---|---|---|---|
| M0-P1-01 | BMP280 错误芯片 ID 只告警，继续初始化 | `bmp280.c:154` | 错误器件/错接线可能输出伪数据，违反“错误 ID 默认拒绝” | M2 |
| M0-P1-02 | BMP280 校准系数未校验；`dig_p1==0` 时返回 `ESP_OK` 和 0 hPa | `bmp280.c:103`、`bmp280.c:170`、`bmp280.c:194` | 可能上报无效气压而不报错 | M2 |
| M0-P1-03 | ENS160 PART_ID 不匹配只告警 | `ens160.c:74` | 错误器件仍进入标准模式 | M2 |
| M0-P1-04 | ENS160 `STATVALID=0` 或 `DATAERR=1` 时 `ens160_read()` 仍返回 `ESP_OK` | `ens160.c:91`–`ens160.c:119` | 调用方稍有不慎就会把无效空气质量当有效值 | M2 |
| M0-P1-05 | MPU6050 WHO_AM_I 不匹配只告警，且同时容忍 `0x70` | `mpu6050.c:73`–`mpu6050.c:75` | 克隆/错误器件可能被接受 | M2 |
| M0-P1-06 | 独立 `aht21.c` 缺 CRC、校准位、量程和 probe/recover/health，且当前未被节点使用 | `aht21.c:76`–`aht21.c:107` | 直接替换内联实现会行为回退 | M2 |
| M0-P1-07 | LD2410C 解析器只按固定 23 字节切帧，不校验长度/类型/`0xAA`/`0x55`/校验 | `ld2410c_uart.c:116`–`ld2410c_uart.c:121`、`ld2410c_uart.c:178`–`ld2410c_uart.c:194` | 工程模式长帧、噪声和命令 ACK 可能误解析 | M2 |
| M0-P1-08 | LD2410C UART 为全局单例、固定 UART0，无 deinit/health/recover/并发保护；重复 init 即使引脚不同也返回成功 | `ld2410c_uart.c:196`–`ld2410c_uart.c:244`、`ld2410c_uart.c:246`–`ld2410c_uart.c:309` | 多实例、热恢复和故障诊断不可用 | M2 |
| M0-P1-09 | I2C 只在 `ESP_ERR_TIMEOUT` 时 reset，NACK/其他错误不升级；reset 失败只记录日志 | `main.c:562`–`main.c:576` | 总线卡死/从设备掉线后恢复策略不完整 | M1 |
| M0-P1-10 | 总线重建只删除 AHT/BH 设备并删除总线；BMP/ENS/MPU 句柄直接置 NULL，未 deinit，存在内存泄漏；OLED 可能并发使用已删除总线 | `main.c:458`–`main.c:488`、`main.c:3088`–`main.c:3094`、`main.c:3202` | 长期运行内存下降，重建期间有 use-after-free 风险 | M1/M4 |
| M0-P1-11 | 所有传感器都没有统一健康快照（online、last_error、连续失败、统计、最后成功时间） | 各驱动头文件仅 `init/read/deinit` | 无法做节点诊断和 24 小时验收 | M1/M2 |
| M0-P1-12 | 节点驱动没有主机测试、fake I2C HAL 和覆盖率入口 | 现有主机测试主要在 `firmware/common` 和历史网关逻辑 | 修改驱动无法快速回归 | M0/M2 |

### P2（可在对应里程碑收口）

| ID | 缺陷 | 证据 | 计划 |
|---|---|---|---|
| M0-P2-01 | BH1750 饱和值没有状态标记；`0xFFFF` 会得到约 54612 lux 并当作有效值 | `main.c:705`–`main.c:713` | M2 |
| M0-P2-02 | ENS160 温湿度补偿未做范围/NaN 校验 | `ens160.c:121`–`ens160.c:137` | M2 |
| M0-P2-03 | 节点 SSD1306 与 `common/iot_ssd1306` 两份实现，节点版缺 probe/recover/health | `components/sensors/ssd1306.c`、`common/iot_ssd1306/` | M1/M4 |
| M0-P2-04 | 各驱动 `deinit()` 在 `i2c_master_bus_rm_device()` 失败时直接返回，句柄内存泄漏 | `aht21.c:109`、`bmp280.c:198`、`ens160.c:139`、`mpu6050.c:122` | M2 |
| M0-P2-05 | 节点 A 启动扫描只提示 AHT20/BH1750，未按五个地址逐项探测 | `main.c:3323`–`main.c:3329` | M1/M2 |
| M0-P2-06 | 节点固件没有 `-Werror`、静态分析和覆盖率 CI 入口 | 现有构建脚本未包含这些检查 | M0/M5 |
| M0-P2-07 | LD2410C GPIO 驱动没有 probe/recover/health，也没有中断/去抖策略 | `ld2410c.c` 全文件 | M2 |

## 6. 最小主机测试骨架

新增目录：

```text
firmware/node_zigbee/tests/host/
├── CMakeLists.txt
├── run_host_tests.ps1
├── fakes/
│   ├── esp_err.h
│   ├── esp_log.h
│   ├── fake_hal.c
│   ├── fake_hal.h
│   ├── freertos/FreeRTOS.h
│   ├── freertos/task.h
│   ├── driver/uart.h
│   ├── driver/i2c_master.h
│   ├── fake_i2c.c
│   └── fake_i2c.h
├── test_ld2410c_uart_parser.c
├── test_bmp280_contract.c
├── test_ens160_contract.c
├── test_mpu6050_contract.c
└── test_aht21_contract.c
```

设计要点：

- fake HAL 提供最小 `esp_err`、FreeRTOS tick、日志和 UART 符号，不依赖
  ESP-IDF 头文件；
- `fakes/fake_i2c.c` 提供按器件地址/寄存器响应的脚本化 I2C 总线，可注入
  错误芯片 ID、PART_ID、WHO_AM_I、ENS160 状态和 AHT21 数据；
- 测试直接包含生产 `ld2410c_uart.c`，覆盖静态状态机和解析函数；
- CMake 使用 `-Wall -Wextra -Werror`；
- 首个用例覆盖帧长度、六个字段偏移、黄金帧、噪声前缀、半帧、坏帧尾重同步、
  无效帧头和读超时上界；
- 另外四个用例直接链接生产驱动，复现当前缺陷：
  - BMP280 接受错误芯片 ID；
  - ENS160 在 `STATVALID=0` 时仍返回 `ESP_OK`；
  - MPU6050 接受错误 WHO_AM_I；
  - AHT21 接受未校准且 CRC 错误的数据。

四个缺陷用例使用 CTest `WILL_FAIL TRUE` 标记“当前应失败”。因此 `ctest`
显示 5/5 passed 表示：1 个正常回归用例通过，4 个已知缺陷仍可复现；并不表示
四个驱动已经修好。修复驱动后必须删除对应 `WILL_FAIL` 标记，让测试转为正常
通过。

运行命令：

```powershell
powershell -ExecutionPolicy Bypass -File .\firmware\node_zigbee\tests\host\run_host_tests.ps1
```

当前结果：

- `ctest`：`5/5 Passed`（含 4 个 `WILL_FAIL` 已知缺陷用例）；
- 直接运行四个缺陷用例，退出码均为 1，并打印对应 `KNOWN DEFECT`；
- `test_ld2410c_uart_parser` 退出码 0。

该骨架下一步是在 M1/M2 实现修复时逐个移除 `WILL_FAIL`，而不是继续增加
只看日志、不绑定生产代码的测试。

## 7. M0 退出检查

- [x] 记录节点 A/B 引脚、I2C 地址、电平、供电和资源所有权；
- [x] 核对现有驱动、节点装配和测试结构；
- [x] 按数据手册确认 LD2410C 帧偏移候选修改；
- [x] 建立驱动评分表和 P0/P1/P2 缺陷清单；
- [x] 建立可运行的最小主机测试骨架和本地脚本；
- [x] 为当前独立传感器驱动补最小失败用例（AHT21/BMP280/ENS160/MPU6050）；
- [x] fake I2C HAL 与本地主机测试入口；
- [x] M0 退出条件满足：节点固件可构建、主机测试入口可运行、未操作 WLAN/未烧录；
- [ ] BH1750/AHT20 内联路径主机化、节点静态检查/覆盖率脚本（转入 M1/M2）。

## 8. 边界

- 本轮未打开 COM5/COM6/COM7，未烧录，未擦 Flash/NVS/Zigbee，未操作宿主机
  WLAN；
- 未读取 `.env`、`wifi_secrets.h`、`mqtt_secrets.h`；
- 未修改云后端、前端或无关业务代码；
- `docs/ESP32C6_NODE_AB_WIRING_2026-10-22.md` 和
  `server/backend/app/services/rule_dispatch.py` 的用户未提交修改保持原样。

## 9. M1 第一小步：`iot_sensor_core`

新增纯逻辑组件：

```text
firmware/common/iot_sensor_core/
├── CMakeLists.txt
├── include/iot_sensor_core.h
├── iot_sensor_core.c
└── test/
    ├── CMakeLists.txt
    ├── run_host_test.ps1
    └── test_iot_sensor_core.c
```

提供内容：

- `iot_sensor_error_t`：成功、参数、未初始化、总线、超时、CRC、量程、芯片 ID、
  未就绪、协议、不支持、内部错误；
- `iot_sensor_sample_meta_t`：有效性、序号、时间戳和错误码；
- `iot_driver_health_t`：初始化/在线、最后错误、连续失败、读写计数、无效样本、
  恢复次数、总线/超时/CRC/协议分类计数、最后成功/错误/样本时间；
- 健康状态更新函数：初始化、反初始化、成功、失败、恢复尝试/结果；
- 错误码字符串和样本元数据辅助函数。

验证：

- 主机测试 `1/1 Passed`，使用 `-Wall -Wextra -Werror`；
- gcov：行覆盖 `100.00%`（104 行），分支覆盖 `100.00%`（42 个分支），
  达到计划要求的纯逻辑 90%/85% 门槛；
- 未修改任何现有驱动行为，未打开串口、未烧录、未操作 WLAN。

下一步：M1 的 `iot_i2c_bus`，先定义总线所有权、互斥、探测、带界重试、
reset/rebuild 和统计，再补 NACK/超时/连续失败/恢复成功与失败的主机测试。

### 9.1 纳入真实固件编译

为避免“主机测试通过但目标工具链编译失败”，本轮把新组件接入节点 A
构建图：

- `firmware/node_zigbee/CMakeLists.txt` 增加
  `EXTRA_COMPONENT_DIRS "../common/iot_sensor_core"`；
- `firmware/node_zigbee/main/CMakeLists.txt` 的 `REQUIRES` 增加
  `iot_sensor_core`；
- 组件尚未接管业务逻辑，只做编译和链接，不改变现有传感器读取行为。

构建证据：

```text
[6/15] Building C object esp-idf/iot_sensor_core/.../iot_sensor_core.c.obj
[7/15] Linking C static library esp-idf/iot_sensor_core/libiot_sensor_core.a
Project build complete.
iot-home-zigbee-node.bin binary size 0xe9830
```

固件大小未变化（未引用的静态库被链接器丢弃），说明当前只是编译验证，
没有接入运行时路径。构建中 `main.c:2391` 仍有 ESP-IDF 自身的
`esp_zb_main_loop_iteration` 弃用告警，与本次改动无关，未处理。

### 9.2 一键验证入口

新增 `firmware/tests/run_driver_checks.ps1`，固定执行：

1. `iot_sensor_core` 主机测试；
2. 节点 A 主机测试（LD2410C + 四个缺陷契约）；
3. 节点 A ESP-IDF 构建。

命令：

```powershell
powershell -ExecutionPolicy Bypass -File .\firmware\tests\run_driver_checks.ps1
```

只跑主机测试时加 `-SkipFirmwareBuild`。

### 9.3 小步提交策略

完整规则见 `docs/DRIVER_DEVELOPMENT_WORKFLOW_2026-11-14.md`，核心约束：

- 一轮只做一个行为切片，代码改动目标不超过 150–250 行；
- 先写失败测试，再实现，再跑主机测试、覆盖率和目标固件构建；
- 新组件先“只编译不接管业务”，下一轮再接入一个传感器/执行器；
- 每个提交必须可单独回滚，不把类型、实现、装配和硬件验证混在一起；
- 不回滚用户改动，不使用 `git add -A`。
