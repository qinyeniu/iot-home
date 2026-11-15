#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"

typedef enum {
    FAKE_I2C_PROFILE_NONE = 0,
    FAKE_I2C_PROFILE_BMP280,
    FAKE_I2C_PROFILE_ENS160,
    FAKE_I2C_PROFILE_MPU6050,
    FAKE_I2C_PROFILE_AHT21,
    FAKE_I2C_PROFILE_BH1750,
} fake_i2c_profile_t;

void fake_i2c_reset(void);
void fake_i2c_set_profile(fake_i2c_profile_t profile);
i2c_master_bus_handle_t fake_i2c_bus(void);

void fake_i2c_set_new_bus_error(esp_err_t err);
void fake_i2c_set_new_bus_null_handle(bool enabled);
void fake_i2c_set_del_bus_error(esp_err_t err);
void fake_i2c_set_reset_bus_error(esp_err_t err);
void fake_i2c_set_probe_error(esp_err_t err);
void fake_i2c_set_add_device_error(esp_err_t err);
void fake_i2c_set_add_device_null_handle(bool enabled);
void fake_i2c_set_remove_device_error(esp_err_t err);
uint32_t fake_i2c_new_bus_count(void);
uint32_t fake_i2c_del_bus_count(void);
uint32_t fake_i2c_reset_bus_count(void);
uint32_t fake_i2c_probe_count(void);
const i2c_master_bus_config_t *fake_i2c_last_bus_config(void);
uint16_t fake_i2c_last_probe_address(void);
int fake_i2c_last_probe_timeout_ms(void);
void fake_i2c_set_transmit_script(const esp_err_t *results, size_t count);
void fake_i2c_set_receive_script(const esp_err_t *results, size_t count);
void fake_i2c_set_transmit_receive_script(const esp_err_t *results,
                                          size_t count);
void fake_i2c_set_register_error(uint8_t reg, esp_err_t err);
void fake_i2c_set_write_register_error(uint8_t reg, esp_err_t err);
void fake_i2c_set_write_register_ignore(uint8_t reg, bool enabled);
uint32_t fake_i2c_transmit_count(void);
uint32_t fake_i2c_receive_count(void);
uint32_t fake_i2c_transmit_receive_count(void);
uint8_t fake_i2c_last_transmit_byte(void);
size_t fake_i2c_last_transmit_size(void);
uint32_t fake_i2c_add_device_count(void);
uint32_t fake_i2c_remove_device_count(void);

void fake_i2c_set_bmp280_chip_id(uint8_t chip_id);
void fake_i2c_set_bmp280_calibration(const uint8_t calibration[24]);
void fake_i2c_set_bmp280_measurement(const uint8_t measurement[6]);

void fake_i2c_set_ens160_part_id(uint16_t part_id);
void fake_i2c_set_ens160_status(uint8_t status);
void fake_i2c_set_ens160_data(const uint8_t data[7]);
void fake_i2c_set_ens160_measurement(uint8_t aqi, uint16_t tvoc,
                                     uint16_t eco2);
uint8_t fake_i2c_get_ens160_op_mode(void);
void fake_i2c_get_ens160_compensation(uint8_t out[4]);

void fake_i2c_set_mpu6050_who_am_i(uint8_t who_am_i);
void fake_i2c_set_mpu6050_data(const uint8_t data[14]);
void fake_i2c_set_mpu6050_register(uint8_t reg, uint8_t value);
uint8_t fake_i2c_get_mpu6050_register(uint8_t reg);

void fake_i2c_set_aht21_data(const uint8_t *data, size_t len);
void fake_i2c_set_bh1750_data(const uint8_t data[2]);
