# ESP32-C6 节点B 执行器最终选型清单（2026-10-26）

> 本文件为**选型决策**，不涉及接线/驱动开发。等硬件全部到货后统一接线测试。
> 2026-10-27 更新：**已核实 ESP32-C6 支持 I2S**，MAX98357A 方案确认可行，补充引脚分配与功率评估。
> 调研基于 GitHub 开源项目（ESP32/ESP32-C6 控制节点、执行器、Home Assistant 类项目）。
> 已购/已有硬件：继电器、MG90S舵机、板载WS2812、蜂鸣器（在途，低电平触发）。

---

## 一、结论速览（推荐组合与优先级）

| 优先级 | 执行器 | 决策 | 理由 |
|---|---|---|---|
| P0（已购） | 继电器 | ✅ 已有，必用 | 控制220V/大功率电器，演示“开/关灯”最直观 |
| P0（已购） | MG90S 舵机 | ✅ 已有，必用 | 云台/挡板/墙壁开关机器人，视觉动作反馈强 |
| P0（已购） | 板载 WS2812 | ✅ 已有，必用 | 状态灯/氛围灯，无需额外接线，0元 |
| P0（在途） | 蜂鸣器（5V有源低电平） | ✅ 已下单 | 声光报警，配合WS2812做声光联动 |
| P3（暂不购买） | **WS2812B RGB灯带/8x8点阵** | ❌ 暂缓 | 用户考虑供电与安全，本轮不买；先用板载WS2812 |
| P1（推荐购买） | **MAX98357A I2S音频功放 + 小喇叭** | ✅ 推荐 | 语音播报/报警音，演示效果最强，ESP32 I2S直驱 |
| P1（推荐购买） | **红外发射管/一体化IR发射模块** | ✅ 推荐 | 万能遥控空调/电视，Home Assistant 集成成熟，成本低 |
| P2（可选） | **28BYJ-48 步进电机 + ULN2003** | 可选 | 窗帘/百叶窗，精度高但速度慢，接线稍多 |
| P2（可选） | **L9110 风扇模块** | ✅ 推荐 | 现成驱动板+风扇，4根杜邦线即插即用，安全省事 |
| P2（可选） | **振动马达** | 可选 | 触觉反馈，演示效果弱，优先级低 |
| P3（暂不推荐） | OLED状态屏 | 已有类似 | 节点A已有OLED，节点B重复；可后续加 |

**推荐组合（本轮下单建议）**：**最简方案：无需再买任何东西**（蜂鸣器在途 + 板载WS2812 + 继电器 + 舵机即可闭环）。
> 进阶（可选）：MAX98357A音频（~12-18元）或 红外发射（~3-5元）。

---

## 二、各候选详细对比

### 1. WS2812B RGB灯带/8x8点阵（暂不购买 P3）

| 项目 | 内容 |
|---|---|
| 型号 | WS2812B 5050 RGB 灯带（1米 30/60灯），或 8x8 矩阵 |
| 参考价格 | 灯带 1米 ~10-15元；矩阵 ~15-25元 |
| 接线难度 | ★☆☆☆☆（1根数据线 + 5V + GND，数据线接 GPIO，注意时序需RMT驱动） |
| 展示效果 | ★★★★★ 全彩流光/呼吸/彩虹，光照低→亮灯，空气质量差→红色报警 |
| 开源参考 | frenck/ESP32-MQTT-LED-Controller（stars 32，MQTT+HA auto-discovery）；CalinRadoni/ESP32DLEDController；NatsumeHSY/Aetheria-WS2812-Controller（ESP32-C3，C6可参考） |
| 借鉴点 | MQTT控制颜色/亮度/模式，HA auto-discovery 配置灯实体 |
| 决策 | **暂不购买**（2026-10-27 用户决定）。考虑供电与安全，先用板载WS2812；未来需要氛围灯再买 |

### 2. MAX98357A I2S 音频功放 + 小喇叭（推荐 P1）

