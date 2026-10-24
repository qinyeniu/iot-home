#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ENS160_I2C_ADDR_DEFAULT   0x53
#define ENS160_I2C_SPEED_DEFAULT  100000
#define ENS160_PART_ID            0x0160

typedef struct {
    i2c_master_bus_handle_t bus;
    uint8_t addr;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} ens160_config_t;

typedef struct {
    uint16_t eco2_ppm;
    uint16_t tvoc_ppb;
    uint8_t aqi;
    bool valid;
    bool data_error;
} ens160_data_t;

typedef struct ens160_device *ens160_handle_t;

esp_err_t ens160_init(const ens160_config_t *cfg, ens160_handle_t *out);
esp_err_t ens160_read(const ens160_handle_t handle, ens160_data_t *out);
esp_err_t ens160_set_temp_humidity(ens160_handle_t handle, float temp_c, float humidity_pct);
esp_err_t ens160_deinit(ens160_handle_t handle);

#ifdef __cplusplus
}
#endif