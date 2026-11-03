#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Insert 2026-11-04 entry into HANDOFF/README.md index."""
import io

p = r"C:\Users\HJB\Documents\iot-home\docs\HANDOFF\README.md"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

anchor = "- [_2026-11-02.md]"
line = "- [_2026-11-04.md](_2026-11-04.md) — 网关115200烧录成功；节点B定位为TCLK交换失败；待物理重插复测" + chr(10)

if "_2026-11-04.md" in t:
    print("already indexed")
elif anchor in t:
    t = t.replace(anchor, line + anchor, 1)
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)
    print("inserted")
else:
    print("anchor not found")

