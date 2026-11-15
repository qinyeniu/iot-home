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
#define FAKE_I2C_MAX_SCRIPT  8

static struct i2c_master_bus_t s_bus;
static struct i2c_master_dev_t s_devices[FAKE_I2C_MAX_DEVICES];
static size_t s_device_count;
static i2c_master_bus_config_t s_last_bus_config;
static esp_err_t s_new_bus_error;
static bool s_new_bus_null_handle;
static esp_err_t s_del_bus_error;
static esp_err_t s_reset_bus_error;
static esp_err_t s_probe_error;
static esp_err_t s_add_device_error;
static bool s_add_device_null_handle;
static esp_err_t s_remove_device_error;
static uint32_t s_new_bus_count;
static uint32_t s_del_bus_count;
static uint32_t s_reset_bus_count;
static uint32_t s_probe_count;
static uint16_t s_last_probe_address;
static int s_last_probe_timeout_ms;
static esp_err_t s_transmit_script[FAKE_I2C_MAX_SCRIPT];
static size_t s_transmit_script_len;
static size_t s_transmit_script_pos;
static bool s_transmit_script_active;
static esp_err_t s_receive_script[FAKE_I2C_MAX_SCRIPT];
static size_t s_receive_script_len;
static size_t s_receive_script_pos;
static bool s_receive_script_active;
static esp_err_t s_transmit_receive_script[FAKE_I2C_MAX_SCRIPT];
static size_t s_transmit_receive_script_len;
static size_t s_transmit_receive_script_pos;
static bool s_transmit_receive_script_active;
static uint8_t s_register_error_reg;
static esp_err_t s_register_error;
static bool s_register_error_active;
static uint8_t s_write_register_error_reg;
static esp_err_t s_write_register_error;
static bool s_write_register_error_active;
static uint8_t s_write_register_ignore_reg;
static bool s_write_register_ignore_active;
static uint32_t s_transmit_count;
static uint32_t s_receive_count;
static uint32_t s_transmit_receive_count;
static uint8_t s_last_transmit_byte;
static size_t s_last_transmit_size;
static uint32_t s_add_device_count;
static uint32_t s_remove_device_count;

static fake_i2c_profile_t s_profile;
static uint8_t s_bmp280_chip_id;
static uint8_t s_bmp280_calibration[24];
static uint8_t s_bmp280_measurement[6];
static uint16_t s_ens160_part_id;
static uint8_t s_ens160_status;
static uint8_t s_ens160_data[7];
static uint8_t s_ens160_op_mode;
static uint8_t s_ens160_compensation[4];
static uint8_t s_mpu6050_who_am_i;
static uint8_t s_mpu6050_data[14];
static uint8_t s_mpu6050_registers[128];
static uint8_t s_aht21_data[8];
static size_t s_aht21_len;
static uint8_t s_bh1750_data[2];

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
    memset(&s_last_bus_config, 0, sizeof(s_last_bus_config));
    s_new_bus_error = ESP_OK;
    s_new_bus_null_handle = false;
    s_del_bus_error = ESP_OK;
    s_reset_bus_error = ESP_OK;
    s_probe_error = ESP_OK;
    s_add_device_error = ESP_OK;
    s_add_device_null_handle = false;
    s_remove_device_error = ESP_OK;
    s_new_bus_count = 0U;
    s_del_bus_count = 0U;
    s_reset_bus_count = 0U;
    s_probe_count = 0U;
    s_last_probe_address = 0U;
    s_last_probe_timeout_ms = 0;
    s_transmit_script_len = 0U;
    s_transmit_script_pos = 0U;
    s_transmit_script_active = false;
    s_receive_script_len = 0U;
    s_receive_script_pos = 0U;
    s_receive_script_active = false;
    s_transmit_receive_script_len = 0U;
    s_transmit_receive_script_pos = 0U;
    s_transmit_receive_script_active = false;
    s_register_error_reg = 0U;
    s_register_error = ESP_OK;
    s_register_error_active = false;
    s_write_register_error_reg = 0U;
    s_write_register_error = ESP_OK;
    s_write_register_error_active = false;
    s_write_register_ignore_reg = 0U;
    s_write_register_ignore_active = false;
    s_transmit_count = 0U;
    s_receive_count = 0U;
    s_transmit_receive_count = 0U;
    s_last_transmit_byte = 0U;
    s_last_transmit_size = 0U;
    s_add_device_count = 0U;
    s_remove_device_count = 0U;
    s_profile = FAKE_I2C_PROFILE_NONE;
    s_bmp280_chip_id = 0x58U;
    memset(s_bmp280_calibration, 0, sizeof(s_bmp280_calibration));
    /* dig_p1 = 1，避免旧驱动在校准全零时提前进入除零分支。 */
    s_bmp280_calibration[6] = 0x01U;
    memset(s_bmp280_measurement, 0, sizeof(s_bmp280_measurement));
    s_ens160_part_id = 0x0160U;
    s_ens160_status = 0x81U;
    memset(s_ens160_data, 0, sizeof(s_ens160_data));
    s_ens160_op_mode = 0U;
    memset(s_ens160_compensation, 0, sizeof(s_ens160_compensation));
    s_mpu6050_who_am_i = 0x68U;
    memset(s_mpu6050_data, 0, sizeof(s_mpu6050_data));
    memset(s_mpu6050_registers, 0, sizeof(s_mpu6050_registers));
    s_mpu6050_registers[0x6BU] = 0x40U;
    memset(s_aht21_data, 0, sizeof(s_aht21_data));
    s_aht21_len = 7U;
    memset(s_bh1750_data, 0, sizeof(s_bh1750_data));
}

