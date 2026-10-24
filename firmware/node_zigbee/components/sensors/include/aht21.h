#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AHT21_I2C_ADDR_DEFAULT   0x38
#define AHT21_I2C_SPEED_DEFAULT  100000

typedef struct {
    i2c_master_bus_handle_t bus;
    uint8_t addr;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} aht21_config_t;

typedef struct {
    float temperature_c;
    float humidity_pct;
} aht21_data_t;

typedef struct aht21_device *aht21_handle_t;

esp_err_t aht21_init(const aht21_config_t *cfg, aht21_handle_t *out);
esp_err_t aht21_read(const aht21_handle_t handle, aht21_data_t *out);
esp_err_t aht21_deinit(aht21_handle_t handle);

#ifdef __cplusplus
}
#endif