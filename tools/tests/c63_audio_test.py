# -*- coding: utf-8 -*-
# 节点 B 音频测试：MAX98357A 输出提示音（MicroPython I2S）
try:
    from machine import Pin, I2S
    import math
    import time

    print("=== 节点B 音频测试 (MAX98357A) ===")
    print("检查 I2S 支持...")

    # MAX98357A: BCLK=IO14, WS=IO20, DIN=IO5
    # 生成 1kHz 正弦波提示音 2 秒
    bclk = Pin(14)
    ws = Pin(20)
    dout = Pin(5)

    audio_out = I2S(0,
                   sck=bclk,
                   ws=ws,
                   sd=dout,
                   mode=I2S.TX,
                   bits=16,
                   format=I2S.MONO,
                   rate=16000,
                   ibuf=20000)

    print("I2S 初始化成功，播放 1kHz 提示音 2 秒...")
    samples = bytearray()
    for i in range(16000 * 2):
        v = int(20000 * math.sin(2 * math.pi * 1000 * i / 16000))
        samples += v.to_bytes(2, "little", signed=True)

    audio_out.write(samples)
    time.sleep(2.5)
    audio_out.deinit()
    print("=== 音频测试完成（应听到 1kHz 提示音）===")

except Exception as e:
    print("音频测试失败: %r" % e)
    print("（若报错说明 MicroPython 不支持 I2S 或引脚不对，不影响硬件）")
