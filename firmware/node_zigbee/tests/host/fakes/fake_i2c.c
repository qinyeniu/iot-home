#include "fake_i2c.h"

#include <string.h>

#include "esp_err.h"

struct i2c_master_bus_t {
    int unused;
};

struct i2c_master_dev_t {
    uint16_t address;
};

#define FAKE_I2C_MAX_DEVICES 8

static struct i2c_master_bus_t s_bus;
static struct i2c_master_dev_t s_devices[FAKE_I2C_MAX_DEVICES];
static size_t s_device_count;

static fake_i2c_profile_t s_profile;
static uint8_t s_bmp280_chip_id;
static uint8_t s_bmp280_calibration[24];
static uint8_t s_bmp280_measurement[6];
static uint16_t s_ens160_part_id;
static uint8_t s_ens160_status;
static uint8_t s_ens160_data[7];
static uint8_t s_mpu6050_who_am_i;
static uint8_t s_mpu6050_data[14];
static uint8_t s_aht21_data[8];
static size_t s_aht21_len;

static void copy_min(uint8_t *dst, size_t dst_len, const uint8_t *src,
                     size_t src_len)
{
    size_t n = dst_len < src_len ? dst_len : src_len;

    if (n > 0U) {
        memcpy(dst, src, n);
    }
    if (dst_len > n) {
        memset(dst + n, 0, dst_len - n);
    }
}

void fake_i2c_reset(void)
{
    s_device_count = 0U;
    s_profile = FAKE_I2C_PROFILE_NONE;
    s_bmp280_chip_id = 0x58U;
    memset(s_bmp280_calibration, 0, sizeof(s_bmp280_calibration));
    /* dig_p1 = 1，避免旧驱动在校准全零时提前进入除零分支。 */
    s_bmp280_calibration[6] = 0x01U;
    memset(s_bmp280_measurement, 0, sizeof(s_bmp280_measurement));
    s_ens160_part_id = 0x0160U;
    s_ens160_status = 0x01U;
    memset(s_ens160_data, 0, sizeof(s_ens160_data));
    s_mpu6050_who_am_i = 0x68U;
    memset(s_mpu6050_data, 0, sizeof(s_mpu6050_data));
    memset(s_aht21_data, 0, sizeof(s_aht21_data));
    s_aht21_len = 7U;
}

void fake_i2c_set_profile(fake_i2c_profile_t profile)
{
    s_profile = profile;
}

i2c_master_bus_handle_t fake_i2c_bus(void)
{
    return &s_bus;
}

void fake_i2c_set_bmp280_chip_id(uint8_t chip_id)
{
    s_bmp280_chip_id = chip_id;
}

void fake_i2c_set_bmp280_calibration(const uint8_t calibration[24])
{
    memcpy(s_bmp280_calibration, calibration, sizeof(s_bmp280_calibration));
}

void fake_i2c_set_bmp280_measurement(const uint8_t measurement[6])
{
    memcpy(s_bmp280_measurement, measurement, sizeof(s_bmp280_measurement));
}

void fake_i2c_set_ens160_part_id(uint16_t part_id)
{
    s_ens160_part_id = part_id;
}

void fake_i2c_set_ens160_status(uint8_t status)
{
    s_ens160_status = status;
}

void fake_i2c_set_ens160_data(const uint8_t data[7])
{
    memcpy(s_ens160_data, data, sizeof(s_ens160_data));
}

void fake_i2c_set_mpu6050_who_am_i(uint8_t who_am_i)
{
    s_mpu6050_who_am_i = who_am_i;
}

void fake_i2c_set_mpu6050_data(const uint8_t data[14])
{
    memcpy(s_mpu6050_data, data, sizeof(s_mpu6050_data));
}

void fake_i2c_set_aht21_data(const uint8_t *data, size_t len)
{
    size_t n = len < sizeof(s_aht21_data) ? len : sizeof(s_aht21_data);

    memset(s_aht21_data, 0, sizeof(s_aht21_data));
    if (n > 0U) {
        memcpy(s_aht21_data, data, n);
    }
    s_aht21_len = n;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus_handle,
                                    const i2c_device_config_t *dev_config,
                                    i2c_master_dev_handle_t *dev_handle)
{
    if (bus_handle == NULL || dev_config == NULL || dev_handle == NULL ||
        s_device_count >= FAKE_I2C_MAX_DEVICES) {
        return ESP_ERR_INVALID_ARG;
    }

    s_devices[s_device_count].address = dev_config->device_address;
    *dev_handle = &s_devices[s_device_count];
    ++s_device_count;
    return ESP_OK;
}

esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev_handle)
{
    return dev_handle != NULL ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev_handle,
                              const uint8_t *write_buffer, size_t write_size,
                              int xfer_timeout_ms)
{
    (void)xfer_timeout_ms;

    if (dev_handle == NULL || write_buffer == NULL || write_size == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    switch (s_profile) {
    case FAKE_I2C_PROFILE_BMP280:
        return (write_buffer[0] == 0xF4U || write_buffer[0] == 0xF5U)
                   ? ESP_OK
                   : ESP_ERR_NOT_SUPPORTED;
    case FAKE_I2C_PROFILE_ENS160:
        return (write_buffer[0] == 0x10U || write_buffer[0] == 0x13U)
                   ? ESP_OK
                   : ESP_ERR_NOT_SUPPORTED;
    case FAKE_I2C_PROFILE_MPU6050:
        return write_buffer[0] == 0x6BU ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
    case FAKE_I2C_PROFILE_AHT21:
        return (write_buffer[0] == 0xBEU || write_buffer[0] == 0xACU)
                   ? ESP_OK
                   : ESP_ERR_NOT_SUPPORTED;
    default:
        return ESP_ERR_INVALID_STATE;
    }
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t dev_handle,
                             uint8_t *read_buffer, size_t read_size,
                             int xfer_timeout_ms)
{
    (void)xfer_timeout_ms;

    if (dev_handle == NULL || read_buffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_profile == FAKE_I2C_PROFILE_AHT21) {
        copy_min(read_buffer, read_size, s_aht21_data, s_aht21_len);
        return ESP_OK;
    }

    memset(read_buffer, 0, read_size);
    return ESP_OK;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t dev_handle,
                                      const uint8_t *write_buffer,
                                      size_t write_size, uint8_t *read_buffer,
                                      size_t read_size, int xfer_timeout_ms)
{
    uint8_t reg;

    (void)xfer_timeout_ms;

    if (dev_handle == NULL || write_buffer == NULL || write_size != 1U ||
        read_buffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    reg = write_buffer[0];

    switch (s_profile) {
    case FAKE_I2C_PROFILE_BMP280:
        if (reg == 0xD0U) {
            copy_min(read_buffer, read_size, &s_bmp280_chip_id, 1U);
            return ESP_OK;
        }
        if (reg == 0x88U) {
            copy_min(read_buffer, read_size, s_bmp280_calibration,
                     sizeof(s_bmp280_calibration));
            return ESP_OK;
        }
        if (reg == 0xF7U) {
            copy_min(read_buffer, read_size, s_bmp280_measurement,
                     sizeof(s_bmp280_measurement));
            return ESP_OK;
        }
        break;
    case FAKE_I2C_PROFILE_ENS160: {
        uint8_t part_id[2] = {
            (uint8_t)(s_ens160_part_id & 0xFFU),
            (uint8_t)(s_ens160_part_id >> 8),
        };
        if (reg == 0x00U) {
            copy_min(read_buffer, read_size, part_id, sizeof(part_id));
            return ESP_OK;
        }
        if (reg == 0x20U) {
            copy_min(read_buffer, read_size, &s_ens160_status, 1U);
            return ESP_OK;
        }
        if (reg == 0x21U) {
            copy_min(read_buffer, read_size, s_ens160_data,
                     sizeof(s_ens160_data));
            return ESP_OK;
        }
        break;
    }
    case FAKE_I2C_PROFILE_MPU6050:
        if (reg == 0x75U) {
            copy_min(read_buffer, read_size, &s_mpu6050_who_am_i, 1U);
            return ESP_OK;
        }
        if (reg == 0x3BU) {
            copy_min(read_buffer, read_size, s_mpu6050_data,
                     sizeof(s_mpu6050_data));
            return ESP_OK;
        }
        break;
    default:
        break;
    }

    memset(read_buffer, 0, read_size);
    return ESP_ERR_NOT_FOUND;
}
