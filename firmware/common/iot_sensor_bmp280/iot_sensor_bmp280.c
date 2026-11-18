#include "iot_sensor_bmp280.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "iot_bmp280"

#define BMP280_REG_CALIBRATION 0x88U
#define BMP280_REG_CHIP_ID     0xD0U
#define BMP280_REG_CTRL_MEAS   0xF4U
#define BMP280_REG_CONFIG      0xF5U
#define BMP280_REG_DATA        0xF7U

#define BMP280_CTRL_MEAS_NORMAL 0x27U
#define BMP280_CONFIG_VALUE     0x00U

#define BMP280_ADC_PRESSURE_INVALID    0xFFFFF
#define BMP280_ADC_TEMPERATURE_INVALID 0x80000
#define BMP280_ADC_PRESSURE_MAX        0xFFFFF
#define BMP280_ADC_TEMPERATURE_MAX     0x7FFFF

#define BMP280_TEMPERATURE_MIN_CENTI_C (-4000)
#define BMP280_TEMPERATURE_MAX_CENTI_C 8500
#define BMP280_PRESSURE_MIN_Q24_8      ((int64_t)30000 * 256)
#define BMP280_PRESSURE_MAX_Q24_8      ((int64_t)110000 * 256)

struct iot_bmp280_device {
    iot_i2c_bus_t *bus;
    i2c_master_dev_handle_t dev;
    uint8_t address;
    uint32_t timeout_ms;
    iot_bmp280_calibration_t calibration;
    iot_driver_health_t health;
};