void fake_i2c_set_profile(fake_i2c_profile_t profile)
{
    s_profile = profile;
}

i2c_master_bus_handle_t fake_i2c_bus(void)
{
    return &s_bus;
}

void fake_i2c_set_new_bus_error(esp_err_t err)
{
    s_new_bus_error = err;
}

void fake_i2c_set_new_bus_null_handle(bool enabled)
{
    s_new_bus_null_handle = enabled;
}

void fake_i2c_set_del_bus_error(esp_err_t err)
{
    s_del_bus_error = err;
}

void fake_i2c_set_reset_bus_error(esp_err_t err)
{
    s_reset_bus_error = err;
}

void fake_i2c_set_probe_error(esp_err_t err)
{
    s_probe_error = err;
}

void fake_i2c_set_add_device_error(esp_err_t err)
{
    s_add_device_error = err;
}

void fake_i2c_set_add_device_null_handle(bool enabled)
{
    s_add_device_null_handle = enabled;
}

void fake_i2c_set_remove_device_error(esp_err_t err)
{
    s_remove_device_error = err;
}

uint32_t fake_i2c_new_bus_count(void)
{
    return s_new_bus_count;
}

uint32_t fake_i2c_del_bus_count(void)
{
    return s_del_bus_count;
}

uint32_t fake_i2c_reset_bus_count(void)
{
    return s_reset_bus_count;
}

uint32_t fake_i2c_probe_count(void)
{
    return s_probe_count;
}

const i2c_master_bus_config_t *fake_i2c_last_bus_config(void)
{
    return &s_last_bus_config;
}

uint16_t fake_i2c_last_probe_address(void)
{
    return s_last_probe_address;
}

int fake_i2c_last_probe_timeout_ms(void)
{
    return s_last_probe_timeout_ms;
}

static void set_script(esp_err_t *script, size_t *script_len,
                       size_t *script_pos, bool *active,
                       const esp_err_t *results, size_t count)
{
    size_t n = count < FAKE_I2C_MAX_SCRIPT ? count : FAKE_I2C_MAX_SCRIPT;

    *script_len = 0U;
    *script_pos = 0U;
    *active = false;
    if (results == NULL || n == 0U) {
        return;
    }

    memcpy(script, results, n * sizeof(*script));
    *script_len = n;
    *active = true;
}

static bool next_script(const esp_err_t *script, size_t script_len,
                        size_t *script_pos, bool active, esp_err_t *result)
{
    if (!active) {
        return false;
    }
    if (*script_pos >= script_len) {
        *result = ESP_ERR_INVALID_STATE;
        return true;
    }

    *result = script[*script_pos];
    ++*script_pos;
    return true;
}

void fake_i2c_set_transmit_script(const esp_err_t *results, size_t count)
{
    set_script(s_transmit_script, &s_transmit_script_len,
               &s_transmit_script_pos, &s_transmit_script_active,
               results, count);
}

void fake_i2c_set_receive_script(const esp_err_t *results, size_t count)
{
    set_script(s_receive_script, &s_receive_script_len,
               &s_receive_script_pos, &s_receive_script_active,
               results, count);
}

void fake_i2c_set_transmit_receive_script(const esp_err_t *results,
                                          size_t count)
{
    set_script(s_transmit_receive_script, &s_transmit_receive_script_len,
               &s_transmit_receive_script_pos,
               &s_transmit_receive_script_active, results, count);
}

