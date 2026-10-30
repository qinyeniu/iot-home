# -*- coding: utf-8 -*-
# 节点 B 重测：MG90S 舵机慢速扫角 + L9110 风扇正反转（动作放慢，便于肉眼观察）
from machine import Pin, PWM
import time

print("=== 节点B 舵机+风扇 重新测试（慢速）===")

# ---------- 1. 舵机 MG90S: IO0, 50Hz PWM ----------
servo = PWM(Pin(0), freq=50)

def set_angle(us):
    # 脉宽 us：500us=0度, 1500us=90度, 2500us=180度
    servo.duty_u16(int(us / 20000 * 65535))

print(">>> 舵机: 0度 (0.5ms) 停留 2s")
set_angle(500)
time.sleep(2)

print(">>> 舵机: 90度 (1.5ms) 停留 2s")
set_angle(1500)
time.sleep(2)

print(">>> 舵机: 180度 (2.5ms) 停留 2s")
set_angle(2500)
time.sleep(2)

print(">>> 舵机: 回到 0度")
set_angle(500)
time.sleep(2)

servo.deinit()
print("=== 舵机部分完成 ===")

# ---------- 2. 风扇 L9110: IO6=INA, IO7=INB ----------
ina = Pin(6, Pin.OUT)
inb = Pin(7, Pin.OUT)
ina.value(1); inb.value(1)  # 初始停止
time.sleep(0.5)

print(">>> 风扇: 正转 5s (INA=0, INB=1)")
ina.value(0); inb.value(1)
time.sleep(5)

print(">>> 风扇: 停止 1s")
ina.value(1); inb.value(1)
time.sleep(1)

print(">>> 风扇: 反转 5s (INA=1, INB=0)")
ina.value(1); inb.value(0)
time.sleep(5)

print(">>> 风扇: 停止")
ina.value(1); inb.value(1)

print("=== 舵机+风扇 重测完成 ===")