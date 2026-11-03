#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Insert 2026-11-02 and 2026-11-01 entries into HANDOFF/README.md index."""
import io

p = r"C:\Users\HJB\Documents\iot-home\docs\HANDOFF\README.md"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

anchor = "- [_2026-10-31.md]"
new_lines = (
    "- [_2026-11-02.md](_2026-11-02.md) — 网关 RF 转发构建通过；首次烧录在 460800 波特率切换时失败（未写入）；用户称节点 B 曾组网成功，待重试\\n"
    "- [_2026-11-01.md](_2026-11-01.md) — 网关 MQTT->节点B RF 转发映射开发完成 + 完整构建通过\\n"
)

if "_2026-11-02.md" in t:
    print("already indexed")
elif anchor in t:
    t = t.replace(anchor, new_lines + anchor, 1)
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)
    print("inserted")
else:
    print("anchor not found")