static uint16_t read_u16_le(const uint8_t *raw)
{
    return (uint16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
}

static int16_t read_s16_le(const uint8_t *raw)
{
    return (int16_t)read_u16_le(raw);
}

static iot_sensor_error_t bmp280_classify_bus_error(esp_err_t err)
{
    return err == ESP_ERR_TIMEOUT ? IOT_SENSOR_ERR_TIMEOUT
                                  : IOT_SENSOR_ERR_BUS;
}

static esp_err_t bmp280_map_error(iot_sensor_error_t error)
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

static void bmp280_record_failure(iot_bmp280_handle_t handle,
                                  iot_sensor_error_t error)
{
    iot_sensor_health_on_failure(&handle->health, error,
                                 esp_timer_get_time());
}

static esp_err_t bmp280_read_register(iot_bmp280_handle_t handle,
                                      uint8_t reg, uint8_t *data,
                                      size_t len)
{
    return iot_i2c_bus_write_read(handle->bus, handle->dev, &reg, 1U,
                                  data, len, (int)handle->timeout_ms);
}

static esp_err_t bmp280_read_chip_id(iot_bmp280_handle_t handle)
{
    uint8_t chip_id = 0U;
    esp_err_t err = bmp280_read_register(handle, BMP280_REG_CHIP_ID,
                                         &chip_id, 1U);

    if (err != ESP_OK) {
        return err;
    }
    return iot_bmp280_validate_chip_id(chip_id) == IOT_SENSOR_OK
               ? ESP_OK
               : ESP_ERR_NOT_FOUND;
}

static esp_err_t bmp280_read_calibration(iot_bmp280_handle_t handle)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    esp_err_t err = bmp280_read_register(handle, BMP280_REG_CALIBRATION,
                                         raw, sizeof(raw));

    if (err != ESP_OK) {
        return err;
    }
    if (iot_bmp280_decode_calibration(raw, &handle->calibration) !=
        IOT_SENSOR_OK) {
        ESP_LOGW(TAG,
                 "calibration rejected: %02x %02x %02x %02x %02x %02x "
                 "(t1=%04x p1=%04x)",
                 (unsigned)raw[0], (unsigned)raw[1], (unsigned)raw[2],
                 (unsigned)raw[3], (unsigned)raw[4], (unsigned)raw[5],
                 (unsigned)read_u16_le(&raw[0]),
                 (unsigned)read_u16_le(&raw[6]));
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

static esp_err_t bmp280_configure(iot_bmp280_handle_t handle)
{
    const uint8_t config[] = {
        BMP280_REG_CONFIG, BMP280_CONFIG_VALUE,
    };
    const uint8_t ctrl_meas[] = {
        BMP280_REG_CTRL_MEAS, BMP280_CTRL_MEAS_NORMAL,
    };
    esp_err_t err;

    err = iot_i2c_bus_write(handle->bus, handle->dev, config,
                            sizeof(config), (int)handle->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }
    err = iot_i2c_bus_write(handle->bus, handle->dev, ctrl_meas,
                            sizeof(ctrl_meas), (int)handle->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    vTaskDelay(pdMS_TO_TICKS(IOT_BMP280_CONVERSION_TIME_MS));
    return ESP_OK;
}

esp_err_t iot_bmp280_init(const iot_bmp280_config_t *config,
                          iot_bmp280_handle_t *out)
{
    iot_bmp280_handle_t handle;
    i2c_device_config_t dev_config = {0};
    uint8_t address;
    uint32_t speed_hz;
    uint32_t timeout_ms;
    esp_err_t err;

    if (config == NULL || out == NULL || config->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    address = config->address == 0U ? IOT_BMP280_I2C_ADDR_DEFAULT
                                    : config->address;
    speed_hz = config->scl_speed_hz == 0U ? IOT_BMP280_SCL_SPEED_DEFAULT
                                          : config->scl_speed_hz;
    timeout_ms = config->timeout_ms == 0U ? IOT_BMP280_TIMEOUT_MS_DEFAULT
                                          : config->timeout_ms;
    if (address > 0x7FU ||
        speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        speed_hz > IOT_I2C_BUS_MAX_SCL_HZ ||
        timeout_ms > IOT_BMP280_TIMEOUT_MS_MAX) {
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
        err = bmp280_read_chip_id(handle);
    }
    if (err == ESP_OK) {
        err = bmp280_read_calibration(handle);
    }
    if (err == ESP_OK) {
        err = bmp280_configure(handle);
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

esp_err_t iot_bmp280_probe(iot_bmp280_handle_t handle)
{
    bool chip_id_stage = false;
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_probe(handle->bus, handle->address,
                            (int)handle->timeout_ms);
    if (err == ESP_OK) {
        chip_id_stage = true;
        err = bmp280_read_chip_id(handle);
    }
    if (err != ESP_OK) {
        bmp280_record_failure(handle,
                              chip_id_stage && err == ESP_ERR_NOT_FOUND
                                  ? IOT_SENSOR_ERR_CHIP_ID
                                  : bmp280_classify_bus_error(err));
        return err;
    }

    handle->health.online = true;
    handle->health.last_error = IOT_SENSOR_OK;
    handle->health.consecutive_failures = 0U;
    return ESP_OK;
}

esp_err_t iot_bmp280_read(iot_bmp280_handle_t handle,
                          iot_bmp280_sample_t *out)
{
    uint8_t frame[IOT_BMP280_MEASUREMENT_SIZE];
    iot_bmp280_sample_t sample;
    iot_sensor_error_t decode_error;
    esp_err_t err;

    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = bmp280_read_register(handle, BMP280_REG_DATA, frame,
                               sizeof(frame));
    if (err != ESP_OK) {
        bmp280_record_failure(handle, bmp280_classify_bus_error(err));
        return err;
    }

    decode_error = iot_bmp280_decode_frame(frame, &handle->calibration,
                                           &sample);
    if (decode_error != IOT_SENSOR_OK) {
        ESP_LOGW(TAG,
                 "frame rejected: %02x %02x %02x %02x %02x %02x "
                 "(t1=%u p1=%u err=%d)",
                 (unsigned)frame[0], (unsigned)frame[1], (unsigned)frame[2],
                 (unsigned)frame[3], (unsigned)frame[4], (unsigned)frame[5],
                 (unsigned)handle->calibration.dig_t1,
                 (unsigned)handle->calibration.dig_p1, (int)decode_error);
        bmp280_record_failure(handle, decode_error);
        return bmp280_map_error(decode_error);
    }

    *out = sample;
    iot_sensor_health_on_success(&handle->health, esp_timer_get_time(),
                                 true);
    return ESP_OK;
}

esp_err_t iot_bmp280_recover(iot_bmp280_handle_t handle)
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
        err = bmp280_read_chip_id(handle);
    }
    if (err == ESP_OK) {
        err = bmp280_read_calibration(handle);
    }
    if (err == ESP_OK) {
        err = bmp280_configure(handle);
    }

    if (err != ESP_OK) {
        if (chip_id_stage && err == ESP_ERR_NOT_FOUND) {
            error = IOT_SENSOR_ERR_CHIP_ID;
        } else if (err == ESP_ERR_INVALID_RESPONSE) {
            error = IOT_SENSOR_ERR_PROTOCOL;
        } else {
            error = bmp280_classify_bus_error(err);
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

esp_err_t iot_bmp280_get_health(iot_bmp280_handle_t handle,
                                iot_driver_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out, &handle->health, sizeof(*out));
    return ESP_OK;
}

esp_err_t iot_bmp280_deinit(iot_bmp280_handle_t handle)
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

iot_sensor_error_t iot_bmp280_validate_chip_id(uint8_t chip_id)
{
    return chip_id == IOT_BMP280_CHIP_ID ? IOT_SENSOR_OK
                                         : IOT_SENSOR_ERR_CHIP_ID;
}

iot_sensor_error_t iot_bmp280_decode_calibration(
    const uint8_t raw[IOT_BMP280_CALIBRATION_SIZE],
    iot_bmp280_calibration_t *out)
{
    iot_bmp280_calibration_t calibration;
    bool erased = true;
    size_t i;

    if (raw == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    /* 整块 0xFF 表示 NVM 未写入或总线悬空，不是有效校准数据。 */
    for (i = 0U; i < IOT_BMP280_CALIBRATION_SIZE; ++i) {
        if (raw[i] != 0xFFU) {
            erased = false;
            break;
        }
    }
    if (erased) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    calibration.dig_t1 = read_u16_le(&raw[0]);
    calibration.dig_t2 = read_s16_le(&raw[2]);
    calibration.dig_t3 = read_s16_le(&raw[4]);
    calibration.dig_p1 = read_u16_le(&raw[6]);
    calibration.dig_p2 = read_s16_le(&raw[8]);
    calibration.dig_p3 = read_s16_le(&raw[10]);
    calibration.dig_p4 = read_s16_le(&raw[12]);
    calibration.dig_p5 = read_s16_le(&raw[14]);
    calibration.dig_p6 = read_s16_le(&raw[16]);
    calibration.dig_p7 = read_s16_le(&raw[18]);
    calibration.dig_p8 = read_s16_le(&raw[20]);
    calibration.dig_p9 = read_s16_le(&raw[22]);

    if (calibration.dig_t1 == 0U || calibration.dig_p1 == 0U) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    *out = calibration;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_bmp280_decode_measurement(
    const uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE],
    int32_t *adc_pressure, int32_t *adc_temperature)
{
    int32_t pressure;
    int32_t temperature;

    if (raw == NULL || adc_pressure == NULL || adc_temperature == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    pressure = ((int32_t)raw[0] << 12) | ((int32_t)raw[1] << 4) |
               ((int32_t)raw[2] >> 4);
    temperature = ((int32_t)raw[3] << 12) | ((int32_t)raw[4] << 4) |
                  ((int32_t)raw[5] >> 4);

    if (pressure == BMP280_ADC_PRESSURE_INVALID ||
        temperature == BMP280_ADC_TEMPERATURE_INVALID) {
        return IOT_SENSOR_ERR_NOT_READY;
    }

    *adc_pressure = pressure;
    *adc_temperature = temperature;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_bmp280_compensate(
    const iot_bmp280_calibration_t *calibration,
    int32_t adc_pressure, int32_t adc_temperature,
    iot_bmp280_sample_t *out)
{
    int64_t var1;
    int64_t var2;
    int64_t t_fine;
    int64_t temperature_centi_c;
    int64_t pressure_q24_8;

    if (calibration == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    if (calibration->dig_t1 == 0U || calibration->dig_p1 == 0U) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }
    if (adc_pressure == BMP280_ADC_PRESSURE_INVALID ||
        adc_temperature == BMP280_ADC_TEMPERATURE_INVALID) {
        return IOT_SENSOR_ERR_NOT_READY;
    }
    if (adc_pressure < 0 || adc_pressure > BMP280_ADC_PRESSURE_MAX ||
        adc_temperature < 0 || adc_temperature > BMP280_ADC_TEMPERATURE_MAX) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    /* 温度补偿：数据手册 3.11.3，结果为 0.01 C。 */
    var1 = ((((int64_t)adc_temperature >> 3) -
             ((int64_t)calibration->dig_t1 << 1)) *
            calibration->dig_t2) >> 11;
    var2 = ((int64_t)((adc_temperature >> 4) - calibration->dig_t1) *
            (int64_t)((adc_temperature >> 4) - calibration->dig_t1) >> 12) *
           calibration->dig_t3 >> 14;
    t_fine = var1 + var2;
    temperature_centi_c = (t_fine * 5 + 128) >> 8;

    /* 气压补偿：数据手册 64 位算法，结果为 Q24.8 Pa。 */
    var1 = t_fine - 128000;
    var2 = var1 * var1 * calibration->dig_p6;
    var2 = var2 + ((var1 * calibration->dig_p5) << 17);
    var2 = var2 + ((int64_t)calibration->dig_p4 << 35);
    var1 = ((var1 * var1 * calibration->dig_p3) >> 8) +
           ((var1 * calibration->dig_p2) << 12);
    var1 = ((((int64_t)1 << 47) + var1) * calibration->dig_p1) >> 33;
    if (var1 == 0) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    pressure_q24_8 = 1048576 - adc_pressure;
    pressure_q24_8 = (((pressure_q24_8 << 31) - var2) * 3125) / var1;
    var1 = ((int64_t)calibration->dig_p9 *
            (pressure_q24_8 >> 13) * (pressure_q24_8 >> 13)) >> 25;
    var2 = ((int64_t)calibration->dig_p8 * pressure_q24_8) >> 19;
    pressure_q24_8 = ((pressure_q24_8 + var1 + var2) >> 8) +
                     ((int64_t)calibration->dig_p7 << 4);

    if (temperature_centi_c < BMP280_TEMPERATURE_MIN_CENTI_C ||
        temperature_centi_c > BMP280_TEMPERATURE_MAX_CENTI_C ||
        pressure_q24_8 < BMP280_PRESSURE_MIN_Q24_8 ||
        pressure_q24_8 > BMP280_PRESSURE_MAX_Q24_8) {
        return IOT_SENSOR_ERR_RANGE;
    }

    out->temperature_c = (float)temperature_centi_c / 100.0f;
    out->pressure_pa = (float)pressure_q24_8 / 256.0f;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_bmp280_decode_frame(
    const uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE],
    const iot_bmp280_calibration_t *calibration,
    iot_bmp280_sample_t *out)
{
    int32_t adc_pressure;
    int32_t adc_temperature;
    iot_sensor_error_t error;

    if (raw == NULL || calibration == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    error = iot_bmp280_decode_measurement(raw, &adc_pressure,
                                          &adc_temperature);
    if (error != IOT_SENSOR_OK) {
        return error;
    }
    return iot_bmp280_compensate(calibration, adc_pressure, adc_temperature,
                                 out);
}
