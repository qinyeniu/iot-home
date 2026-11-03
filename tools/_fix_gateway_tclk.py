#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Normalize the TCLK patch block in gateway main.c."""
import io

p = r"C:\Users\HJB\Documents\iot-home\firmware\gateway\main\main.c"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

anchor = "    esp_zb_init(&zb_cfg);"
next_line = "    esp_zb_set_primary_network_channel_set(ESP_ZB_CHANNEL_MASK);"
i = t.find(anchor)
j = t.find(next_line, i)
if i < 0 or j < 0:
    raise SystemExit("anchors not found")

block = (
    anchor + chr(10) +
    chr(10) +
    "    /* Lab prototype: do not require a fresh TCLK exchange for new end devices." + chr(10) +
    "     * Without this, a newly joined Node-B is removed with BDB TCLK_EX_FAILURE" + chr(10) +
    "     * shortly after association (gateway log: Device joined -> Device left). */" + chr(10) +
    "    esp_zb_secur_link_key_exchange_required_set(false);" + chr(10)
)

t2 = t[:i] + block + t[j:]
with io.open(p, "w", encoding="utf-8", newline="") as f:
    f.write(t2)
print("normalized")

