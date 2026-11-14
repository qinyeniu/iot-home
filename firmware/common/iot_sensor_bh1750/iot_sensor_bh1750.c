#include "iot_sensor_bh1750.h"

#include <stdlib.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

struct iot_bh1750_device {
    iot_i2c_bus_t *bus;
    i2c_master_dev_handle_t dev;
    uint8_t address;
    uint32_t timeout_ms;
    iot_bh1750_mode_t mode;
    iot_driver_health_t health;
};

static uint8_t bh1750_command(iot_bh1750_mode_t mode)
{
    return mode == IOT_BH1750_MODE_ONE_SHOT_H ? IOT_BH1750_CMD_ONE_H
                                              : IOT_BH1750_CMD_CONT_H;
}

static iot_sensor_error_t bh1750_classify_bus_error(esp_err_t err)
{
    return err == ESP_ERR_TIMEOUT ? IOT_SENSOR_ERR_TIMEOUT
                                  : IOT_SENSOR_ERR_BUS;
}

static void bh1750_record_failure(iot_bh1750_handle_t handle,
                                  iot_sensor_error_t error)
{
    iot_sensor_health_on_failure(&handle->health, error,
                                 esp_timer_get_time());
}

iot_sensor_error_t iot_bh1750_decode_raw(uint16_t raw,
                                         iot_bh1750_sample_t *out)
{
    if (out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    out->lux = (float)raw / 1.2f;
    out->saturated = raw == IOT_BH1750_RAW_SATURATED;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_bh1750_decode_frame(
    const uint8_t frame[IOT_BH1750_FRAME_SIZE], iot_bh1750_sample_t *out)
{
    uint16_t raw;

    if (frame == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    raw = ((uint16_t)frame[0] << 8) | (uint16_t)frame[1];
    return iot_bh1750_decode_raw(raw, out);
}

esp_err_t iot_bh1750_init(const iot_bh1750_config_t *config,
                          iot_bh1750_handle_t *out)
{
    iot_bh1750_handle_t handle;
    i2c_device_config_t dev_config = {0};
    uint8_t address;
    uint32_t speed_hz;
    uint32_t timeout_ms;
    esp_err_t err;

    if (config == NULL || out == NULL || config->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    address = config->address == 0U ? IOT_BH1750_I2C_ADDR_DEFAULT
                                    : config->address;
    speed_hz = config->scl_speed_hz == 0U ? IOT_BH1750_SCL_SPEED_DEFAULT
                                          : config->scl_speed_hz;
    timeout_ms = config->timeout_ms == 0U ? IOT_BH1750_TIMEOUT_MS_DEFAULT
                                          : config->timeout_ms;
    if (address > 0x7FU ||
        speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        speed_hz > IOT_I2C_BUS_MAX_SCL_HZ ||
        timeout_ms > IOT_BH1750_TIMEOUT_MS_MAX ||
        (config->mode != IOT_BH1750_MODE_CONTINUOUS_H &&
         config->mode != IOT_BH1750_MODE_ONE_SHOT_H)) {
        return ESP_ERR_INVALID_ARG;
    }

    handle = calloc(1U, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->bus = config->bus;
    handle->address = address;
    handle->timeout_ms = timeout_ms;
    handle->mode = config->mode;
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
        (void)iot_i2c_bus_remove_device(handle->bus, handle->dev);
        free(handle);
        return err;
    }

    handle->health.online = true;
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_bh1750_probe(iot_bh1750_handle_t handle)
{
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    err = iot_i2c_bus_probe(handle->bus, handle->address,
                            (int)handle->timeout_ms);
    if (err != ESP_OK) {
        bh1750_record_failure(handle, bh1750_classify_bus_error(err));
        return err;
    }

    handle->health.online = true;
    handle->health.last_error = IOT_SENSOR_OK;
    handle->health.consecutive_failures = 0U;
    return ESP_OK;
}

esp_err_t iot_bh1750_read(iot_bh1750_handle_t handle,
                          iot_bh1750_sample_t *out)
{
    uint8_t command;
    uint8_t frame[IOT_BH1750_FRAME_SIZE];
    iot_bh1750_sample_t sample;
    iot_sensor_error_t decode_error;
    esp_err_t err;

    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    command = bh1750_command(handle->mode);
    err = iot_i2c_bus_write(handle->bus, handle->dev, &command,
                            sizeof(command), (int)handle->timeout_ms);
    if (err != ESP_OK) {
        bh1750_record_failure(handle, bh1750_classify_bus_error(err));
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(IOT_BH1750_CONVERSION_TIME_MS));

    err = iot_i2c_bus_read(handle->bus, handle->dev, frame, sizeof(frame),
                           (int)handle->timeout_ms);
    if (err != ESP_OK) {
        bh1750_record_failure(handle, bh1750_classify_bus_error(err));
        return err;
    }

    decode_error = iot_bh1750_decode_frame(frame, &sample);
    if (decode_error != IOT_SENSOR_OK) {
        bh1750_record_failure(handle, decode_error);
        return ESP_ERR_INVALID_RESPONSE;
    }

    *out = sample;
    iot_sensor_health_on_success(&handle->health, esp_timer_get_time(),
                                 true);
    return ESP_OK;
}

esp_err_t iot_bh1750_recover(iot_bh1750_handle_t handle)
{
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

    iot_sensor_health_on_recover_result(&handle->health, err == ESP_OK,
                                        esp_timer_get_time());
    if (err == ESP_OK) {
        handle->health.online = true;
        handle->health.last_error = IOT_SENSOR_OK;
        handle->health.consecutive_failures = 0U;
    } else {
        iot_sensor_error_t error = bh1750_classify_bus_error(err);

        handle->health.online = false;
        handle->health.last_error = error;
        handle->health.consecutive_failures++;
        handle->health.last_error_us = esp_timer_get_time();
        if (error == IOT_SENSOR_ERR_TIMEOUT) {
            handle->health.timeout_errors++;
        } else {
            handle->health.bus_errors++;
        }
    }
    return err;
}

esp_err_t iot_bh1750_get_health(iot_bh1750_handle_t handle,
                                iot_driver_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out, &handle->health, sizeof(*out));
    return ESP_OK;
}

esp_err_t iot_bh1750_deinit(iot_bh1750_handle_t handle)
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
