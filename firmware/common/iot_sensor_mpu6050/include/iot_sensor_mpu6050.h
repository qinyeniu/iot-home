#pragma once

#include <stdint.h>

#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_MPU6050_I2C_ADDR_DEFAULT 0x68U

/* AD0 接 GND 时必须为 0x68；0x70 是错误器件/错误接线，不默认容忍。 */
#define IOT_MPU6050_CHIP_ID 0x68U

#define IOT_MPU6050_FRAME_SIZE 14U

#define IOT_MPU6050_ACCEL_LSB_PER_G   16384.0f
#define IOT_MPU6050_GYRO_LSB_PER_DPS  131.0f
#define IOT_MPU6050_TEMP_LSB_PER_C    340.0f
#define IOT_MPU6050_TEMP_OFFSET_C     36.53f

#define IOT_MPU6050_TEMPERATURE_MIN_C (-40.0f)
#define IOT_MPU6050_TEMPERATURE_MAX_C 85.0f

typedef struct {
    float accel_x_g;
    float accel_y_g;
    float accel_z_g;
    float gyro_x_dps;
    float gyro_y_dps;
    float gyro_z_dps;
    float temperature_c;
} iot_mpu6050_sample_t;

/* 只有 0x68 被接受；其他 ID 返回 IOT_SENSOR_ERR_CHIP_ID。 */
iot_sensor_error_t iot_mpu6050_validate_chip_id(uint8_t chip_id);

/*
 * 解析 0x3B 起的 14 字节大端帧：
 * accel XYZ、temperature、gyro XYZ。
 * 温度超出 -40..85 C 返回 IOT_SENSOR_ERR_RANGE；失败时不修改 out。
 */
iot_sensor_error_t iot_mpu6050_decode_frame(
    const uint8_t raw[IOT_MPU6050_FRAME_SIZE],
    iot_mpu6050_sample_t *out);

#ifdef __cplusplus
}
#endif
