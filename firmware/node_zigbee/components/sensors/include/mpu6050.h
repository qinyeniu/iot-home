#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPU6050_I2C_ADDR_DEFAULT   0x68
#define MPU6050_I2C_SPEED_DEFAULT  100000

typedef struct {
    i2c_master_bus_handle_t bus;
    uint8_t addr;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} mpu6050_config_t;

typedef struct {
    float accel_x_g;
    float accel_y_g;
    float accel_z_g;
    float gyro_x_dps;
    float gyro_y_dps;
    float gyro_z_dps;
    float temperature_c;
} mpu6050_data_t;

typedef struct mpu6050_device *mpu6050_handle_t;

esp_err_t mpu6050_init(const mpu6050_config_t *cfg, mpu6050_handle_t *out);
esp_err_t mpu6050_read(const mpu6050_handle_t handle, mpu6050_data_t *out);
esp_err_t mpu6050_deinit(mpu6050_handle_t handle);

#ifdef __cplusplus
}
#endif