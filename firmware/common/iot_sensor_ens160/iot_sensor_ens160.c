#include "iot_sensor_ens160.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define ENS160_REG_PART_ID       0x00U
#define ENS160_REG_OP_MODE       0x10U
#define ENS160_REG_TEMP_IN       0x13U
#define ENS160_REG_DEV_STATUS    0x20U
#define ENS160_REG_DATA_AQI      0x21U

#define ENS160_OP_MODE_STANDARD  0x02U
#define ENS160_OP_MODE_DELAY_MS  20U

#define ENS160_STATUS_VALIDITY_SHIFT 2U
#define ENS160_STATUS_VALIDITY_WARMUP 1U
#define ENS160_STATUS_VALIDITY_STARTUP 2U
#define ENS160_STATUS_VALIDITY_INVALID 3U

#define ENS160_AQI_MAX 5U

struct iot_ens160_device {
    iot_i2c_bus_t *bus;
    i2c_master_dev_handle_t dev;
    uint8_t address;
    uint32_t timeout_ms;
    iot_driver_health_t health;
};

static iot_sensor_error_t ens160_classify_bus_error(esp_err_t err)
{
    return err == ESP_ERR_TIMEOUT ? IOT_SENSOR_ERR_TIMEOUT
                                  : IOT_SENSOR_ERR_BUS;
}

static esp_err_t ens160_map_error(iot_sensor_error_t error)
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

static void ens160_record_failure(iot_ens160_handle_t handle,
                                  iot_sensor_error_t error)
{
    iot_sensor_health_on_failure(&handle->health, error,
                                 esp_timer_get_time());
}

static esp_err_t ens160_read_register(iot_ens160_handle_t handle,
                                      uint8_t reg, uint8_t *data,
                                      size_t len)
{
    return iot_i2c_bus_write_read(handle->bus, handle->dev, &reg, 1U,
                                  data, len, (int)handle->timeout_ms);
}

static esp_err_t ens160_write_register(iot_ens160_handle_t handle,
                                       uint8_t reg, uint8_t value)
{
    const uint8_t data[] = {reg, value};

    return iot_i2c_bus_write(handle->bus, handle->dev, data,
                             sizeof(data), (int)handle->timeout_ms);
}

static esp_err_t ens160_read_part_id(iot_ens160_handle_t handle)
{
    uint8_t raw[2] = {0};
    uint16_t part_id;
    esp_err_t err = ens160_read_register(handle, ENS160_REG_PART_ID,
                                         raw, sizeof(raw));

    if (err != ESP_OK) {
        return err;
    }
    part_id = (uint16_t)(raw[0] | ((uint16_t)raw[1] << 8));
    return iot_ens160_validate_part_id(part_id) == IOT_SENSOR_OK
               ? ESP_OK
               : ESP_ERR_NOT_FOUND;
}

static esp_err_t ens160_configure(iot_ens160_handle_t handle)
{
    uint8_t mode = 0U;
    esp_err_t err = ens160_write_register(handle, ENS160_REG_OP_MODE,
                                          ENS160_OP_MODE_STANDARD);

    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(ENS160_OP_MODE_DELAY_MS));
    err = ens160_read_register(handle, ENS160_REG_OP_MODE, &mode, 1U);
    if (err != ESP_OK) {
        return err;
    }
    return mode == ENS160_OP_MODE_STANDARD ? ESP_OK
                                           : ESP_ERR_INVALID_RESPONSE;
}

iot_sensor_error_t iot_ens160_validate_part_id(uint16_t part_id)
{
    return part_id == IOT_ENS160_PART_ID ? IOT_SENSOR_OK
                                         : IOT_SENSOR_ERR_CHIP_ID;
}

