# -*- coding: utf-8 -*-
# 节点 B 舵机测试：MG90S 扫角度（50Hz PWM，0.5ms~2.5ms）
from machine import Pin, PWM
import time

print("=== 节点B 舵机测试 (MG90S) ===")
servo = PWM(Pin(0), freq=50)  # 50Hz

def set_angle(us):
    # 脉宽 us（微秒），0.5ms=500us=0度，2.5ms=2500us=180度
    servo.duty_u16(int(us / 20000 * 65535))

try:
    print(">>> 舵机: 0度 (0.5ms) 停留 1.5 秒")
    set_angle(500)
    time.sleep(1.5)

    print(">>> 舵机: 90度 (1.5ms) 停留 1.5 秒")
    set_angle(1500)
    time.sleep(1.5)

    print(">>> 舵机: 180度 (2.5ms) 停留 1.5 秒")
    set_angle(2500)
    time.sleep(1.5)

    print(">>> 舵机: 回到 90度")
    set_angle(1500)
    time.sleep(1)

    servo.deinit()
    print("=== 舵机测试完成 ===")
except Exception as e:
    servo.deinit()
    print("舵机测试失败: %r" % e)
