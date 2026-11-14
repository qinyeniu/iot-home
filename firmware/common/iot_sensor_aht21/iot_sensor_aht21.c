#include "iot_sensor_aht21.h"

#include <stdlib.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define AHT21_CRC_INIT   0xFFU
#define AHT21_CRC_POLY   0x31U
#define AHT21_RAW_SCALE  1048576.0f

#define AHT21_CMD_INIT        0xBEU
#define AHT21_CMD_INIT_PARAM1 0x08U
#define AHT21_CMD_INIT_PARAM2 0x00U
#define AHT21_CMD_MEAS        0xACU
#define AHT21_CMD_MEAS_PARAM1 0x33U
#define AHT21_CMD_MEAS_PARAM2 0x00U

#define AHT21_POWERUP_DELAY_MS   40U
#define AHT21_INIT_DELAY_MS      10U
#define AHT21_MEAS_DELAY_MS      80U
#define AHT21_BUSY_RETRY_COUNT   10U
#define AHT21_BUSY_RETRY_DELAY_MS 50U

struct iot_aht21_device {
    iot_i2c_bus_t *bus;
    i2c_master_dev_handle_t dev;
    uint8_t address;
    uint32_t timeout_ms;
    iot_driver_health_t health;
};

static esp_err_t aht21_send_init_command(iot_aht21_handle_t handle)
{
    static const uint8_t command[3] = {
        AHT21_CMD_INIT, AHT21_CMD_INIT_PARAM1, AHT21_CMD_INIT_PARAM2,
    };

    return iot_i2c_bus_write(handle->bus, handle->dev, command,
                             sizeof(command), (int)handle->timeout_ms);
}

static iot_sensor_error_t aht21_classify_bus_error(esp_err_t err)
{
    return err == ESP_ERR_TIMEOUT ? IOT_SENSOR_ERR_TIMEOUT
                                  : IOT_SENSOR_ERR_BUS;
}

static void aht21_record_failure(iot_aht21_handle_t handle,
                                 iot_sensor_error_t error)
{
    iot_sensor_health_on_failure(&handle->health, error, esp_timer_get_time());
}

static esp_err_t aht21_map_error(iot_sensor_error_t error)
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
    case IOT_SENSOR_ERR_CRC:
        return ESP_ERR_INVALID_CRC;
    case IOT_SENSOR_ERR_RANGE:
    case IOT_SENSOR_ERR_CHIP_ID:
    case IOT_SENSOR_ERR_PROTOCOL:
        return ESP_ERR_INVALID_RESPONSE;
    default:
        return ESP_FAIL;
    }
}

uint8_t iot_aht21_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = AHT21_CRC_INIT;
    size_t i;

    if (data == NULL) {
        return len == 0U ? AHT21_CRC_INIT : 0U;
    }

    for (i = 0U; i < len; ++i) {
        uint8_t bit;

        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit) {
            if ((crc & 0x80U) != 0U) {
                crc = (uint8_t)((crc << 1) ^ AHT21_CRC_POLY);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }
    return crc;
}

bool iot_aht21_frame_crc_valid(
    const uint8_t frame[IOT_AHT21_FRAME_SIZE])
{
    if (frame == NULL) {
        return false;
    }
    return iot_aht21_crc8(frame, IOT_AHT21_FRAME_SIZE - 1U) ==
           frame[IOT_AHT21_FRAME_SIZE - 1U];
}

