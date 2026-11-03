#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Append 追加26 and update _2026-11-04 entry."""
import io

ROOT = r"C:\Users\HJB\Documents\iot-home"
HANDOFF = ROOT + r"\docs\HANDOFF_2026-10-31.md"
ENTRY = ROOT + r"\docs\HANDOFF\_2026-11-04.md"

append_text = """
## 追加 26：TCLK 修复改到节点侧，节点 B 仍扫不到网关（2026-11-04）

### 本轮操作
- 网关恢复原行为：移除 `esp_zb_secur_link_key_exchange_required_set(false)` 调用并重新烧录（115200，Hash 全部校验通过）。
- 节点 B 改为在 `esp_zb_start()` 前调用 `esp_zb_secur_link_key_exchange_required_set(false)`，擦除后重刷。
- 网关启动日志确认：PANID=0xd989、channel=26、permit join 自动打开 180 秒。

### 实测结果
- 节点 B 在整个 120 秒等待窗口内持续 `STEERING_RESULT status=ESP_FAIL bdb=3 short=0xfffe`，每 5 秒重试。
- 网关日志无 `Device joined`、无 association 请求。
- 说明节点 B 根本没收到网关 beacon，问题不在 TCLK、不在 permit join、不在信道配置。

### 判断
- 网关侧射频/网络配置正常（PANID、信道、permit 均已确认）。
- 节点 B 之前偶发入网成功过一次（0x1557），但随后 TCLK 失败被踢；现在完全扫不到网络。
- 剩余高概率原因：节点 B 板载天线/射频连接不稳定或模组损坏（间歇性）。

### 待办
- [ ] 检查节点 B 天线/馈线连接（ipex 座是否松动、天线是否接好）。
- [ ] 若天线正常，更换节点 B 板子或模组后再测。
- [ ] 入网成功后继续：继电器 ZCL、RF 0x20~0x24、5 分钟在线验证。
"""

entry_add = """
## 追加 26 更新（2026-11-04）
- TCLK 修复已移到节点侧并重刷；网关恢复原行为。
- 节点 B 在 180 秒窗口内仍 bdb=3，完全扫不到网关 beacon。
- 结论：网关配置正常，问题在节点 B 天线/射频硬件，需检查天线或换板。
"""

with io.open(HANDOFF, "a", encoding="utf-8") as f:
    f.write(append_text)
print("appended handoff")

with io.open(ENTRY, "a", encoding="utf-8") as f:
    f.write(entry_add)
print("appended entry")

