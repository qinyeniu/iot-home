#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Refresh 2026-11-04 index line."""
import io

p = r"C:\Users\HJB\Documents\iot-home\docs\HANDOFF\README.md"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

old = "- [_2026-11-04.md](_2026-11-04.md) — 网关115200烧录成功；节点B定位为TCLK交换失败；待物理重插复测"
new = "- [_2026-11-04.md](_2026-11-04.md) — 网关115200烧录成功；节点B稳定版fb2606f复测仍bdb=3；下一步查网关天线"

if old in t:
    t = t.replace(old, new, 1)
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)
    print("updated")
else:
    print("line not found")

