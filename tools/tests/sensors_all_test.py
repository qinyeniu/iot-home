"""节点 A 综合传感器测试（MicroPython 版，跑在 ESP32-C6 测试台 C6-3 上）。

I2C 总线：SDA=IO2、SCL=IO3，100kHz。
预期 5 个地址：
  0x23 BH1750 光照
  0x38 AHT21 温湿度（ENS160 模块自带）
  0x53 ENS160 空气质量（eCO2 / TVOC）
  0x68 MPU6050 六轴
  0x76 BMP280 气压
"""
from machine import I2C, Pin
import time

I2C_SDA = 2
I2C_SCL = 3
I2C_FREQ = 100000

ADDR_BH1750 = 0x23
ADDR_AHT21 = 0x38
ADDR_ENS160 = 0x53
ADDR_MPU6050 = 0x68
ADDR_BMP280 = 0x76

i2c = I2C(0, sda=Pin(I2C_SDA), scl=Pin(I2C_SCL), freq=I2C_FREQ)
print("SCAN:", [hex(a) for a in i2c.scan()])


def read_aht21():
    """AHT21 温湿度（协议与 AHT20 相同）"""
    i2c.writeto(ADDR_AHT21, b"\xbe\x08\x00")
    time.sleep_ms(10)
    i2c.writeto(ADDR_AHT21, b"\xac\x33\x00")
    time.sleep_ms(80)
    d = None
    for _ in range(10):
        try:
            d = i2c.readfrom(ADDR_AHT21, 6)
            break
        except OSError:
            time.sleep_ms(50)
    if d is None:
        raise OSError("AHT21 read timeout")
    hum_raw = (d[1] << 12) | (d[2] << 4) | (d[3] >> 4)
    temp_raw = ((d[3] & 0x0F) << 16) | (d[4] << 8) | d[5]
    hum = round(hum_raw / 1048576 * 100, 1)
    temp = round(temp_raw / 1048576 * 200 - 50, 2)
    return temp, hum


def read_bh1750():
    """BH1750 光照"""
    i2c.writeto(ADDR_BH1750, b"\x10")
    time.sleep_ms(180)
    d = i2c.readfrom(ADDR_BH1750, 2)
    raw = (d[0] << 8) | d[1]
    return raw / 1.2


def read_bmp280():
    """BMP280 温度 + 气压（I2C）"""
    # 读校准参数（部分）
    cal = {}
    def u16(reg):
        d = i2c.readfrom_mem(ADDR_BMP280, reg, 2)
        return d[0] | (d[1] << 8)
    def s16(reg):
        v = u16(reg)
        return v - 65536 if v >= 32768 else v
    cal["t1"] = u16(0x88)
    cal["t2"] = s16(0x8A)
    cal["t3"] = s16(0x8C)
    cal["p1"] = u16(0x8E)
    cal["p2"] = s16(0x90)
    cal["p3"] = s16(0x92)
    cal["p4"] = s16(0x94)
    cal["p5"] = s16(0x96)
    cal["p6"] = s16(0x98)
    cal["p7"] = s16(0x9A)
    cal["p8"] = s16(0x9C)
    cal["p9"] = s16(0x9E)

    # 复位 + 配置：正常模式，温度 x1，气压 x1（过采样 1）
    i2c.writeto_mem(ADDR_BMP280, 0xE0, b"\xB6")  # reset
    time.sleep_ms(10)
    i2c.writeto_mem(ADDR_BMP280, 0xF4, b"\x55")  # ctrl_meas: normal mode, osrs_t=1, osrs_p=1
    i2c.writeto_mem(ADDR_BMP280, 0xF5, b"\x00")  # config: standby 0.5ms, filter off
    time.sleep_ms(100)

    d = i2c.readfrom_mem(ADDR_BMP280, 0xF7, 6)
    adc_p = ((d[0] << 12) | (d[1] << 4) | (d[2] >> 4))
    adc_t = ((d[3] << 12) | (d[4] << 4) | (d[5] >> 4))

    # 温度补偿
    var1 = (adc_t / 16384.0 - cal["t1"] / 1024.0) * cal["t2"]
    var2 = ((adc_t / 131072.0 - cal["t1"] / 8192.0) ** 2) * cal["t3"]
    t_fine = var1 + var2
    temp = t_fine / 5120.0

    # 气压补偿
    var1 = t_fine / 2.0 - 64000.0
    var2 = var1 * var1 * cal["p6"] / 32768.0
    var2 = var2 + var1 * cal["p5"] * 2.0
    var2 = var2 / 4.0 + cal["p4"] * 65536.0
    var1 = (cal["p3"] * var1 * var1 / 524288.0 + cal["p2"] * var1) / 524288.0
    var1 = (1.0 + var1 / 32768.0) * cal["p1"]
    if var1 == 0:
        raise OSError("BMP280 pressure div0")
    p = 1048576.0 - adc_p
    p = (p - var2 / 4096.0) * 6250.0 / var1
    var1 = cal["p9"] * p * p / 2147483648.0
    var2 = p * cal["p8"] / 32768.0
    p = p + (var1 + var2 + cal["p7"]) / 16.0
    return temp, p / 100.0  # hPa