| 项目 | 内容 |
|---|---|
| 型号 | MAX98357A（I2S 3W D类功放），3W/4Ω或8Ω小喇叭 |
| 参考价格 | 模块 ~8-12元，喇叭 ~3-6元 |
| 接线难度 | ★★★☆☆（I2S：BCLK/LRC/DIN + 5V + GND，3根数据线） |
| 展示效果 | ★★★★★ 语音播报“欢迎回家”“空气质量差”，报警音，效果最直观 |
| ESP32-C6 兼容性 | ✅ **已核实支持**（见下方专门章节） |
| 开源参考 | yellobyte/YB-ESP32-S3-AMP（stars 20，双MAX98357A）；don41382/esp32-adf-max98357-with-platformio；ClarkWain/ESP32_MAX98357A_Demo；techiesms/ESP32-S3-GROQ-Voice-Assistant（INMP441+MAX98357A） |
| 借鉴点 | ESP32 I2S 输出 PCM/MP3，与传感器告警联动播报 |
| 决策 | **推荐购买**。C6 支持 I2S，ESP-IDF `i2s_std` 驱动可直接播放 PCM/WAV |

### 2.1 ESP32-C6 支持 I2S —— 兼容性核实（重要）

**结论：ESP32-C6 芯片本身支持 I2S**（用户最初疑虑已排除）。证据：

1. ESP-IDF v5.5.5 `components/soc/esp32c6/include/soc/soc_caps.h`：
   - `SOC_I2S_SUPPORTED = 1`、`SOC_I2S_NUM = 1`、`SOC_I2S_HW_VERSION_2 = 1`
   - 支持 `TDM / PDM / PCM / PLL_F160M / XTAL / ETM`
2. `gpio_sig_map.h` 存在 `I2SO_BCK_OUT_IDX / I2SO_WS_OUT_IDX / I2SO_SD_OUT_IDX`：
   - I2S 信号经 **GPIO 矩阵**映射到任意 GPIO，无需专用引脚
3. 官方示例 `examples/peripherals/i2s/i2s_basic/i2s_std/README.md` 的 Supported Targets 明确包含 **ESP32-C6**

> 用户记忆“没有 I2S”的来源：SuperMini 板卡**没有印 I2S 专用引脚丝印**（不像经典 ESP32 有 `I2S_BCK/WS/DOUT` 丝印），但 C6 用 GPIO 矩阵自由映射，完全可用。

**节点B 推荐引脚（避开现有占用 IO4/IO0/IO1/IO8，以及 I2C 预留 IO2/IO3）**：

| 信号 | GPIO | 说明 |
|---|---|---|
| BCLK（位时钟） | **IO14** | I2S 位时钟输出（有焊针 ✅） |
| WS/LRC（左右时钟） | **IO20** | 字选择（有焊针 ✅） |
| DIN（数据） | **IO5** | 音频数据输出（有焊针 ✅） |
| VIN | **5V** | MAX98357A 供电（与 MT3608 OUT+ 同源） |
| GND | GND | 共地 |
| SD（关断，可选） | **IO6** | 低电平关断，用于静音/省电（有焊针 ✅） |

> ⚠️ **引脚约束（2026-10-27 用户确认）**：板子有焊针的引脚为 `0,1,2,3,4,5,6,7,8,9,14,15,18,19,20`。IO21/IO22/IO23 **没有焊针，不可用**。IO18/19 是 Flash 引脚不可用，IO9=BOOT，IO15=板载蓝灯。
> 修订后：BCLK=IO14、WS=IO20、DIN=IO5、SD=IO6（全部有焊针且安全）。

> **供电结论（2026-10-27 用户确认）**：MAX98357A **直接使用 ESP32/MT3608 的 5V 引脚供电即可**，
> **不需要额外电源**。模块典型待机 ~2mA、语音平均 0.1-0.3A、峰值 ~0.8A，ESP32-C6 SuperMini 的 5V 引脚（接 MT3608 OUT+）完全带得动。


### 2.1.1 用户文档包核对（2026-10-27，本地 `F:\浏览器下载\MAX98357_TEST`）

用户购买了 MAX98357A 模块并提供了官方文档包，已核对：**模块完全适合 ESP32-C6**。

| 核对项 | 文档内容 | 结论 |
|---|---|---|
| 供电 | 单电源 **2.5V-5.5V**（datasheet P4），5V 直供 | ✅ 直接用 5V，无需额外电源 |
| 输出功率 | **3.2W @ 4Ω @ 5V**（datasheet P1） | ✅ 配 3W/4Ω 喇叭正好 |
| 待机电流 | **2.4mA**（datasheet P4，典型 2.75mA） | ✅ 几乎不耗电 |
| 关断电流 | SD_MODE=0 时 **<0.6µA**（datasheet P17） | ✅ 可用 GPIO 关断省电 |
| I2S 采样率 | **8kHz-96kHz**（datasheet P1），16/24/32-bit | ✅ 16kHz/22.05kHz/44.1kHz 都支持 |
| 接口 | I2S/左对齐（MAX98357A 支持 I2S），**无需 MCLK** | ✅ C6 i2s_std 直驱 |
| 引脚 | BCLK / LRCLK / DIN / SD_MODE / VDD / GND | ✅ 与我们的 BCLK=IO14, WS=IO20, DIN=IO5 对应 |

