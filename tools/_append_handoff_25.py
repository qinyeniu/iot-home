#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Append 追加25 and create _2026-11-04 entry."""
import os

ROOT = r"C:\Users\HJB\Documents\iot-home"
HANDOFF = os.path.join(ROOT, "docs", "HANDOFF_2026-10-31.md")
ENTRY = os.path.join(ROOT, "docs", "HANDOFF", "_2026-11-04.md")

append_text = """
## 追加 25：网关低波特率烧录成功 + 节点 B 定位到 TCLK 交换失败（2026-11-03/04）

### 网关烧录
- 460800 失败后用 115200 重试，**烧录成功**：bootloader / app / partition 三个分区 Hash 全部校验通过。
- 网关正常启动，MQTT 上线（IP 192.168.137.148），`permit_join` 返回 `cmd_ack status=success`。

### 节点 B 进展
- 对节点 B 执行 `erase-flash` 后重刷 `iot-home-switch-node`，成功。
- 节点 B **确实能入网**：网关日志出现 `Zigbee: Device joined! addr=0x1557`，并成功下发一次 RF power 命令。
- 但约 23 秒后网关出现 `Zigbee: Device left! addr=0x1557`，节点 B 收到 `ZDO Leave(0x3)`。
- 节点 B 随后报 `STEERING_RESULT status=ESP_FAIL bdb=10 short=0xffff`。
- 查 esp-zigbee-lib 枚举确认：**bdb=10 = TCLK_EX_FAILURE（信任中心链路密钥交换失败）**。
- 因此之前“射频硬件损坏”的结论不成立；实际是新设备入网后 TCLK 交换失败被踢出。

### 网关侧修复
- 在 `firmware/gateway/main/main.c` 的 `esp_zb_init(&zb_cfg);` 之后新增：
  `esp_zb_secur_link_key_exchange_required_set(false);`
- 作用：实验原型不强制新设备完成 TCLK 交换，允许终端设备留在网络内。
- 已重新编译并 115200 烧录成功，Hash 校验通过。

### 当前阻塞
- 节点 B 在多次 esptool 复位后 COM7 **完全无输出**（包括 bootloader 日志），疑似 USB-Serial-JTAG 进入复位/下载态。
- 需要用户物理拔插节点 B USB 或按复位键恢复，再进行 TCLK 修复后的入网复测。

### 待办
- [ ] 用户物理断电重插节点 B（COM7）。
- [ ] 重开 permit_join，抓 COM6 + COM7，确认节点 B 入网后不再被踢。
- [ ] 连续在线 5 分钟不 rejoin。
- [ ] 记录短地址，测继电器 ZCL On/Off，再测 RF 0x20~0x24。
"""

entry_text = """# 2026-11-04 入口摘要

## 状态
- 网关已用 115200 成功烧录（含 MQTT->节点B RF 转发 + TCLK 交换放宽修复），MQTT 在线。
- 节点 B erase-flash 后能入网（addr=0x1557），但 23 秒后因 **TCLK_EX_FAILURE（bdb=10）** 被踢。
- 网关已加 `esp_zb_secur_link_key_exchange_required_set(false)` 并重新烧录。
- 当前 COM7 无输出，需用户物理拔插节点 B USB 恢复。

## 下一步
1. 用户物理断电重插节点 B。
2. 重开 permit_join，双串口抓取，确认入网后不再被踢。
3. 连续在线 5 分钟后测继电器与其余执行器。

## 关键路径
- 网关 COM6 / 节点 B COM7；读串口只用 `tools/serial_read.ps1`。
- 完整交接：`docs/HANDOFF_2026-10-31.md` 追加 19~25。
"""

with open(HANDOFF, "a", encoding="utf-8") as f:
    f.write(append_text)
print("Appended to", HANDOFF)

with open(ENTRY, "w", encoding="utf-8") as f:
    f.write(entry_text)
print("Created", ENTRY)

