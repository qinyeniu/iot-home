#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Fix literal backslash-n in HANDOFF README index."""
import io

p = r"C:\Users\HJB\Documents\iot-home\docs\HANDOFF\README.md"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

bad = "\\n"
if bad in t:
    t2 = t.replace(bad, chr(10))
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t2)
    print("fixed", t.count(bad))
else:
    print("no literal backslash-n")

