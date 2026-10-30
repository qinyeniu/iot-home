# -*- coding: utf-8 -*-
# 节点 B 输出驱动测试（安全项）：继电器 + 蜂鸣器 + 风扇
from machine import Pin
import time

print("=== 节点B 输出驱动测试（安全项）===")

# 1. 继电器：IO4 低=吸合
relay = Pin(4, Pin.OUT)
relay.value(1)  # 初始释放
print(">>> 继电器: 拉低 2 秒（应听到吸合声）")
relay.value(0)
time.sleep(2)
relay.value(1)
print(">>> 继电器: 已释放")

time.sleep(0.5)

# 2. 蜂鸣器：IO1 低=响
buzzer = Pin(1, Pin.OUT)
buzzer.value(1)  # 初始不响
print(">>> 蜂鸣器: 拉低 2 秒（应发声）")
buzzer.value(0)
time.sleep(2)
buzzer.value(1)
print(">>> 蜂鸣器: 已静音")

time.sleep(0.5)

# 3. 风扇：IO6=INA, IO7=INB
ina = Pin(6, Pin.OUT)
inb = Pin(7, Pin.OUT)
ina.value(1); inb.value(1)  # 停止
time.sleep(0.2)
print(">>> 风扇: 正转 2 秒 (INA=0, INB=1)")
ina.value(0); inb.value(1)
time.sleep(2)
print(">>> 风扇: 反转 2 秒 (INA=1, INB=0)")
ina.value(1); inb.value(0)
time.sleep(2)
ina.value(1); inb.value(1)
print(">>> 风扇: 停止")

print("=== 安全项测试完成 ===")
