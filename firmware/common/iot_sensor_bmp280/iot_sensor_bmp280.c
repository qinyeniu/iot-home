#include "iot_sensor_bmp280.h"

#define BMP280_ADC_PRESSURE_INVALID    0xFFFFF
#define BMP280_ADC_TEMPERATURE_INVALID 0x80000
#define BMP280_ADC_PRESSURE_MAX        0xFFFFF
#define BMP280_ADC_TEMPERATURE_MAX     0x7FFFF

#define BMP280_TEMPERATURE_MIN_CENTI_C (-4000)
#define BMP280_TEMPERATURE_MAX_CENTI_C 8500
#define BMP280_PRESSURE_MIN_Q24_8      ((int64_t)30000 * 256)
#define BMP280_PRESSURE_MAX_Q24_8      ((int64_t)110000 * 256)

static uint16_t read_u16_le(const uint8_t *raw)
{
    return (uint16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
}

static int16_t read_s16_le(const uint8_t *raw)
{
    return (int16_t)read_u16_le(raw);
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

    if (raw == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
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
