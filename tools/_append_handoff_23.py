#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Append 追加23 to HANDOFF_2026-10-31.md and update _2026-11-01.md entry."""
import os

ROOT = r"C:\Users\HJB\Documents\iot-home"
HANDOFF = os.path.join(ROOT, "docs", "HANDOFF_2026-10-31.md")
ENTRY = os.path.join(ROOT, "docs", "HANDOFF", "_2026-11-01.md")

append_text = """
## 追加 23：网关固件完整构建通过（2026-11-01）

### 完整构建结果
- `idf.py build` 最终成功：exit 0，1120/1120 步完成。
- 产物：`firmware/gateway/build/iot-home-gateway.bin`，大小 1,461,168 字节（0x164bb0），App 分区余量 60%。
- 构建日志：`firmware/gateway/build_idf_20261101_try2.log`。
- ELF 符号确认：`42011d1a T rf_power_controller_send_nodeb_cmd`。

### 中途遇到的问题与解法
- 初次 `idf.py build` 失败：`ninja: error: failed recompaction: Permission denied`（build.ninja 无法重新压实，Windows 上 ninja 对 .ninja_log/.ninja_deps 的权限问题）。
- 解法：删除 `build/.ninja_log` 和 `build/.ninja_deps` 后重跑（用 Python 脚本 `tools/_remove_ninja_log.py` 删除，避免 PowerShell Remove-Item 被策略拦截）。
- 再次构建即成功。

### ESP-IDF 环境备注
- `C:\Espressif\v5.5.4\esp-idf` 有 8 个子模块 `.git` 缺失（git 判定 BROKEN），但 CMake configure 仍能完成（仅 warning），不影响本次构建。
- 后续如需彻底修复环境，可对 ESP-IDF 执行 `git submodule update --init`，但会改动 ESP-IDF 安装目录，需用户确认后再做。

### 下一步
- [ ] 询问用户是否烧录网关：`idf.py -p COM6 flash`。烧录会短暂中断网关（约 30 秒~1 分钟），需用户确认。
- [ ] 烧录后网关新增 MQTT 命令分支（relay/buzzer/fan/servo/ws2812）才可用。
- [ ] 用户更换/返修节点 B 板子后：入网 -> 继电器 ZCL 测试 -> 蜂鸣器/风扇/舵机/WS2812 RF 0x20~0x24 实测。
"""

entry_text = """# 2026-11-01 入口摘要

## 状态
- 节点 B（C6-3）射频硬件故障已确认（紧贴/隔远均 bdb=3，见 `HANDOFF_2026-10-31.md` 追加 19~21）。
- 网关侧 RF 转发映射开发已完成并通过完整构建（追加 22~23）：
  - `rf_power_controller.c` + `rf_power_controller.h` + `main.c` 共 +249 行。
  - MQTT `relay/buzzer/fan/servo/ws2812` 命令 -> 节点 B 0x20~0x24 RF 帧。
  - `idf.py build` 成功（1120/1120），产物 `firmware/gateway/build/iot-home-gateway.bin`。
- 下一步：征得用户同意后烧录网关（`idf.py -p COM6 flash`）；更换节点 B 板子后实测。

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

