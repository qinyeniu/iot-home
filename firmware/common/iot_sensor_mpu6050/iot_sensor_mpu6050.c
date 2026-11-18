#include "iot_sensor_mpu6050.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "iot_mpu6050"

#define MPU6050_REG_DATA         0x3BU
#define MPU6050_REG_GYRO_CONFIG  0x1BU
#define MPU6050_REG_ACCEL_CONFIG 0x1CU
#define MPU6050_REG_PWR_MGMT_1   0x6BU
#define MPU6050_REG_WHO_AM_I     0x75U

#define MPU6050_PWR_RESET        0x80U
#define MPU6050_PWR_WAKE         0x01U
#define MPU6050_GYRO_FS_250      0x00U
#define MPU6050_ACCEL_FS_2G      0x00U

#define MPU6050_RESET_DELAY_MS   100U
#define MPU6050_WAKE_DELAY_MS    30U

struct iot_mpu6050_device {
    iot_i2c_bus_t *bus;
    i2c_master_dev_handle_t dev;
    uint8_t address;
    uint32_t timeout_ms;
    iot_mpu6050_variant_t variant;
    iot_driver_health_t health;
};

static iot_sensor_error_t mpu6050_classify_bus_error(esp_err_t err)
{
    return err == ESP_ERR_TIMEOUT ? IOT_SENSOR_ERR_TIMEOUT
                                  : IOT_SENSOR_ERR_BUS;
}

static esp_err_t mpu6050_map_error(iot_sensor_error_t error)
{
    switch (error) {
    case IOT_SENSOR_OK:
        return ESP_OK;
    case IOT_SENSOR_ERR_INVALID_ARG:
        return ESP_ERR_INVALID_ARG;
    case IOT_SENSOR_ERR_NOT_INITIALIZED:
    case IOT_SENSOR_ERR_NOT_READY:
        return ESP_ERR_INVALID_STATE;
    case IOT_SENSOR_ERR_TIMEOUT:
        return ESP_ERR_TIMEOUT;
    case IOT_SENSOR_ERR_RANGE:
    case IOT_SENSOR_ERR_CHIP_ID:
    case IOT_SENSOR_ERR_PROTOCOL:
    case IOT_SENSOR_ERR_CRC:
        return ESP_ERR_INVALID_RESPONSE;
    default:
        return ESP_FAIL;
    }
}

static void mpu6050_record_failure(iot_mpu6050_handle_t handle,
                                   iot_sensor_error_t error)
{
    iot_sensor_health_on_failure(&handle->health, error,
                                 esp_timer_get_time());
}

static esp_err_t mpu6050_read_register(iot_mpu6050_handle_t handle,
                                       uint8_t reg, uint8_t *data,
                                       size_t len)
{
    return iot_i2c_bus_write_read(handle->bus, handle->dev, &reg, 1U,
                                  data, len, (int)handle->timeout_ms);
}

static esp_err_t mpu6050_write_register(iot_mpu6050_handle_t handle,
                                        uint8_t reg, uint8_t value)
{
    const uint8_t data[] = {reg, value};

    return iot_i2c_bus_write(handle->bus, handle->dev, data,
                             sizeof(data), (int)handle->timeout_ms);
}

static esp_err_t mpu6050_read_chip_id(iot_mpu6050_handle_t handle)
{
    uint8_t chip_id = 0U;
    iot_mpu6050_variant_t variant;
    esp_err_t err = mpu6050_read_register(handle, MPU6050_REG_WHO_AM_I,
                                          &chip_id, 1U);

    if (err != ESP_OK) {
        return err;
    }
    if (iot_mpu6050_variant_from_chip_id(chip_id, &variant) != IOT_SENSOR_OK) {
        ESP_LOGW(TAG,
                 "chip ID mismatch: got 0x%02x expected 0x%02x or 0x%02x",
                 (unsigned)chip_id, (unsigned)IOT_MPU6050_CHIP_ID,
                 (unsigned)IOT_MPU6500_CHIP_ID);
        return ESP_ERR_NOT_FOUND;
    }
    handle->variant = variant;
    ESP_LOGI(TAG, "detected %s (WHO_AM_I=0x%02x)",
             variant == IOT_MPU6050_VARIANT_MPU6500 ? "MPU6500" : "MPU6050",
             (unsigned)chip_id);
    return ESP_OK;
}

