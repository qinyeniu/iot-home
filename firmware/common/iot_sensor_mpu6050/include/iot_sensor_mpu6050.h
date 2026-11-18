#pragma once

#include <stdint.h>

#include "iot_i2c_bus.h"
#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_MPU6050_I2C_ADDR_DEFAULT 0x68U

/* AD0 接 GND 时必须为 0x68。 */
#define IOT_MPU6050_CHIP_ID 0x68U
/*
 * MPU6500 常见于 GY-521 兼容板：I2C 地址与寄存器布局和 MPU6050 相同，
 * 但温度换算是 raw/333.87+21（MPU6050 为 raw/340+36.53）。
 * 仅这两个已记录型号被接受，其他 WHO_AM_I 仍按错误芯片拒绝。
 */
#define IOT_MPU6500_CHIP_ID 0x70U

#define IOT_MPU6050_FRAME_SIZE 14U

#define IOT_MPU6050_ACCEL_LSB_PER_G   16384.0f
#define IOT_MPU6050_GYRO_LSB_PER_DPS  131.0f
#define IOT_MPU6050_TEMP_LSB_PER_C    340.0f
#define IOT_MPU6050_TEMP_OFFSET_C     36.53f
#define IOT_MPU6500_TEMP_LSB_PER_C    333.87f
#define IOT_MPU6500_TEMP_OFFSET_C     21.0f

#define IOT_MPU6050_TEMPERATURE_MIN_C (-40.0f)
#define IOT_MPU6050_TEMPERATURE_MAX_C 85.0f

#define IOT_MPU6050_SCL_SPEED_DEFAULT  100000U
#define IOT_MPU6050_TIMEOUT_MS_DEFAULT 100U
#define IOT_MPU6050_TIMEOUT_MS_MAX     1000U

typedef struct {
    float accel_x_g;
    float accel_y_g;
    float accel_z_g;
    float gyro_x_dps;
    float gyro_y_dps;
    float gyro_z_dps;
    float temperature_c;
} iot_mpu6050_sample_t;

typedef struct {
    iot_i2c_bus_t *bus;
    uint8_t address;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} iot_mpu6050_config_t;

typedef enum {
    IOT_MPU6050_VARIANT_MPU6050 = 0,
    IOT_MPU6050_VARIANT_MPU6500 = 1,
} iot_mpu6050_variant_t;

typedef struct iot_mpu6050_device *iot_mpu6050_handle_t;

/* 0x68（MPU6050）与 0x70（MPU6500）被接受；其他返回 CHIP_ID。 */
iot_sensor_error_t iot_mpu6050_validate_chip_id(uint8_t chip_id);

/* 把 WHO_AM_I 映射为具体型号；未知 ID 返回 CHIP_ID 且不修改 out。 */
iot_sensor_error_t iot_mpu6050_variant_from_chip_id(
    uint8_t chip_id, iot_mpu6050_variant_t *out);

/*
 * 解析 0x3B 起的 14 字节大端帧：
 * accel XYZ、temperature、gyro XYZ。
 * 温度超出 -40..85 C 返回 IOT_SENSOR_ERR_RANGE；失败时不修改 out。
 */
iot_sensor_error_t iot_mpu6050_decode_frame(
    const uint8_t raw[IOT_MPU6050_FRAME_SIZE],
    iot_mpu6050_sample_t *out);

/* 按指定型号换算；variant 未知返回 INVALID_ARG。 */
iot_sensor_error_t iot_mpu6050_decode_frame_variant(
    const uint8_t raw[IOT_MPU6050_FRAME_SIZE],
    iot_mpu6050_variant_t variant, iot_mpu6050_sample_t *out);

/*
 * 初始化 MPU6050：注册设备、探测地址、校验 WHO_AM_I、软复位、唤醒，
 * 写入 ±2g / ±250 dps 量程并回读校验。任一阶段失败都会回滚设备注册。
 * 芯片 ID 不匹配返回 ESP_ERR_NOT_FOUND，配置回读不一致返回
 * ESP_ERR_INVALID_RESPONSE。
 */
esp_err_t iot_mpu6050_init(const iot_mpu6050_config_t *config,
                           iot_mpu6050_handle_t *out);

/* 探测地址并校验 WHO_AM_I；NACK 返回 ESP_ERR_NOT_FOUND。 */
esp_err_t iot_mpu6050_probe(iot_mpu6050_handle_t handle);

/*
 * 读取 0x3B 起的 14 字节帧并换算。失败时不修改 out；
 * RANGE/PROTOCOL 映射为 ESP_ERR_INVALID_RESPONSE，总线错误原样返回。
 */
esp_err_t iot_mpu6050_read(iot_mpu6050_handle_t handle,
                           iot_mpu6050_sample_t *out);

/* 复位总线、重新校验 ID、软复位并重写配置。 */
esp_err_t iot_mpu6050_recover(iot_mpu6050_handle_t handle);

esp_err_t iot_mpu6050_get_health(iot_mpu6050_handle_t handle,
                                 iot_driver_health_t *out);

/* 从总线移除设备并释放句柄；移除失败时保留句柄供重试。 */
esp_err_t iot_mpu6050_deinit(iot_mpu6050_handle_t handle);

#ifdef __cplusplus
}
#endif