iot_sensor_error_t iot_ens160_decode_status(uint8_t status, bool *valid,
                                            bool *data_error)
{
    uint8_t validity;

    if (valid == NULL || data_error == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    *valid = false;
    *data_error = false;

    if ((status & IOT_ENS160_STATUS_STATER) != 0U) {
        *data_error = true;
        return IOT_SENSOR_ERR_PROTOCOL;
    }
    if ((status & IOT_ENS160_STATUS_STATAS) == 0U) {
        return IOT_SENSOR_ERR_NOT_READY;
    }

    validity = (uint8_t)((status & IOT_ENS160_STATUS_VALIDITY_MASK) >>
                         ENS160_STATUS_VALIDITY_SHIFT);
    if (validity == ENS160_STATUS_VALIDITY_INVALID) {
        *data_error = true;
        return IOT_SENSOR_ERR_PROTOCOL;
    }
    if (validity == ENS160_STATUS_VALIDITY_WARMUP ||
        validity == ENS160_STATUS_VALIDITY_STARTUP) {
        return IOT_SENSOR_ERR_NOT_READY;
    }
    if ((status & IOT_ENS160_STATUS_NEWDAT) == 0U) {
        return IOT_SENSOR_ERR_NOT_READY;
    }

    *valid = true;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_ens160_decode_measurement(
    const uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE], uint8_t status,
    iot_ens160_sample_t *out)
{
    iot_ens160_sample_t sample;
    bool valid;
    bool data_error;
    iot_sensor_error_t error;
    uint8_t aqi;

    if (raw == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    error = iot_ens160_decode_status(status, &valid, &data_error);
    if (error != IOT_SENSOR_OK) {
        return error;
    }

    aqi = (uint8_t)(raw[0] & 0x07U);
    if (aqi > ENS160_AQI_MAX) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    sample.aqi = aqi;
    sample.tvoc_ppb = (uint16_t)(raw[1] | ((uint16_t)raw[2] << 8));
    sample.eco2_ppm = (uint16_t)(raw[3] | ((uint16_t)raw[4] << 8));
    sample.valid = valid;
    sample.data_error = data_error;
    *out = sample;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_ens160_encode_temp_humidity(float temp_c,
                                                   float humidity_pct,
                                                   uint8_t out[4])
{
    float temp_code_f;
    float hum_code_f;
    uint16_t temp_code;
    uint16_t hum_code;

    if (out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    if (temp_c < IOT_ENS160_TEMPERATURE_MIN_C ||
        temp_c > IOT_ENS160_TEMPERATURE_MAX_C ||
        humidity_pct < IOT_ENS160_HUMIDITY_MIN_PCT ||
        humidity_pct > IOT_ENS160_HUMIDITY_MAX_PCT) {
        return IOT_SENSOR_ERR_RANGE;
    }

    temp_code_f = (temp_c + 273.15f) * 64.0f;
    hum_code_f = humidity_pct * 512.0f;
    temp_code = (uint16_t)(temp_code_f + 0.5f);
    hum_code = (uint16_t)(hum_code_f + 0.5f);

    out[0] = (uint8_t)(temp_code & 0xFFU);
    out[1] = (uint8_t)(temp_code >> 8);
    out[2] = (uint8_t)(hum_code & 0xFFU);
    out[3] = (uint8_t)(hum_code >> 8);
    return IOT_SENSOR_OK;
}

esp_err_t iot_ens160_init(const iot_ens160_config_t *config,
                          iot_ens160_handle_t *out)
{
    iot_ens160_handle_t handle;
    i2c_device_config_t dev_config = {0};
    uint8_t address;
    uint32_t speed_hz;
    uint32_t timeout_ms;
    esp_err_t err;

    if (config == NULL || out == NULL || config->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    address = config->address == 0U ? IOT_ENS160_I2C_ADDR_DEFAULT
                                    : config->address;
    speed_hz = config->scl_speed_hz == 0U ? IOT_ENS160_SCL_SPEED_DEFAULT
                                          : config->scl_speed_hz;
    timeout_ms = config->timeout_ms == 0U ? IOT_ENS160_TIMEOUT_MS_DEFAULT
                                          : config->timeout_ms;
    if (address > 0x7FU ||
        speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        speed_hz > IOT_I2C_BUS_MAX_SCL_HZ ||
        timeout_ms > IOT_ENS160_TIMEOUT_MS_MAX) {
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
    if (err == ESP_OK) {
        err = ens160_read_part_id(handle);
    }
    if (err == ESP_OK) {
        err = ens160_configure(handle);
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

esp_err_t iot_ens160_probe(iot_ens160_handle_t handle)
{
    bool part_id_stage = false;
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_probe(handle->bus, handle->address,
                            (int)handle->timeout_ms);
    if (err == ESP_OK) {
        part_id_stage = true;
        err = ens160_read_part_id(handle);
    }
    if (err != ESP_OK) {
        ens160_record_failure(handle,
                              part_id_stage && err == ESP_ERR_NOT_FOUND
                                  ? IOT_SENSOR_ERR_CHIP_ID
                                  : ens160_classify_bus_error(err));
        return err;
    }

    handle->health.online = true;
    handle->health.last_error = IOT_SENSOR_OK;
    handle->health.consecutive_failures = 0U;
    return ESP_OK;
}

esp_err_t iot_ens160_read(iot_ens160_handle_t handle,
                          iot_ens160_sample_t *out)
{
    uint8_t status;
    uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE];
    iot_ens160_sample_t sample;
    iot_sensor_error_t decode_error;
    esp_err_t err;

    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = ens160_read_register(handle, ENS160_REG_DEV_STATUS, &status, 1U);
    if (err != ESP_OK) {
        ens160_record_failure(handle, ens160_classify_bus_error(err));
        return err;
    }
    err = ens160_read_register(handle, ENS160_REG_DATA_AQI, raw,
                               sizeof(raw));
    if (err != ESP_OK) {
        ens160_record_failure(handle, ens160_classify_bus_error(err));
        return err;
    }

    decode_error = iot_ens160_decode_measurement(raw, status, &sample);
    if (decode_error != IOT_SENSOR_OK) {
        ens160_record_failure(handle, decode_error);
        return ens160_map_error(decode_error);
    }

    *out = sample;
    iot_sensor_health_on_success(&handle->health, esp_timer_get_time(),
                                 true);
    return ESP_OK;
}

esp_err_t iot_ens160_set_temp_humidity(iot_ens160_handle_t handle,
                                       float temp_c, float humidity_pct)
{
    uint8_t payload[5] = {ENS160_REG_TEMP_IN};
    iot_sensor_error_t encode_error;
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    encode_error = iot_ens160_encode_temp_humidity(temp_c, humidity_pct,
                                                   &payload[1]);
    if (encode_error != IOT_SENSOR_OK) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_write(handle->bus, handle->dev, payload,
                            sizeof(payload), (int)handle->timeout_ms);
    if (err != ESP_OK) {
        ens160_record_failure(handle, ens160_classify_bus_error(err));
    }
    return err;
}

esp_err_t iot_ens160_recover(iot_ens160_handle_t handle)
{
    iot_sensor_error_t error = IOT_SENSOR_OK;
    bool part_id_stage = false;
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
        part_id_stage = true;
        err = ens160_read_part_id(handle);
    }
    if (err == ESP_OK) {
        err = ens160_configure(handle);
    }

    if (err != ESP_OK) {
        if (part_id_stage && err == ESP_ERR_NOT_FOUND) {
            error = IOT_SENSOR_ERR_CHIP_ID;
        } else if (err == ESP_ERR_INVALID_RESPONSE) {
            error = IOT_SENSOR_ERR_PROTOCOL;
        } else {
            error = ens160_classify_bus_error(err);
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

esp_err_t iot_ens160_get_health(iot_ens160_handle_t handle,
                                iot_driver_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out, &handle->health, sizeof(*out));
    return ESP_OK;
}

esp_err_t iot_ens160_deinit(iot_ens160_handle_t handle)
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
