#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Tidy the node-side TCLK comment."""
import io

p = r"C:\Users\HJB\Documents\iot-home\firmware\node_switch_zigbee\main\main.c"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

old = (
    "    /* Lab prototype: do not request a fresh TCLK exchange; the coordinator" + chr(10) +
    "     * may be unable to complete it, which previously removed this node." + chr(10) +
    "     * without leaving the joined network. */" + chr(10)
)
new = (
    "    /* Lab prototype: do not request a fresh TCLK exchange." + chr(10) +
    "     * The coordinator may be unable to complete it, which previously" + chr(10) +
    "     * removed this node from the network shortly after joining. */" + chr(10)
)

if old in t:
    t = t.replace(old, new, 1)
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)
    print("comment fixed")
else:
    print("comment block not found")

