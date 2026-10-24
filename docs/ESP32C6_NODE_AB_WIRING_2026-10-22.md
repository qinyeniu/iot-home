# ESP32-C6 节点 A/B 接线图（2026-10-22）

> 配套文档：`docs/ESP32C6_FULL_BOM_WITH_WALL_SWITCH_ROBOT_2026-10-22.md`（BOM 定稿）
> 角色分配：
> - **节点 A（检测）** = C6-2（现 node_zigbee 板），已确认由 node_zigbee 板担任
> - **节点 B（控制+墙壁开关机器人）** = C6-3（空闲板）
> - 网关 = C6-1（保持不变，不在此接线范围）

---

## 一、ESP32-C6 SuperMini 引脚速查（重要）

SuperMini 板引脚有特殊限制（硬件文档 01 已确认）：
- **安全 GPIO**（可自由用于输入输出）：`IO0 / IO1 / IO2 / IO3 / IO14 / IO20 / IO21 / IO22 / IO23`
- **板载已占用**：IO8 = 板载 WS2812 RGB、IO9 = BOOT 键、IO15 = 板载蓝灯、IO12/IO13 = USB、IO18/19 = Flash
- **Strapping 引脚**（启动有特殊作用，避免使用或注意）：IO4/IO5/IO6/IO7/IO8/IO9/IO15
- **I2C 默认**：SDA=IO2、SCL=IO3（node_zigbee/node_battery_sensor/node_combined 均如此）

---

## 二、节点 A（检测）接线图

**板**：C6-2（现 node_zigbee 板）
**供电**：18650 + MT3608 升压 5V 常开 → C6 5V/VIN 引脚（已有）
**I2C 总线**：SDA=IO2、SCL=IO3（现有固件已用，直接扩展）

### 2.1 节点 A 器件总表

| 器件 | 接口 | I2C 地址 | 供电 | 接 ESP32 引脚 |
|------|------|---------|------|--------------|
| AHT20（现有） | I2C | 0x38 | 3.3V | SDA=IO2、SCL=IO3 |
| BH1750（现有） | I2C | 0x23 | 3.3V | SDA=IO2、SCL=IO3 |
| **ENS160+AHT21 二合一**（新） | I2C | ENS160=0x53、AHT21=0x38 | 3.3V | SDA=IO2、SCL=IO3 |
| **GY-BMP280**（新） | I2C | 0x76（SDO 接地） | 3.3V | SDA=IO2、SCL=IO3 |
| **GY-521 MPU6050**（新） | I2C | 0x68（AD0 接地） | 3.3V | SDA=IO2、SCL=IO3 |
| **HLK-LD2410C-P**（新） | GPIO OUT + UART（可选） | — | **5V** | OUT→GPIO4（复用原继电器脚，见下注）；UART_Tx→IO20、UART_Rx→IO21 |
| 继电器模块（现有） | GPIO | — | 5V 或 3.3V（看模块） | IN→IO4（现有固件已用，低电平吸合） |
| 按键（现有） | GPIO | — | — | IO5（现有固件已用，低电平按下） |

### 2.2 重要：AHT20 与 ENS160 模块上 AHT21 的地址冲突处理

- ENS160 二合一模块上自带 **AHT21（I2C 0x38）**，与现有 AHT20（0x38）**地址冲突**。
- **处理**：节点 A 的温湿度改由 ENS160 模块上的 AHT21 提供；**原 AHT20 从总线上拆下，移作备用**。
- 即：I2C 总线上最终挂 `ENS160(0x53) + AHT21(0x38) + BH1750(0x23) + BMP280(0x76) + MPU6050(0x68)`，共 5 个地址，互不冲突。

### 2.3 雷达 GPIO 与继电器冲突（关键决策）

- 现有固件 `RELAY_GPIO = GPIO_NUM_4`、`BUTTON_GPIO = GPIO_NUM_5`。
- 节点 A 的角色是**检测**，继电器不再是必需（报警由节点 B 执行）。
- **建议**：雷达 OUT 接 **GPIO4**（原继电器脚），固件里把继电器功能改为雷达输入；或者雷达 OUT 接其他安全 GPIO（如 IO0/IO1/IO14/IO20/IO21），保留继电器在 IO4。
- **本接线图采用**：雷达 OUT → **GPIO0**（安全引脚），继电器保持 IO4（不拆）。这样最稳，避免动现网固件。

> ⚠️ **雷达 UART 不可接 IO18/IO19**：这两个是内部 Flash 引脚，不能作普通 GPIO。雷达 UART 为**可选**，只接 OUT 也能实现人体存在检测。若要用 UART 读距离/能量，TX→IO20（ESP32 RX）、RX→IO21（ESP32 TX）；也可用 IO14/IO23 替代。

