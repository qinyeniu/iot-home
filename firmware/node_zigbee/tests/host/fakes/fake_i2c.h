#pragma once

#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"

typedef enum {
    FAKE_I2C_PROFILE_NONE = 0,
    FAKE_I2C_PROFILE_BMP280,
    FAKE_I2C_PROFILE_ENS160,
    FAKE_I2C_PROFILE_MPU6050,
    FAKE_I2C_PROFILE_AHT21,
} fake_i2c_profile_t;

void fake_i2c_reset(void);
void fake_i2c_set_profile(fake_i2c_profile_t profile);
i2c_master_bus_handle_t fake_i2c_bus(void);

void fake_i2c_set_bmp280_chip_id(uint8_t chip_id);
void fake_i2c_set_bmp280_calibration(const uint8_t calibration[24]);
void fake_i2c_set_bmp280_measurement(const uint8_t measurement[6]);

void fake_i2c_set_ens160_part_id(uint16_t part_id);
void fake_i2c_set_ens160_status(uint8_t status);
void fake_i2c_set_ens160_data(const uint8_t data[7]);

void fake_i2c_set_mpu6050_who_am_i(uint8_t who_am_i);
void fake_i2c_set_mpu6050_data(const uint8_t data[14]);

void fake_i2c_set_aht21_data(const uint8_t *data, size_t len);