def read_ens160():
    """ENS160 eCO2 + TVOC（需先检查状态）"""
    # 读 PART_ID（0x00-0x01），应为 0x0160
    pid = i2c.readfrom_mem(ADDR_ENS160, 0x00, 2)
    part_id = pid[0] | (pid[1] << 8)
    # 读 STATUS（0x20）：bit0 STATVALID，bit2 DATAERR
    status = i2c.readfrom_mem(ADDR_ENS160, 0x20, 1)[0]
    # 设置工作模式：0x10 =标准（IDLE=0x00, 标准=0x02, 深度=0x01）-> 写 OP_MODE 0x10 前先写 0x02
    i2c.writeto_mem(ADDR_ENS160, 0x10, b"\x02")  # 标准工作模式
    time.sleep_ms(20)
    # 读 eCO2（0x24-0x25）、TVOC（0x26-0x27）
    eco2_d = i2c.readfrom_mem(ADDR_ENS160, 0x24, 2)
    tvoc_d = i2c.readfrom_mem(ADDR_ENS160, 0x26, 2)
    eco2 = eco2_d[0] | (eco2_d[1] << 8)
    tvoc = tvoc_d[0] | (tvoc_d[1] << 8)
    return part_id, status, eco2, tvoc


def read_mpu6050():
    """MPU6050 加速度 + 陀螺仪（需先唤醒）"""
    # WHO_AM_I (0x75) 应为 0x68
    who = i2c.readfrom_mem(ADDR_MPU6050, 0x75, 1)[0]
    # 唤醒：PWR_MGMT_1 (0x6B) = 0x00（用内部时钟，唤醒）
    i2c.writeto_mem(ADDR_MPU6050, 0x6B, b"\x00")
    time.sleep_ms(100)
    # 加速度（ACCEL_XOUT_H 0x3B），6 字节
    accel = i2c.readfrom_mem(ADDR_MPU6050, 0x3B, 6)
    # 陀螺仪（GYRO_XOUT_H 0x43），6 字节
    gyro = i2c.readfrom_mem(ADDR_MPU6050, 0x43, 6)

    def s16(hi, lo):
        v = (hi << 8) | lo
        return v - 65536 if v >= 32768 else v

    ax = s16(accel[0], accel[1]) / 16384.0  # ±2g
    ay = s16(accel[2], accel[3]) / 16384.0
    az = s16(accel[4], accel[5]) / 16384.0
    gx = s16(gyro[0], gyro[1]) / 131.0  # ±250°/s
    gy = s16(gyro[2], gyro[3]) / 131.0
    gz = s16(gyro[4], gyro[5]) / 131.0
    return who, (ax, ay, az), (gx, gy, gz)


print("=== 传感器综合测试开始 ===")
for round_no in range(1, 4):
    print(f"\n--- ROUND {round_no} ---")
    parts = []

    try:
        t, h = read_aht21()
        parts.append(f"AHT21: {t}C {h}%")
    except Exception as e:
        parts.append(f"AHT21: FAIL({e})")

    try:
        lux = read_bh1750()
        parts.append(f"BH1750: {lux:.0f}lx")
    except Exception as e:
        parts.append(f"BH1750: FAIL({e})")

    try:
        pid, status, eco2, tvoc = read_ens160()
        parts.append(f"ENS160: id=0x{pid:04X} st={status:#x} eCO2={eco2}ppm TVOC={tvoc}ppb")
    except Exception as e:
        parts.append(f"ENS160: FAIL({e})")

    try:
        temp, pres = read_bmp280()
        parts.append(f"BMP280: {temp:.1f}C {pres:.1f}hPa")
    except Exception as e:
        parts.append(f"BMP280: FAIL({e})")

    try:
        who, accel, gyro = read_mpu6050()
        parts.append(f"MPU6050: who={who:#x} a=({accel[0]:.2f},{accel[1]:.2f},{accel[2]:.2f})g g=({gyro[0]:.1f},{gyro[1]:.1f},{gyro[2]:.1f})dps")
    except Exception as e:
        parts.append(f"MPU6050: FAIL({e})")

    print(" | ".join(parts))
    time.sleep_ms(500)

print("\n=== 传感器综合测试结束 ===")
