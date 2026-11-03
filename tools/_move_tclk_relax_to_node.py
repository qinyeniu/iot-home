#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Move TCLK relaxation from gateway to node side."""
import io

gw = r"C:\Users\HJB\Documents\iot-home\firmware\gateway\main\main.c"
nb = r"C:\Users\HJB\Documents\iot-home\firmware\node_switch_zigbee\main\main.c"

with io.open(gw, encoding="utf-8") as f:
    g = f.read()

call = "    esp_zb_secur_link_key_exchange_required_set(false);" + chr(10)
comment = (
    "    /* Lab prototype: do not require a fresh TCLK exchange for new end devices." + chr(10) +
    "     * Without this, a newly joined Node-B is removed with BDB TCLK_EX_FAILURE" + chr(10) +
    "     * shortly after association (gateway log: Device joined -> Device left). */" + chr(10)
)
g = g.replace(comment + call, "")
g = g.replace(call, "")
with io.open(gw, "w", encoding="utf-8", newline="") as f:
    f.write(g)
print("gateway call removed:", "esp_zb_secur_link_key_exchange_required_set" not in g)

with io.open(nb, encoding="utf-8") as f:
    n = f.read()

anchor = "    ESP_ERROR_CHECK(esp_zb_set_primary_network_channel_set(SWITCH_CHANNEL_MASK));" + chr(10)
add = (
    anchor +
    "    /* Lab prototype: do not request a fresh TCLK exchange; the coordinator" + chr(10) +
    "     * may be unable to complete it, which previously removed this node." + chr(10) +
    "     * without leaving the joined network. */" + chr(10) +
    "    esp_zb_secur_link_key_exchange_required_set(false);" + chr(10)
)
if anchor not in n:
    raise SystemExit("node anchor not found")
if "esp_zb_secur_link_key_exchange_required_set(false)" not in n:
    n = n.replace(anchor, add, 1)
    with io.open(nb, "w", encoding="utf-8", newline="") as f:
        f.write(n)
    print("node call added")
else:
    print("node already patched")