**文档包内容**：
- `MAX98357 datasheet.pdf`：官方数据手册（38页），关键参数已核对
- `max98357播放接线图.jpg`：ESP32 DevKitC 接线图（BCLK=26/LRC=22/DOUT=25，经典 ESP32 引脚）
- `原理图.png`：模块原理图
- `esp32_MusicPlayer-master`：Arduino 示例（SD卡 WAV 播放，旧版 I2S API）
- `esp32_nmmp441_soundRecorder`：录音示例（INMP441 麦克风 + 可选 MAX98357A）

**注意**：示例代码用的是**经典 ESP32 引脚**（26/22/25）和**旧版 `driver/i2s.h` API**。ESP32-C6 需改用 **新版 `i2s_std` 驱动**和我们的引脚（IO14/IO20/IO5），但 I2S 协议完全一致，代码只需替换 API 调用和引脚号。


### 2.2 MAX98357A 功率评估（重点）

MAX98357A 是 **D 类功放**，非持续大电流设备：

| 状态 | 5V 电流 | 说明 |
|---|---|---|
| 待机/关断 | ~2mA | 可忽略 |
| 语音播报（正常音量） | **~0.1-0.3A 平均** | 人声占空比，大部分时间 |
| 峰值（3.2W@4Ω 最大音量） | **~0.7-0.8A** | 仅最高音量瞬间 |
| 对比：WS2812B 60灯全亮 | 3.6A | 真正的供电瓶颈 |

**结论：MAX98357A 本身电流不大，MT3608（典型 2A）+ 18650 完全带得动。**

**组合功率对策（重要）**：
- 软件**分时**：语音播报时灯带降亮度/舵机暂停（代码层协调）
- 灯带选 **30灯/米**，软件限流 80% 亮度
- 18650 选**高放电倍率**（≥5A 持续）或两节并联
- 持续大功率演示优先 **USB 5V 供电**，电池作便携备用

### 2.3 驱动方式

- ESP-IDF **`i2s_std`** 新接口：配置 `bclk=IO14, ws=IO20, dout=IO5`
- `sample_rate=16000/22050`，`bits_per_sample=16`
- 播放 WAV/PCM 直接写；MP3 需解码（`esp_audio` 或软件解码）
- 官方 `i2s_basic/i2s_std` 示例可直接参考，已验证支持 C6

### 3. 红外发射模块（IR Blaster）（推荐 P1）

| 项目 | 内容 |
|---|---|
| 型号 | 红外发射管 + 三极管驱动模块（如 KY-005），或一体化 IR 发射模块 |
| 参考价格 | ~3-5元 |
| 接线难度 | ★★☆☆☆（1根信号线 + 5V + GND） |
| 展示效果 | ★★★★☆ 遥控电视/空调/风扇，配合传感器做全屋联动 |
| 开源参考 | macca448/ESP-IR-Blaster（ESP8266/32 WiFi IR blaster）；virsavp/ESP32-Home-Assistant-ir-blaster（ESP32-S3，OTA+WebUI+MQTT，HA集成）；petchmakes/ESP32-IRBlaster-UCR2；mrccodes/ir-blaster（学习+HA） |
| 借鉴点 | IR 编码库（NEC/Sony），MQTT 接收命令发射红外，HA remote 实体 |
| 决策 | **推荐购买**。成本极低，但需确认家里电器是否支持红外遥控 |

### 4. 28BYJ-48 步进电机 + ULN2003（可选 P2）