> ⚠️ **板载 TX/RX 丝印不能用**：C6-SuperMini 板上的 TX/RX 丝印对应 **IO12/IO13（USB-Serial/JTAG 引脚）**，已被 USB 串口占用，**不能接雷达 UART**。雷达 UART 只能用安全 GPIO（IO14/IO20/IO21/IO22/IO23）。


### 2.4 模块引脚排列速查（用户实测补充，2026-10-24）

> ⚠️ **GY-BMP280 正面没有印丝印**，引脚从上到下实测为：
> `VCC → GND → SCL → SDA → CSB → SDO`
>
> **BH1750（GY-302，原有模块）** 引脚从上到下实测为：
> `ADDR → SDA → SCL → GND → VCC`

| 模块 | 从上到下引脚顺序（1→5/6） |
|------|---------------------------|
| GY-BMP280（6脚） | VCC / GND / SCL / SDA / CSB / SDO |
| BH1750 GY-302（5脚） | ADDR / SDA / SCL / GND / VCC |

> 注意：BMP280 的 SCL、SDA 在**中间第3、4脚**；BH1750 的 VCC 在**最下面第5脚**。接线时先按此确认引脚，再对照 §2.5 接线表连接。
> 雷达 UART 只作**可选**：IO18/19 是 Flash 引脚不可用，用 IO20/21（或 IO14/23）替代。BH1750 的 ADDR 悬空即可（默认 0x23）。
### 2.5 节点 A 接线列表（零焊接，杜邦线）

| 从 | 到 | 线 |
|----|----|----|
| ENS160 模块 VIN/3V3 | C6 3.3V | 红线 |
| ENS160 模块 GND | C6 GND | 黑线 |
| ENS160 模块 SDA | C6 IO2 | 蓝线 |
| ENS160 模块 SCL | C6 IO3 | 黄线 |
| BH1750 模块 SDA | C6 IO2（SDA） | 蓝线 |
| BH1750 模块 SCL | C6 IO3（SCL） | 黄线 |
| BH1750 模块 GND | C6 GND | 黑线 |
| BH1750 模块 VCC | C6 3.3V（**最下第5脚**） | 红线 |
| BH1750 模块 ADDR | 悬空（地址=0x23） | — |
| GY-BMP280 VCC | C6 3.3V | 红线 |
| GY-BMP280 GND | C6 GND | 黑线 |
| GY-BMP280 SDA | C6 IO2 | 蓝线 |
| GY-BMP280 SCL | C6 IO3 | 黄线 |
| GY-BMP280 CSB | C6 3.3V（禁用 SPI） | 红线 |
| GY-BMP280 SDO | C6 GND（地址=0x76） | 黑线 |
| GY-521 VCC | C6 3.3V | 红线 |
| GY-521 GND | C6 GND | 黑线 |
| GY-521 SDA | C6 IO2 | 蓝线 |
| GY-521 SCL | C6 IO3 | 黄线 |
| GY-521 AD0 | C6 GND（地址=0x68） | 黑线 |
| LD2410C-P VCC | C6 5V | 红线 |
| LD2410C-P GND | C6 GND | 黑线 |
| LD2410C-P OUT | C6 **IO0**（人体存在，高=有人） | 绿线 |
| LD2410C-P UART_Tx（可选） | C6 IO20（RX） | 白线 |
| LD2410C-P UART_Rx（可选） | C6 IO21（TX） | 紫线 |
| MT3608 OUT+ | C6 5V/VIN | 红线 |
| MT3608 OUT- | C6 GND | 黑线 |

### 2.6 节点 A I2C 总线示意图

```
C6 IO2 (SDA) ──┬── ENS160 SDA ── BMP280 SDA ── MPU6050 SDA ── BH1750 SDA
C6 IO3 (SCL) ──┴── ENS160 SCL ── BMP280 SCL ── MPU6050 SCL ── BH1750 SCL
                 (0x53)          (0x76)         (0x68)         (0x23)
AHT21 由 ENS160 模块内部提供（0x38），不单独接
```

---

## 三、节点 B（控制 + 墙壁开关机器人）接线图

**板**：C6-3（空闲 SuperMini）
**供电**：MT3608 升压 5V 常开（或 USB 5V≥1A）→ C6 5V/VIN
**推荐引脚分配**（使用安全 GPIO）：

| 器件 | 接口 | 供电 | 接 ESP32 引脚 |
|------|------|------|--------------|
| 继电器模块（现有） | GPIO | 5V（模块 VCC） | IN→**IO4**（低电平吸合，沿用现有习惯） |
| MG90S 舵机 | PWM | **5V 外部供电**（不接 3.3V） | 信号→**IO0**（安全引脚） |
| 蜂鸣器模块（5V 有源低电平触发） | GPIO | 5V | I/O→**IO1**（低电平响） |
| 板载 WS2812 RGB | 板载 | 板载 | **IO8**（板载，无需接） |
| （可选）OLED 0.96 SSD1306 | I2C | 3.3V | SDA→**IO2**、SCL→**IO3**（若加购） |
| （可选）按键 | GPIO | — | IO5（内部上拉，低电平按下） |

