#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Append 追加24 (gateway flash failed at 460800 baud) and create _2026-11-02 entry."""
import os

ROOT = r"C:\Users\HJB\Documents\iot-home"
HANDOFF = os.path.join(ROOT, "docs", "HANDOFF_2026-10-31.md")
ENTRY = os.path.join(ROOT, "docs", "HANDOFF", "_2026-11-02.md")

append_text = """
## 追加 24：网关烧录失败于 460800 波特率切换（2026-11-02 21:07）

### 事件
- 用户确认烧录网关，执行 `idf.py -p COM6 flash`（构建产物 1,461,168 字节，含 MQTT->节点B RF 转发）。
- 烧录日志：`firmware/gateway/build_idf_20261102_flash.log`。
- 失败点：
  - `Connecting...` 成功，识别 `Chip is ESP32-C6FH4 (QFN32) (revision v0.2)`，MAC `98:88:e0:70:90:dc`。
  - `Uploading stub...` / `Running stub...` / `Stub running...` 均成功。
  - `Changing baud rate to 460800` -> `Changed.` 成功。
  - 紧接着 `Configuring flash size...` 失败：`A fatal error occurred: The chip stopped responding.`（esptool loader.py read StopIteration）。
- **关键：失败发生在写 flash 之前（配置 flash 大小阶段），没有写入任何数据。** 旧固件应仍完整；但芯片可能停在 stub/下载模式，需要重新上电或按复位键恢复。

### 判断
- 最可能是 USB-Serial-JTAG 在 460800 波特率下不稳定/掉线，而非固件或 flash 损坏。
- 下一步应改用较低波特率重试：`idf.py -p COM6 -b 115200 flash`。
- 不要整片擦除网关，不要手动写 RTS/DTR 脉冲；esptool 的默认复位流程可用。

### 用户补充事实
- 用户明确表示：**节点 B 之前是组网成功过的**，要求本轮重新试一次节点 B。
- 因此节点 B 不一定是射频硬件损坏；之前 bdb=3 仍可能是 permit join 窗口/旧网络参数/板子状态问题，需按原排查顺序重试。

### 待办
- [ ] 用户重新上电/复位网关 COM6，确认从下载模式恢复。
- [ ] 用 115200 波特率重烧网关：`idf.py -p COM6 -b 115200 flash`。
- [ ] 烧录成功后抓 COM6 启动日志，确认固件版本与 180 秒 permit join。
- [ ] 用 `python tools/_mqtt_permit_join.py` 重新开窗（脚本会读 server/.env，禁止打印密码）。
- [ ] 同时抓 COM6 + COM7 30 秒，观察节点 B 是否入网、是否分配短地址。
- [ ] 若仍 bdb=3：按原顺序检查信道 26 / 白名单 / 节点 B NVRAM / 设备数量限制；必要时对节点 B 执行 `idf.py -p COM7 erase-flash` 后重刷 iot-home-switch-node。
- [ ] 入网后测继电器（ZCL On/Off）与蜂鸣器/风扇/舵机/WS2812（网关新增 RF 0x20~0x24 转发）。
"""

entry_text = """# 2026-11-02 入口摘要

## 状态
- 网关 RF 转发映射（relay/buzzer/fan/servo/ws2812 -> 节点 B 0x20~0x24）已完成并完整构建通过（`HANDOFF_2026-10-31.md` 追加 22~23）。
- 网关烧录首次尝试失败：460800 波特率切换后芯片停止响应，失败在写 flash 之前，旧固件未受影响（追加 24）。
- 用户明确：节点 B 之前组网成功过，本轮要重新试一次。

## 下一步（优先级）
1. 用户重新上电/复位网关 COM6，确认从下载模式恢复。
2. `idf.py -p COM6 -b 115200 flash` 重新烧录网关。
3. `python tools/_mqtt_permit_join.py` 开 180 秒入网窗口。
4. 同时抓 COM6 + COM7 30 秒，观察节点 B 是否入网并拿到短地址。
5. 入网后先测继电器 ZCL，再测 RF 0x20~0x24。

## 关键路径
- 网关 COM6 / 节点 B COM7 / 读串口只用 `tools/serial_read.ps1`
- 完整交接：`docs/HANDOFF_2026-10-31.md` 追加 19~24
"""

with open(HANDOFF, "a", encoding="utf-8") as f:
    f.write(append_text)
print("Appended to", HANDOFF)

with open(ENTRY, "w", encoding="utf-8") as f:
    f.write(entry_text)
print("Created", ENTRY)