static esp_err_t mpu6050_verify_register(iot_mpu6050_handle_t handle,
                                         uint8_t reg, uint8_t expected)
{
    uint8_t value = 0U;
    esp_err_t err = mpu6050_read_register(handle, reg, &value, 1U);

    if (err != ESP_OK) {
        return err;
    }
    return value == expected ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t mpu6050_configure(iot_mpu6050_handle_t handle)
{
    esp_err_t err;

    err = mpu6050_write_register(handle, MPU6050_REG_PWR_MGMT_1,
                                 MPU6050_PWR_RESET);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(MPU6050_RESET_DELAY_MS));

    err = mpu6050_write_register(handle, MPU6050_REG_PWR_MGMT_1,
                                 MPU6050_PWR_WAKE);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(MPU6050_WAKE_DELAY_MS));

    err = mpu6050_write_register(handle, MPU6050_REG_GYRO_CONFIG,
                                 MPU6050_GYRO_FS_250);
    if (err != ESP_OK) {
        return err;
    }
    err = mpu6050_write_register(handle, MPU6050_REG_ACCEL_CONFIG,
                                 MPU6050_ACCEL_FS_2G);
    if (err != ESP_OK) {
        return err;
    }

    err = mpu6050_verify_register(handle, MPU6050_REG_PWR_MGMT_1,
                                  MPU6050_PWR_WAKE);
    if (err != ESP_OK) {
        return err;
    }
    err = mpu6050_verify_register(handle, MPU6050_REG_GYRO_CONFIG,
                                  MPU6050_GYRO_FS_250);
    if (err != ESP_OK) {
        return err;
    }
    return mpu6050_verify_register(handle, MPU6050_REG_ACCEL_CONFIG,
                                   MPU6050_ACCEL_FS_2G);
}

static int16_t read_be16(const uint8_t *raw)
{
    return (int16_t)(((uint16_t)raw[0] << 8) | (uint16_t)raw[1]);
}

iot_sensor_error_t iot_mpu6050_validate_chip_id(uint8_t chip_id)
{
    iot_mpu6050_variant_t variant;

    return iot_mpu6050_variant_from_chip_id(chip_id, &variant);
}

