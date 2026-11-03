#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Append 追加27: stable fb2606f retest result."""
import io

ROOT = r"C:\Users\HJB\Documents\iot-home"
HANDOFF = ROOT + r"\docs\HANDOFF_2026-10-31.md"
ENTRY = ROOT + r"\docs\HANDOFF\_2026-11-04.md"

append_text = """
## 追加 27：按用户要求回刷稳定版 fb2606f 复测（2026-11-04）

### 操作
- 找到之前验证过的稳定版节点 B 固件提交：`fb2606f`（节点B完整固件开发，编译通过）。
- 该版本与当前 HEAD 的差异仅为 4 行 TCLK 放宽调用，其余完全相同。
- 临时切回 `fb2606f` 源码，`idf.py build` 成功（日志 `build_nodeB_stable_fb2606f.log`）。
- 节点 B 重新 erase-flash 后烧录稳定版（115200，Hash 校验通过）。

### 网关侧确认
- 复位网关后启动日志明确：`PANID=0xd989 channel=26`。
- `Zigbee: permit joining open for 180 seconds` 在启动 1.665 秒时出现，窗口确实打开。
- 网关 MQTT 当时不可达（`Host is unreachable`），但不影响 Zigbee 启动窗口。

### 实测结果
- 节点 B 稳定版在整个窗口内仍持续：`STEERING_RESULT status=ESP_FAIL bdb=3 short=0xfffe`，每 5 秒重试。
- 网关无 association、无 `Device joined`。
- 说明换回用户确认过的稳定版后仍扫不到网关 beacon。

### 结论与下一步
- 软件版本因素已排除：稳定版 fb2606f 与带 TCLK 修复版都失败。
- 网关侧 Zigbee 参数正确且窗口已开，节点 B 收不到 beacon。
- 下一步优先检查**网关 C6-1 的天线/ipex 座**（网关被多次搬动/烧录，天线松动会导致所有节点收不到 beacon）。
- 其次再检查节点 B 天线或换板。
"""

entry_add = """
## 追加 27 更新（2026-11-04）
- 已按用户要求回刷稳定版 fb2606f 并复测：仍 bdb=3。
- 网关启动窗口已确认（PANID=0xd989/channel=26/permit 180s）。
- 软件版本因素排除；下一步优先检查网关 C6-1 天线，再检查节点 B 天线/换板。
"""

with io.open(HANDOFF, "a", encoding="utf-8") as f:
    f.write(append_text)
print("appended handoff")

with io.open(ENTRY, "a", encoding="utf-8") as f:
    f.write(entry_add)
print("appended entry")