void fake_i2c_set_register_error(uint8_t reg, esp_err_t err)
{
    s_register_error_reg = reg;
    s_register_error = err;
    s_register_error_active = true;
}

void fake_i2c_set_write_register_error(uint8_t reg, esp_err_t err)
{
    s_write_register_error_reg = reg;
    s_write_register_error = err;
    s_write_register_error_active = true;
}

void fake_i2c_set_write_register_ignore(uint8_t reg, bool enabled)
{
    s_write_register_ignore_reg = reg;
    s_write_register_ignore_active = enabled;
}

uint32_t fake_i2c_transmit_count(void)
{
    return s_transmit_count;
}

uint32_t fake_i2c_receive_count(void)
{
    return s_receive_count;
}

uint32_t fake_i2c_transmit_receive_count(void)
{
    return s_transmit_receive_count;
}

uint8_t fake_i2c_last_transmit_byte(void)
{
    return s_last_transmit_byte;
}

size_t fake_i2c_last_transmit_size(void)
{
    return s_last_transmit_size;
}

uint32_t fake_i2c_add_device_count(void)
{
    return s_add_device_count;
}

uint32_t fake_i2c_remove_device_count(void)
{
    return s_remove_device_count;
}

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *bus_config,
                             i2c_master_bus_handle_t *ret_bus_handle)
{
    if (bus_config == NULL || ret_bus_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_new_bus_count;
    s_last_bus_config = *bus_config;
    if (s_new_bus_error != ESP_OK) {
        return s_new_bus_error;
    }

    *ret_bus_handle = s_new_bus_null_handle ? NULL : &s_bus;
    return ESP_OK;
}

esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus_handle)
{
    if (bus_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_del_bus_count;
    return s_del_bus_error;
}

esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t bus_handle)
{
    if (bus_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_reset_bus_count;
    return s_reset_bus_error;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus_handle,
                           uint16_t address, int xfer_timeout_ms)
{
    if (bus_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_probe_count;
    s_last_probe_address = address;
    s_last_probe_timeout_ms = xfer_timeout_ms;
    return s_probe_error;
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

void fake_i2c_set_ens160_measurement(uint8_t aqi, uint16_t tvoc,
                                     uint16_t eco2)
{
    s_ens160_data[0] = aqi;
    s_ens160_data[1] = (uint8_t)(tvoc & 0xFFU);
    s_ens160_data[2] = (uint8_t)(tvoc >> 8);
    s_ens160_data[3] = (uint8_t)(eco2 & 0xFFU);
    s_ens160_data[4] = (uint8_t)(eco2 >> 8);
    s_ens160_data[5] = 0U;
    s_ens160_data[6] = 0U;
}

uint8_t fake_i2c_get_ens160_op_mode(void)
{
    return s_ens160_op_mode;
}

void fake_i2c_get_ens160_compensation(uint8_t out[4])
{
    memcpy(out, s_ens160_compensation, sizeof(s_ens160_compensation));
}

void fake_i2c_set_mpu6050_who_am_i(uint8_t who_am_i)
{
    s_mpu6050_who_am_i = who_am_i;
}

void fake_i2c_set_mpu6050_data(const uint8_t data[14])
{
    memcpy(s_mpu6050_data, data, sizeof(s_mpu6050_data));
}

void fake_i2c_set_mpu6050_register(uint8_t reg, uint8_t value)
{
    if (reg < sizeof(s_mpu6050_registers)) {
        s_mpu6050_registers[reg] = value;
    }
}

uint8_t fake_i2c_get_mpu6050_register(uint8_t reg)
{
    return reg < sizeof(s_mpu6050_registers) ? s_mpu6050_registers[reg]
                                             : 0U;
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

void fake_i2c_set_bh1750_data(const uint8_t data[2])
{
    if (data == NULL) {
        memset(s_bh1750_data, 0, sizeof(s_bh1750_data));
        return;
    }
    memcpy(s_bh1750_data, data, sizeof(s_bh1750_data));
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus_handle,
                                    const i2c_device_config_t *dev_config,
                                    i2c_master_dev_handle_t *dev_handle)
{
    if (bus_handle == NULL || dev_config == NULL || dev_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_add_device_count;
    if (s_add_device_error != ESP_OK) {
        return s_add_device_error;
    }
    if (s_device_count >= FAKE_I2C_MAX_DEVICES) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_add_device_null_handle) {
        *dev_handle = NULL;
        return ESP_OK;
    }

    s_devices[s_device_count].address = dev_config->device_address;
    *dev_handle = &s_devices[s_device_count];
    ++s_device_count;
    return ESP_OK;
}

esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev_handle)
{
    if (dev_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_remove_device_count;
    return s_remove_device_error;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev_handle,
                              const uint8_t *write_buffer, size_t write_size,
                              int xfer_timeout_ms)
{
    esp_err_t scripted_result;

    (void)xfer_timeout_ms;

    if (dev_handle == NULL || write_buffer == NULL || write_size == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_transmit_count;
    s_last_transmit_byte = write_buffer[0];
    s_last_transmit_size = write_size;
    if (next_script(s_transmit_script, s_transmit_script_len,
                    &s_transmit_script_pos, s_transmit_script_active,
                    &scripted_result)) {
        return scripted_result;
    }
    if (s_write_register_error_active &&
        write_buffer[0] == s_write_register_error_reg) {
        return s_write_register_error;
    }

    switch (s_profile) {
    case FAKE_I2C_PROFILE_BMP280:
        return (write_buffer[0] == 0xF4U || write_buffer[0] == 0xF5U)
                   ? ESP_OK
                   : ESP_ERR_NOT_SUPPORTED;
    case FAKE_I2C_PROFILE_ENS160: {
        uint8_t reg = write_buffer[0];

        if (reg != 0x10U && reg != 0x13U) {
            return ESP_ERR_NOT_SUPPORTED;
        }
        if (s_write_register_ignore_active &&
            reg == s_write_register_ignore_reg) {
            return ESP_OK;
        }
        if (reg == 0x10U && write_size >= 2U) {
            s_ens160_op_mode = write_buffer[1];
        } else if (reg == 0x13U && write_size >= 5U) {
            memcpy(s_ens160_compensation, &write_buffer[1], 4U);
        }
        return ESP_OK;
    }
    case FAKE_I2C_PROFILE_MPU6050: {
        uint8_t reg = write_buffer[0];

        if (reg != 0x6BU && reg != 0x1BU && reg != 0x1CU) {
            return ESP_ERR_NOT_SUPPORTED;
        }
        if (!(s_write_register_ignore_active &&
              reg == s_write_register_ignore_reg) &&
            write_size >= 2U) {
            s_mpu6050_registers[reg] = write_buffer[1];
        }
        return ESP_OK;
    }
    case FAKE_I2C_PROFILE_AHT21:
        return (write_buffer[0] == 0xBEU || write_buffer[0] == 0xACU)
                   ? ESP_OK
                   : ESP_ERR_NOT_SUPPORTED;
    case FAKE_I2C_PROFILE_BH1750:
        return (write_buffer[0] == 0x10U || write_buffer[0] == 0x20U)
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
    esp_err_t scripted_result;

    (void)xfer_timeout_ms;

    if (dev_handle == NULL || read_buffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ++s_receive_count;
    if (next_script(s_receive_script, s_receive_script_len,
                    &s_receive_script_pos, s_receive_script_active,
                    &scripted_result)) {
        return scripted_result;
    }

    if (s_profile == FAKE_I2C_PROFILE_AHT21) {
        copy_min(read_buffer, read_size, s_aht21_data, s_aht21_len);
        return ESP_OK;
    }
    if (s_profile == FAKE_I2C_PROFILE_BH1750) {
        copy_min(read_buffer, read_size, s_bh1750_data,
                 sizeof(s_bh1750_data));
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
    esp_err_t scripted_result;
    uint8_t reg;

    (void)xfer_timeout_ms;

    if (dev_handle == NULL || write_buffer == NULL || write_size != 1U ||
        read_buffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    reg = write_buffer[0];

    ++s_transmit_receive_count;
    if (next_script(s_transmit_receive_script,
                    s_transmit_receive_script_len,
                    &s_transmit_receive_script_pos,
                    s_transmit_receive_script_active, &scripted_result)) {
        return scripted_result;
    }
    if (s_register_error_active && reg == s_register_error_reg) {
        return s_register_error;
    }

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
        if (reg == 0x10U) {
            copy_min(read_buffer, read_size, &s_ens160_op_mode, 1U);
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
        if (reg == 0x6BU || reg == 0x1BU || reg == 0x1CU) {
            copy_min(read_buffer, read_size, &s_mpu6050_registers[reg], 1U);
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