| 项目 | 内容 |
|---|---|
| 型号 | 28BYJ-48 5V 步进电机 + ULN2003 驱动板 |
| 参考价格 | 套装 ~8-12元 |
| 接线难度 | ★★★☆☆（4根相线 + 驱动板 IN1-IN4 接 GPIO） |
| 展示效果 | ★★★☆☆ 窗帘/百叶窗/云台转动，精度高，但速度慢 |
| 开源参考 | mkazimoto/ESP32_CNC（stars 23，28BYJ-48+ULN2003）；stuomas/esp32-simple-blinds（ESP32+28BYJ-48 卷帘）；ppamment/esp-clock（MicroPython 时钟） |
| 借鉴点 | 步进电机驱动库（28BYJ 四相八拍），HA cover 实体控制窗帘 |
| 决策 | **可选**。若想做窗帘/百叶窗闭环再买；否则优先级低于WS2812/语音/红外 |

### 5. L9110 风扇模块（可选 P2，推荐）

| 项目 | 内容 |
|---|---|
| 型号 | **L9110 风扇模块**（驱动板 + 5V 风扇一体，INA/INB 控制） |
| 参考价格 | ~5-8元 |
| 接线难度 | ★☆☆☆☆（4根杜邦线：5V/GND/INA/INB，不用 MOSFET、不用焊接） |
| 展示效果 | ★★★★☆ 风扇正转/反转/停止，可做“温度高→开风扇”闭环 |
| 控制原理 | INA=高、INB=低 → 正转；INA=低、INB=高 → 反转；都低 → 停止 |
| 引脚（ESP32-C6） | VCC=5V、GND=GND、INA=**IO15**（有焊针）、INB=**IO9**（有焊针，BOOT慎用）或 GND（单方向） |
| 开源参考 | ESPHome fan 组件（官方文档）；L9110 Arduino/Python 例程广泛 |
| 决策 | **推荐**。比自搭 MOSFET 简单安全，适合原型演示；先做“温度高→开风扇”单向控制即可 |

> ⚠️ **引脚说明**：用户板子有焊针引脚为 0,1,2,3,4,5,6,7,8,9,14,15,18,19,20。IO16/17 无焊针不可用。IO18/19 是 Flash 引脚不能作 GPIO。因此 INA=IO15、INB=IO9（或 INB 接 GND 实现单向）。

### 6. 振动马达（可选 P2）

| 项目 | 内容 |
|---|---|
| 型号 | 扁平振动马达/手机振动马达（3V/5V） |
| 参考价格 | ~2-5元 |
| 接线难度 | ★★☆☆☆（1根信号线（PWM）+ 5V + GND，需三极管/MOSFET驱动） |
| 展示效果 | ★★☆☆☆ 触觉反馈（跌倒报警振动），但演示效果弱 |
| 开源参考 | ESPHome 无内置振动马达组件，需自写 GPIO PWM；Arduino 生态有大量例程 |
| 决策 | **不优先推荐**。演示效果弱，且需自写驱动 |

### 7. OLED 状态屏（暂不推荐 P3）

| 项目 | 内容 |
|---|---|
| 型号 | 0.96" SSD1306 OLED（节点A已有同款） |
| 参考价格 | ~9元 |
| 接线难度 | ★☆☆☆☆（I2C 2线） |
| 展示效果 | ★★★☆☆ 显示执行器状态/传感器数据 |
| 开源参考 | alonw0/claude-monitor-esp32（stars 27，MicroPython OLED+声音）；anjuchamantha/EMonitor（OLED状态+故障自恢复）；giorgioinfo13/esp32-vibration-oled |
| 决策 | **暂不推荐**。节点A已有OLED，节点B重复；若需要本地状态显示可后续加 |

### 8. 舵机云台（已有 MG90S，推荐优先用）

| 项目 | 内容 |
|---|---|
| 型号 | MG90S 金属齿轮舵机（已有） |
| 参考价格 | 已购 ~10元 |
| 接线难度 | ★★☆☆☆（PWM 信号 + 5V + GND） |
| 展示效果 | ★★★★☆ 云台转动/挡板开关/墙壁开关机器人，动作反馈直观 |
| 开源参考 | un0038998/PanTiltCamera（stars 57，ESP32 双舵机云台）；hansbickhofe/ESP32-MQTT-SERVO-CAM（MQTT控制舵机）；Kowls0419/ibmyppp-local-home-automation-system（ESPHome 舵机开关执行器） |
| 借鉴点 | LEDC PWM 驱动舵机（50Hz，0.5-2.5ms），MQTT 角度控制 |

---

## 三、节点B 执行器最终选型清单（含已购）

