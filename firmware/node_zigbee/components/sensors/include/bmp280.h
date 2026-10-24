#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BMP280_I2C_ADDR_DEFAULT   0x76
#define BMP280_I2C_SPEED_DEFAULT  100000
#define BMP280_CHIP_ID            0x58

typedef struct {
    i2c_master_bus_handle_t bus;
    uint8_t addr;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} bmp280_config_t;

typedef struct {
    float temperature_c;
    float pressure_hpa;
} bmp280_data_t;

typedef struct bmp280_device *bmp280_handle_t;

esp_err_t bmp280_init(const bmp280_config_t *cfg, bmp280_handle_t *out);
esp_err_t bmp280_read(const bmp280_handle_t handle, bmp280_data_t *out);
esp_err_t bmp280_deinit(bmp280_handle_t handle);

#ifdef __cplusplus
}
#endif