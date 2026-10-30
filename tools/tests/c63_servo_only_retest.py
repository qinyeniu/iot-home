# -*- coding: utf-8 -*-
# 节点 B 舵机专项重试：MG90S IO0 扫角（每段 3 秒）
from machine import Pin, PWM
import time

print("=== 节点B 舵机专项测试（IO0）===")
servo = PWM(Pin(0), freq=50)

def set_angle(us):
    servo.duty_u16(int(us / 20000 * 65535))

try:
    print(">>> 0度 (0.5ms) 停留 3s")
    set_angle(500)
    time.sleep(3)

    print(">>> 90度 (1.5ms) 停留 3s")
    set_angle(1500)
    time.sleep(3)

    print(">>> 180度 (2.5ms) 停留 3s")
    set_angle(2500)
    time.sleep(3)

    print(">>> 回到 0度")
    set_angle(500)
    time.sleep(3)

    servo.deinit()
    print("=== 舵机专项测试完成 ===")
except Exception as e:
    servo.deinit()
    print("舵机测试失败: %r" % e)