| # | 执行器 | 型号 | 状态 | 参考价 | 接线难度 | 用途 | 闭环场景 |
|---|---|---|---|---|---|---|---|
| 1 | 继电器 | 低电平触发继电器模块 | ✅ 已有 | ~5元 | ★☆☆☆☆ | 控制220V灯/大功率电器 | 光照低→开灯；人在→开灯 |
| 2 | 舵机 | MG90S 金属齿轮 | ✅ 已有 | ~10元 | ★★☆☆☆ | 云台/挡板/墙壁开关机器人 | 人在→舵机转向；跌倒→动作 |
| 3 | WS2812 板载 | ESP32-C6 SuperMini 板载 WS2812（IO8） | ✅ 已有 | 0元 | ★☆☆☆☆ | 状态/报警灯 | 空气质量差→红色报警；光照低→亮灯 |
| 4 | 蜂鸣器 | 5V有源蜂鸣器模块（低电平触发） | 🚚 在途（2-3天） | ~5元 | ★☆☆☆☆ | 声光报警 | 空气质量差→报警；跌倒→报警 |
| 5 | RGB灯带 | WS2812B 灯带/8x8点阵 | ❌ 暂缓 | ~10-20元 | ★☆☆☆☆ | 氛围灯/主照明 | 本轮不买，用板载WS2812替代 |
| 6 | 音频功放 | MAX98357A + 小喇叭（推荐购买） | 🔷 待购 | ~8-12元 | ★★★☆☆ | 语音播报/报警音 | 空气质量差→语音播报；人在→欢迎 |
| 7 | 红外发射 | IR 发射模块（推荐购买） | 🔷 待购 | ~3-5元 | ★★☆☆☆ | 遥控空调/电视 | 温度高→开空调（红外） |
| 8 | 步进电机 | 28BYJ-48 + ULN2003（可选） | 🔷 可选 | ~8-12元 | ★★★☆☆ | 窗帘/百叶窗 | 光照低→拉窗帘 |
| 9 | 风扇模块 | L9110 驱动+风扇一体（可选） | 🔷 可选 | ~5-8元 | ★☆☆☆☆ | 温度高→风扇 | 温度高→开风扇 |
| 10 | 振动马达 | 扁平振动马达（可选） | 🔷 可选 | ~2-5元 | ★★☆☆☆ | 跌倒触觉报警 | 跌倒→振动（效果弱） |

**图例**：✅ 已有 = 可直接用；🚚 在途 = 已下单；🔷 待购/可选 = 需决策购买。

---

## 四、淘宝下单清单（2026-10-27 有焊针约束版）

> ⚠️ **引脚约束**：板子有焊针引脚为 `0,1,2,3,4,5,6,7,8,9,14,15,18,19,20`。
> IO21/IO22/IO23 **无焊针不可用**；IO18/19 是 Flash 引脚不可用；IO9=BOOT（慎用但可用）；IO15=板载蓝灯（可复用）。

| # | 模块 | 淘宝搜索词 | 数量 | 参考价 | 用途 | 信号引脚 |
|---|---|---|---|---|---|---|
| ~~1~~ | ~~WS2812B RGB灯带~~ | ~~「WS2812B 灯带 5V 30灯/米 1米」~~ | ~~1~~ | ~~10-15元~~ | **已取消**（用户不买） | ~~IO7~~ |
| 1 | MAX98357A 功放模块（现成，排针版） | 「MAX98357A I2S 功放模块 3W 排针」 | 1 | ~8-12元 | 语音播报/报警，免焊接即插即用 | BCLK=IO14, WS=IO20, DIN=IO5 |
| 2 | 3W小喇叭 | 「3W 4Ω 小喇叭 扬声器」 | 1 | ~3-6元 | 配 MAX98357A | — |
| 3 | 红外发射模块 | 「红外发射模块 KY-005 38kHz」或「红外发射管 940nm 三极管」 | 1 | ~3-5元 | 遥控空调/电视 | IO9 |
| 4 | 28BYJ-48 步进电机+ULN2003（可选） | 「28BYJ-48 步进电机 ULN2003 驱动板」 | 1 | ~8-12元 | 窗帘/百叶窗 | IO15/IO19等 |
| 5 | L9110 风扇模块（可选） | 「L9110 风扇模块 5V」 | 1 | ~5-8元 | 温度高→开风扇 | INA=IO15, INB=IO9 |

**当前必买：无需再买**（蜂鸣器在途，其余已有）。

**可选进阶**：MAX98357A+喇叭（约12-18元）、红外发射（约3-5元）。