iot_sensor_error_t iot_mpu6050_variant_from_chip_id(
    uint8_t chip_id, iot_mpu6050_variant_t *out)
{
    if (out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    switch (chip_id) {
    case IOT_MPU6050_CHIP_ID:
        *out = IOT_MPU6050_VARIANT_MPU6050;
        return IOT_SENSOR_OK;
    case IOT_MPU6500_CHIP_ID:
        *out = IOT_MPU6050_VARIANT_MPU6500;
        return IOT_SENSOR_OK;
    default:
        return IOT_SENSOR_ERR_CHIP_ID;
    }
}

iot_sensor_error_t iot_mpu6050_decode_frame_variant(
    const uint8_t raw[IOT_MPU6050_FRAME_SIZE],
    iot_mpu6050_variant_t variant,
    iot_mpu6050_sample_t *out)
{
    iot_mpu6050_sample_t sample;
    float temp_lsb_per_c;
    float temp_offset_c;

    if (raw == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    switch (variant) {
    case IOT_MPU6050_VARIANT_MPU6050:
        temp_lsb_per_c = IOT_MPU6050_TEMP_LSB_PER_C;
        temp_offset_c = IOT_MPU6050_TEMP_OFFSET_C;
        break;
    case IOT_MPU6050_VARIANT_MPU6500:
        temp_lsb_per_c = IOT_MPU6500_TEMP_LSB_PER_C;
        temp_offset_c = IOT_MPU6500_TEMP_OFFSET_C;
        break;
    default:
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    sample.accel_x_g =
        (float)read_be16(&raw[0]) / IOT_MPU6050_ACCEL_LSB_PER_G;
    sample.accel_y_g =
        (float)read_be16(&raw[2]) / IOT_MPU6050_ACCEL_LSB_PER_G;
    sample.accel_z_g =
        (float)read_be16(&raw[4]) / IOT_MPU6050_ACCEL_LSB_PER_G;
    sample.temperature_c =
        (float)read_be16(&raw[6]) / temp_lsb_per_c + temp_offset_c;
    sample.gyro_x_dps =
        (float)read_be16(&raw[8]) / IOT_MPU6050_GYRO_LSB_PER_DPS;
    sample.gyro_y_dps =
        (float)read_be16(&raw[10]) / IOT_MPU6050_GYRO_LSB_PER_DPS;
    sample.gyro_z_dps =
        (float)read_be16(&raw[12]) / IOT_MPU6050_GYRO_LSB_PER_DPS;

    if (sample.temperature_c < IOT_MPU6050_TEMPERATURE_MIN_C ||
        sample.temperature_c > IOT_MPU6050_TEMPERATURE_MAX_C) {
        return IOT_SENSOR_ERR_RANGE;
    }

    *out = sample;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_mpu6050_decode_frame(
    const uint8_t raw[IOT_MPU6050_FRAME_SIZE],
    iot_mpu6050_sample_t *out)
{
    return iot_mpu6050_decode_frame_variant(
        raw, IOT_MPU6050_VARIANT_MPU6050, out);
}

esp_err_t iot_mpu6050_init(const iot_mpu6050_config_t *config,
                           iot_mpu6050_handle_t *out)
{
    iot_mpu6050_handle_t handle;
    i2c_device_config_t dev_config = {0};
    uint8_t address;
    uint32_t speed_hz;
    uint32_t timeout_ms;
    esp_err_t err;

    if (config == NULL || out == NULL || config->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    address = config->address == 0U ? IOT_MPU6050_I2C_ADDR_DEFAULT
                                    : config->address;
    speed_hz = config->scl_speed_hz == 0U ? IOT_MPU6050_SCL_SPEED_DEFAULT
                                          : config->scl_speed_hz;
    timeout_ms = config->timeout_ms == 0U ? IOT_MPU6050_TIMEOUT_MS_DEFAULT
                                          : config->timeout_ms;
    if (address > 0x7FU ||
        speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        speed_hz > IOT_I2C_BUS_MAX_SCL_HZ ||
        timeout_ms > IOT_MPU6050_TIMEOUT_MS_MAX) {
        return ESP_ERR_INVALID_ARG;
    }

    handle = calloc(1U, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->bus = config->bus;
    handle->address = address;
    handle->timeout_ms = timeout_ms;
    iot_sensor_health_reset(&handle->health);
    iot_sensor_health_mark_initialized(&handle->health);

    dev_config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_config.device_address = address;
    dev_config.scl_speed_hz = speed_hz;
    err = iot_i2c_bus_add_device(handle->bus, &dev_config, &handle->dev);
    if (err != ESP_OK) {
        free(handle);
        return err;
    }

    err = iot_i2c_bus_probe(handle->bus, handle->address,
                            (int)handle->timeout_ms);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no ACK at 0x%02x: %s", (unsigned)address,
                 esp_err_to_name(err));
    }
    if (err == ESP_OK) {
        err = mpu6050_read_chip_id(handle);
    }
    if (err == ESP_OK) {
        err = mpu6050_configure(handle);
    }
    if (err != ESP_OK) {
        (void)iot_i2c_bus_remove_device(handle->bus, handle->dev);
        free(handle);
        return err;
    }

    handle->health.online = true;
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_mpu6050_probe(iot_mpu6050_handle_t handle)
{
    bool chip_id_stage = false;
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_probe(handle->bus, handle->address,
                            (int)handle->timeout_ms);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no ACK at 0x%02x: %s", (unsigned)handle->address,
                 esp_err_to_name(err));
    }
    if (err == ESP_OK) {
        chip_id_stage = true;
        err = mpu6050_read_chip_id(handle);
    }
    if (err != ESP_OK) {
        mpu6050_record_failure(handle,
                               chip_id_stage && err == ESP_ERR_NOT_FOUND
                                   ? IOT_SENSOR_ERR_CHIP_ID
                                   : mpu6050_classify_bus_error(err));
        return err;
    }

    handle->health.online = true;
    handle->health.last_error = IOT_SENSOR_OK;
    handle->health.consecutive_failures = 0U;
    return ESP_OK;
}

esp_err_t iot_mpu6050_read(iot_mpu6050_handle_t handle,
                           iot_mpu6050_sample_t *out)
{
    uint8_t frame[IOT_MPU6050_FRAME_SIZE];
    iot_mpu6050_sample_t sample;
    iot_sensor_error_t decode_error;
    esp_err_t err;

    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = mpu6050_read_register(handle, MPU6050_REG_DATA, frame,
                                sizeof(frame));
    if (err != ESP_OK) {
        mpu6050_record_failure(handle, mpu6050_classify_bus_error(err));
        return err;
    }

    decode_error = iot_mpu6050_decode_frame_variant(frame, handle->variant,
                                                    &sample);
    if (decode_error != IOT_SENSOR_OK) {
        mpu6050_record_failure(handle, decode_error);
        return mpu6050_map_error(decode_error);
    }

    *out = sample;
    iot_sensor_health_on_success(&handle->health, esp_timer_get_time(),
                                 true);
    return ESP_OK;
}

esp_err_t iot_mpu6050_recover(iot_mpu6050_handle_t handle)
{
    iot_sensor_error_t error = IOT_SENSOR_OK;
    bool chip_id_stage = false;
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    iot_sensor_health_on_recover_attempt(&handle->health);
    err = iot_i2c_bus_reset(handle->bus);
    if (err == ESP_OK) {
        err = iot_i2c_bus_probe(handle->bus, handle->address,
                                (int)handle->timeout_ms);
    }
    if (err == ESP_OK) {
        chip_id_stage = true;
        err = mpu6050_read_chip_id(handle);
    }
    if (err == ESP_OK) {
        err = mpu6050_configure(handle);
    }

    if (err != ESP_OK) {
        if (chip_id_stage && err == ESP_ERR_NOT_FOUND) {
            error = IOT_SENSOR_ERR_CHIP_ID;
        } else if (err == ESP_ERR_INVALID_RESPONSE) {
            error = IOT_SENSOR_ERR_PROTOCOL;
        } else {
            error = mpu6050_classify_bus_error(err);
        }
    }

    iot_sensor_health_on_recover_result(&handle->health, err == ESP_OK,
                                        esp_timer_get_time());
    if (err == ESP_OK) {
        handle->health.online = true;
        handle->health.last_error = IOT_SENSOR_OK;
        handle->health.consecutive_failures = 0U;
    } else {
        handle->health.online = false;
        handle->health.last_error = error;
        handle->health.consecutive_failures++;
        handle->health.last_error_us = esp_timer_get_time();
        if (error == IOT_SENSOR_ERR_TIMEOUT) {
            handle->health.timeout_errors++;
        } else if (error == IOT_SENSOR_ERR_BUS) {
            handle->health.bus_errors++;
        } else if (error == IOT_SENSOR_ERR_PROTOCOL) {
            handle->health.protocol_errors++;
        }
    }
    return err;
}

esp_err_t iot_mpu6050_get_health(iot_mpu6050_handle_t handle,
                                 iot_driver_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out, &handle->health, sizeof(*out));
    return ESP_OK;
}

esp_err_t iot_mpu6050_deinit(iot_mpu6050_handle_t handle)
{
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    err = iot_i2c_bus_remove_device(handle->bus, handle->dev);
    if (err != ESP_OK) {
        return err;
    }

    iot_sensor_health_mark_deinitialized(&handle->health);
    free(handle);
    return ESP_OK;
}