iot_sensor_error_t iot_aht21_decode_frame(
    const uint8_t frame[IOT_AHT21_FRAME_SIZE], iot_aht21_sample_t *out)
{
    uint32_t humidity_raw;
    uint32_t temperature_raw;
    float temperature_c;
    float humidity_pct;

    if (frame == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    if ((frame[0] & IOT_AHT21_STATUS_BUSY) != 0U) {
        return IOT_SENSOR_ERR_NOT_READY;
    }
    if ((frame[0] & IOT_AHT21_STATUS_CALIBRATED) == 0U) {
        return IOT_SENSOR_ERR_NOT_READY;
    }
    if (!iot_aht21_frame_crc_valid(frame)) {
        return IOT_SENSOR_ERR_CRC;
    }

    humidity_raw = ((uint32_t)frame[1] << 12) |
                   ((uint32_t)frame[2] << 4) |
                   ((uint32_t)frame[3] >> 4);
    temperature_raw = ((uint32_t)(frame[3] & 0x0FU) << 16) |
                      ((uint32_t)frame[4] << 8) |
                      (uint32_t)frame[5];

    temperature_c = (float)temperature_raw / AHT21_RAW_SCALE * 200.0f - 50.0f;
    humidity_pct = (float)humidity_raw / AHT21_RAW_SCALE * 100.0f;

    if (temperature_c < IOT_AHT21_TEMP_MIN_C ||
        temperature_c > IOT_AHT21_TEMP_MAX_C ||
        humidity_pct < IOT_AHT21_HUM_MIN_PCT ||
        humidity_pct > IOT_AHT21_HUM_MAX_PCT) {
        return IOT_SENSOR_ERR_RANGE;
    }

    out->temperature_c = temperature_c;
    out->humidity_pct = humidity_pct;
    return IOT_SENSOR_OK;
}

esp_err_t iot_aht21_init(const iot_aht21_config_t *config,
                         iot_aht21_handle_t *out)
{
    iot_aht21_handle_t handle;
    i2c_device_config_t dev_config = {0};
    uint8_t address;
    uint32_t speed_hz;
    uint32_t timeout_ms;
    esp_err_t err;

    if (config == NULL || out == NULL || config->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    address = config->address == 0U ? IOT_AHT21_I2C_ADDR_DEFAULT
                                    : config->address;
    speed_hz = config->scl_speed_hz == 0U ? IOT_AHT21_SCL_SPEED_DEFAULT
                                          : config->scl_speed_hz;
    timeout_ms = config->timeout_ms == 0U ? IOT_AHT21_TIMEOUT_MS_DEFAULT
                                          : config->timeout_ms;
    if (address > 0x7FU ||
        speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        speed_hz > IOT_I2C_BUS_MAX_SCL_HZ ||
        timeout_ms > IOT_AHT21_TIMEOUT_MS_MAX) {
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

    vTaskDelay(pdMS_TO_TICKS(AHT21_POWERUP_DELAY_MS));
    err = aht21_send_init_command(handle);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(AHT21_INIT_DELAY_MS));
        err = iot_i2c_bus_probe(handle->bus, handle->address,
                                (int)handle->timeout_ms);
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

esp_err_t iot_aht21_probe(iot_aht21_handle_t handle)
{
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    err = iot_i2c_bus_probe(handle->bus, handle->address,
                            (int)handle->timeout_ms);
    if (err != ESP_OK) {
        aht21_record_failure(handle, aht21_classify_bus_error(err));
        return err;
    }

    handle->health.online = true;
    handle->health.last_error = IOT_SENSOR_OK;
    handle->health.consecutive_failures = 0U;
    return ESP_OK;
}

esp_err_t iot_aht21_read(iot_aht21_handle_t handle, iot_aht21_sample_t *out)
{
    static const uint8_t trigger[3] = {
        AHT21_CMD_MEAS, AHT21_CMD_MEAS_PARAM1, AHT21_CMD_MEAS_PARAM2,
    };
    uint8_t frame[IOT_AHT21_FRAME_SIZE];
    uint32_t attempt;
    esp_err_t err;

    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_write(handle->bus, handle->dev, trigger,
                            sizeof(trigger), (int)handle->timeout_ms);
    if (err != ESP_OK) {
        aht21_record_failure(handle, aht21_classify_bus_error(err));
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(AHT21_MEAS_DELAY_MS));

    for (attempt = 0U; attempt < AHT21_BUSY_RETRY_COUNT; ++attempt) {
        iot_sensor_error_t decode_error;
        iot_aht21_sample_t sample;

        err = iot_i2c_bus_read(handle->bus, handle->dev, frame,
                               sizeof(frame), (int)handle->timeout_ms);
        if (err != ESP_OK) {
            aht21_record_failure(handle, aht21_classify_bus_error(err));
            return err;
        }

        if ((frame[0] & IOT_AHT21_STATUS_BUSY) != 0U) {
            if (attempt + 1U < AHT21_BUSY_RETRY_COUNT) {
                vTaskDelay(pdMS_TO_TICKS(AHT21_BUSY_RETRY_DELAY_MS));
            }
            continue;
        }

        decode_error = iot_aht21_decode_frame(frame, &sample);
        if (decode_error != IOT_SENSOR_OK) {
            aht21_record_failure(handle, decode_error);
            return aht21_map_error(decode_error);
        }

        *out = sample;
        iot_sensor_health_on_success(&handle->health, esp_timer_get_time(),
                                     true);
        return ESP_OK;
    }

    aht21_record_failure(handle, IOT_SENSOR_ERR_TIMEOUT);
    return ESP_ERR_TIMEOUT;
}

esp_err_t iot_aht21_recover(iot_aht21_handle_t handle)
{
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    iot_sensor_health_on_recover_attempt(&handle->health);
    err = iot_i2c_bus_reset(handle->bus);
    if (err == ESP_OK) {
        err = aht21_send_init_command(handle);
    }
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(AHT21_INIT_DELAY_MS));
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
        iot_sensor_error_t error = aht21_classify_bus_error(err);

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

esp_err_t iot_aht21_get_health(iot_aht21_handle_t handle,
                               iot_driver_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out, &handle->health, sizeof(*out));
    return ESP_OK;
}

esp_err_t iot_aht21_deinit(iot_aht21_handle_t handle)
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