**选购建议**：
- 灯带选 **30灯/米**（60灯/米全亮 3.6A，电池带不动）
- 喇叭选 **3W 4Ω 或 8Ω**
- 红外确认 **38kHz 载波**（家电通用）


**精简清单**：见上表。灯带已取消，可选 MAX98357A / 红外 / 步进 / 风扇。
---

## 五、开源参考汇总

| 项目 | stars | 链接 | 借鉴点 |
|---|---|---|---|
| frenck/ESP32-MQTT-LED-Controller | 32 | https://github.com/frenck/ESP32-MQTT-LED-Controller | WS2812 MQTT + HA auto-discovery |
| CalinRadoni/ESP32DLEDController | 15 | https://github.com/CalinRadoni/ESP32DLEDController | WS2812 控制器 |
| yellobyte/YB-ESP32-S3-AMP | 20 | https://github.com/yellobyte/YB-ESP32-S3-AMP | 双 MAX98357A 音频 |
| don41382/esp32-adf-max98357-with-platformio | 9 | https://github.com/don41382/esp32-adf-max98357-with-platformio | MAX98357A PlatformIO |
| techiesms/ESP32-S3-GROQ-Voice-Assistant | 7 | https://github.com/techiesms/ESP32-S3-GROQ-Voice-Assistant | INMP441+MAX98357A 语音助手 |
| un0038998/PanTiltCamera | 57 | https://github.com/un0038998/PanTiltCamera | 双舵机云台 |
| hansbickhofe/ESP32-MQTT-SERVO-CAM | 2 | https://github.com/hansbickhofe/ESP32-MQTT-SERVO-CAM | MQTT 控制舵机 |
| macca448/ESP-IR-Blaster | 9 | https://github.com/macca448/ESP-IR-Blaster | WiFi IR blaster |
| virsavp/ESP32-Home-Assistant-ir-blaster | 6 | https://github.com/virsavp/ESP32-Home-Assistant-ir-blaster | IR + HA MQTT |
| mkazimoto/ESP32_CNC | 23 | https://github.com/mkazimoto/ESP32_CNC | 28BYJ-48 + ULN2003 |
| stuomas/esp32-simple-blinds | 1 | https://github.com/stuomas/esp32-simple-blinds | 步进电机卷帘 |
| alonw0/claude-monitor-esp32 | 27 | https://github.com/alonw0/claude-monitor-esp32 | OLED + 声音告警 |
| anjuchamantha/EMonitor | 15 | https://github.com/anjuchamantha/EMonitor | OLED 状态 + 故障自恢复 |

---

## 六、与已有方案的衔接

- **已有板载 WS2812（IO8）**：与 WS2812B 灯带同协议（RMT），代码可先写板载灯，灯带到货后扩展。
- **蜂鸣器（低电平触发）**：与继电器同为低电平触发逻辑，可复用 GPIO 输出配置经验。
- **MG90S 舵机**：使用 LEDC PWM，50Hz，0.5~2.5ms 脉宽。
- **供电**：MT3608 5V 升压 + 18650 电池（已定方案）。MAX98357A 需 5V 供电。
  - MAX98357A 平均 ~0.1-0.3A、峰值 ~0.8A，MT3608 带得动；
  - 本轮不买灯带，无大电流顾虑；
  - 语音播报时 MAX98357A 峰值 ~0.8A，MT3608 可带。

> ⚠️ **供电注意**：若未来购买灯带，60灯/米全白 ~3.6A 是瓶颈，需独立 5V 电源；本轮不涉及。

---


---

## 七、节点A电池续航问题备注（2026-10-27）

**现象**：节点A用 18650 + MT3608 供电，**一晚（约8-10小时）就没电**。

**原因分析**（初步）：
1. 当前节点A固件是**常供电/持续上报**模式（10秒调试周期），传感器任务持续运行；
2. 未启用 ESP-IDF Power Management / FreeRTOS tickless / Zigbee Sleepy End Device；
3. 外设持续供电（OLED、雷达、ENS160 等），I2C 上拉漏电；
4. MT3608 升压模块自身静态电流 + 18650 容量限制。

**后续计划**：将「休眠长期电池供电模式」纳入开发计划，参考 `docs/BATTERY_NODE_LOW_POWER_PLAN.md`（SED → Deep Sleep 路线）。本轮**只记录问题，不改造**。

*文档结束：只做选型决策，不接线。等硬件到货后统一接线+驱动+测试。*



