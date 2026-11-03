#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Insert esp_zb_secur_link_key_exchange_required_set(false) after esp_zb_init in gateway main.c."""
import io

p = r"C:\Users\HJB\Documents\iot-home\firmware\gateway\main\main.c"
with io.open(p, encoding="utf-8") as f:
    t = f.read()

anchor = "    esp_zb_init(&zb_cfg);\n"
insert = (
    "\\n"
    "    /* Lab prototype: do not require a fresh TCLK exchange for new end devices.\\n"
    "     * Without this, a newly joined Node-B is removed with BDB TCLK_EX_FAILURE\\n"
    "     * shortly after association (gateway log: Device joined -> Device left). */\\n"
    "    esp_zb_secur_link_key_exchange_required_set(false);\\n"
)

if anchor not in t:
    raise SystemExit("anchor not found")
if "esp_zb_secur_link_key_exchange_required_set(false)" in t:
    print("already patched")
else:
    t = t.replace(anchor, anchor + insert, 1)
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)
    print("patched")