### 3.1 节点 B 接线列表

| 从 | 到 | 线 |
|----|----|----|
| 继电器模块 VCC | C6 5V | 红线 |
| 继电器模块 GND | C6 GND | 黑线 |
| 继电器模块 IN | C6 **IO4** | 绿线 |
| MG90S 信号线（橙） | C6 **IO0** | 白线 |
| MG90S 电源线（红） | **5V 外部电源 +**（MT3608 OUT+ 或 USB 5V） | 红线 |
| MG90S 地线（棕） | C6 GND（与外部电源共地） | 黑线 |
| 蜂鸣器模块 VCC | C6 5V | 红线 |
| 蜂鸣器模块 GND | C6 GND | 黑线 |
| 蜂鸣器模块 I/O | C6 **IO1** | 绿线 |
| （可选）OLED VCC | C6 3.3V | 红线 |
| （可选）OLED GND | C6 GND | 黑线 |
| （可选）OLED SDA | C6 IO2 | 蓝线 |
| （可选）OLED SCL | C6 IO3 | 黄线 |
| MT3608 OUT+ | C6 5V/VIN | 红线 |
| MT3608 OUT- | C6 GND | 黑线 |

### 3.2 舵机供电重要说明

- MG90S 工作电压 4.8–6V，堵转电流可达 500mA–1A。
- **必须从 5V 供电取电**（MT3608 OUT+ 或 USB 5V），**不能从 C6 的 3.3V LDO 取**。
- **舵机电源地与 ESP32 必须共地**（否则 PWM 信号无参考）。
- 若 MT3608 带不动舵机（节点复位），节点 B 改用 USB 5V≥1A 供电。

### 3.3 节点 B 功能对应表

| 功能 | 触发 | 执行 |
|------|------|------|
| 报警 | 节点 A 通过 Zigbee 发报警命令 | 蜂鸣器响（IO1 低）+ RGB 红（IO8）+ 舵机拨开关（IO0） |
| 解除报警 | 节点 A 发解除命令 | 蜂鸣器停 + RGB 绿 |
| 远程开关灯/电器 | 网关 MQTT 下发 | 继电器（IO4）吸合/释放 |
| 墙壁开关机器人 | 网关 MQTT 或本地按键 | 舵机转到对应角度拨动翘板开关 |

---

## 四、I2C 地址汇总（节点 A 总线）

| 器件 | I2C 地址 | 设置 |
|------|---------|------|
| ENS160 | 0x53 | 模块默认（ADD 接地/悬空） |
| AHT21（ENS160 模块自带） | 0x38 | 模块内部 |
| BH1750 | 0x23 | 模块默认（ADDR 接地） |
| BMP280 | 0x76 | SDO 接地 |
| MPU6050 | 0x68 | AD0 接地 |

> 到货后用 I2C 扫描确认：应看到 `0x23 / 0x38 / 0x53 / 0x68 / 0x76` 五个地址。

---

## 五、到货后通电检查清单

1. **上电前**：用万用表确认 MT3608 输出 5.0V，再接 C6。
2. 只插一块板，USB 连接电脑，确认 COM 口出现。
3. I2C 扫描：应看到 5 个地址（0x23/0x38/0x53/0x68/0x76）。
4. 传感器读数：AHT21 温湿度、BH1750 光照、BMP280 气压、MPU6050 六轴、ENS160 eCO2/TVOC。
5. 雷达：有人时 IO0 为高、无人为低（用 GPIO 读取测试）。
6. 蜂鸣器：IO1 拉低应响。
7. 舵机：IO0 输出 PWM（50Hz，0.5ms~2.5ms 脉冲），舵机应转到 0°/90°/180°。
8. 继电器：IO4 拉低应吸合。

---

## 六、固件改动指引（后续）

- **节点 A**：在 `firmware/node_zigbee` 基础上扩展：
  - I2C 总线添加 BMP280（0x76）、MPU6050（0x68）、ENS160（0x53）驱动；
  - 温湿度改用 ENS160 模块上的 AHT21（0x38），移除原 AHT20；
  - 新增 LD2410C 雷达 GPIO（IO0）中断/轮询；
  - 新增 BLE 扫描任务（分时 + esp_zb_lock 保护）。
- **节点 B**：新建 `firmware/node_control` 工程：
  - Zigbee 子节点（参考 node_switch_zigbee）；
  - 继电器（IO4）、蜂鸣器（IO1）、板载 WS2812（IO8）；
  - 舵机 PWM（IO0，MCPWM 或 LEDC）；
  - 接收节点 A 报警命令执行动作。
