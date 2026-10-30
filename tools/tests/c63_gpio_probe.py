# -*- coding: utf-8 -*-
# 节点 B 接线探测脚本：只读 GPIO 电平，不驱动任何输出
from machine import Pin
import time

pins = {
    "IO0_舵机信号": 0,
    "IO1_蜂鸣器": 1,
    "IO4_继电器IN": 4,
    "IO5_MAX_DIN": 5,
    "IO6_风扇INA": 6,
    "IO7_风扇INB": 7,
    "IO14_MAX_BCLK": 14,
    "IO20_MAX_WS": 20,
}

print("=== 节点B GPIO 只读探测 ===")
for name, num in pins.items():
    try:
        p = Pin(num, Pin.IN, Pin.PULL_UP)
        val = p.value()
        print("%s (IO%d) = %d" % (name, num, val))
    except Exception as e:
        print("%s (IO%d) = ERROR: %s" % (name, num, e))
    time.sleep_ms(50)

print("=== 探测完成 ===")
