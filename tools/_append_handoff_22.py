#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Append 追加22 to HANDOFF_2026-10-31.md and create _2026-11-01.md entry."""
import os

ROOT = r"C:\Users\HJB\Documents\iot-home"
HANDOFF = os.path.join(ROOT, "docs", "HANDOFF_2026-10-31.md")
ENTRY = os.path.join(ROOT, "docs", "HANDOFF", "_2026-11-01.md")

append_text = """
## 追加 22：网关侧 RF 转发映射开发完成，语法检查通过（2026-11-01）

### 背景
- 节点 B（C6-3）射频硬件故障已确认（见追加 19~21），无法实测入网。
- 先行推进网关侧「MQTT 命令 -> 节点 B 0x20~0x25 RF 帧」转发映射开发，不依赖节点 B 硬件。

### 代码修改（3 个文件，共 +249 行）
1. `firmware/gateway/main/rf_power_controller.c`
   - 新增 `esp_err_t rf_power_controller_send_nodeb_cmd(uint16_t addr, uint8_t cmd, const uint8_t *payload, size_t payload_len)`（第 1339-1413 行，共 80 行）。
   - 构建 8 字节 V2 帧 `['R','F',2,cmd,seq,payload[0..2],0]`，支持 0~3 字节 payload。
   - 复用 `esp_zb_aps_data_request` 发送路径（profile=HA、cluster=RF_POWER_CLUSTER_ID、EP10、安全+ACK）。
   - 校验：addr==0 跳过、payload_len>3 拒绝、null payload、`esp_zb_is_started()`、锁获取。

2. `firmware/gateway/main/rf_power_controller.h`
   - 新增命令码宏：`RF_NODEB_CMD_RELAY 0x20` / `RF_NODEB_CMD_BUZZER 0x21` / `RF_NODEB_CMD_FAN 0x22` / `RF_NODEB_CMD_SERVO 0x23` / `RF_NODEB_CMD_WS2812 0x24` / `RF_NODEB_CMD_AUDIO 0x25`（第 69-74 行）。
   - 新增函数声明（第 76-78 行）。

3. `firmware/gateway/main/main.c`
   - 在 `set_report_interval` 分支之后新增 108 行 MQTT 命令分支（第 1593-1700 行）。
   - 命令：`relay` / `buzzer` / `fan` / `servo` / `ws2812`。
   - 先 `rf_power_known_active_child(short_addr)` 校验活动节点。
   - payload 解析：
     - relay/buzzer：`{"value":0|1}`（relay 另支持 `{"state":"on"|"off"}`）-> 1 字节
     - fan：`{"mode":0|1|2}` -> 1 字节
     - servo：`{"pulse_us":500..2500}` 大端 2 字节
     - ws2812：`{"rgb":0xRRGGBB}` 或 `{"r":..,"g":..,"b":..}` -> 3 字节
   - 调用 `rf_power_controller_send_nodeb_cmd` 后按返回值发布 cmd_ack success/failed。
   - 与原有 ZCL On/Off 路径（`if (strcmp(command->valuestring,"on")==0)`）并存，互不干扰。

### 编译验证
- `idf.py build` 被 ESP-IDF 安装目录 git submodule 元数据损坏阻断：
  `fatal: not a git repository: components/bt/controller/lib_esp32/../../../../.git/modules/components/bt/controller/lib_esp32`
  （这是 `C:\\Espressif\\v5.5.4\\esp-idf` 的环境问题，与本次代码无关。）
- 改用 `compile_commands.json` + `riscv32-esp-elf-gcc -fsyntax-only` 语法检查：
  - `main.c`：PASS（return 0）
  - `rf_power_controller.c`：PASS（return 0）
- 注意：网关是 ESP32-C6（RISC-V 核），编译器是 `C:\\Users\\HJB\\.espressif\\tools\\riscv32-esp-elf\\esp-14.2.0_20260121\\riscv32-esp-elf\\bin\\riscv32-esp-elf-gcc.exe`，不是 xtensa。
- 语法检查脚本：`tools/_syntax_check_gateway_rsp3.py`（正则提取 flags + @响应文件绕开命令行长度限制）。

### 待办
- [ ] 修复 ESP-IDF 子模块元数据后跑完整 `idf.py build`（需在 `C:\\Espressif\\v5.5.4\\esp-idf` 执行 `git submodule update --init components/bt/controller/lib_esp32`，涉及修改 ESP-IDF 安装目录，需用户确认）。
- [ ] 用户更换/返修节点 B 板子。
- [ ] 更换后：节点 B 入网 -> 继电器 ZCL 测试 -> 蜂鸣器/风扇/舵机/WS2812 RF 0x20~0x24 实测。
"""

entry_text = """# 2026-11-01 入口摘要

## 状态
- 节点 B（C6-3）射频硬件故障已确认（紧贴/隔远均 bdb=3，见 `HANDOFF_2026-10-31.md` 追加 19~21）。
- 网关侧 RF 转发映射开发已完成并通过语法检查（追加 22）：
  - `rf_power_controller.c` + `rf_power_controller.h` + `main.c` 共 +249 行。
  - MQTT `relay/buzzer/fan/servo/ws2812` 命令 -> 节点 B 0x20~0x24 RF 帧。
- 完整 `idf.py build` 被 ESP-IDF 子模块元数据损坏阻断（环境问题，与代码无关）。
- 下一步：修复 ESP-IDF 子模块后编译烧录；更换节点 B 板子后实测。

## 关键路径
- 网关 COM6 / 节点 B COM7 / 读串口 `tools/serial_read.ps1`
- 交接文档：`docs/HANDOFF_2026-10-31.md`
"""

with open(HANDOFF, "a", encoding="utf-8") as f:
    f.write(append_text)
print("Appended to", HANDOFF)

with open(ENTRY, "w", encoding="utf-8") as f:
    f.write(entry_text)
print("Created", ENTRY)
