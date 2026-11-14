#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_BMP280_I2C_ADDR_DEFAULT 0x76U
#define IOT_BMP280_I2C_ADDR_ALT     0x77U

#define IOT_BMP280_CHIP_ID          0x58U
#define IOT_BMP280_CALIBRATION_SIZE 24U
#define IOT_BMP280_MEASUREMENT_SIZE 6U

#define IOT_BMP280_TEMPERATURE_MIN_C (-40.0f)
#define IOT_BMP280_TEMPERATURE_MAX_C 85.0f
#define IOT_BMP280_PRESSURE_MIN_PA   30000.0f
#define IOT_BMP280_PRESSURE_MAX_PA   110000.0f

/*
 * 校准系数按数据手册 0x88..0x9F 的原生类型保存。
 * dig_t1/dig_p1 为无符号，其余为有符号。
 */
typedef struct {
    uint16_t dig_t1;
    int16_t dig_t2;
    int16_t dig_t3;
    uint16_t dig_p1;
    int16_t dig_p2;
    int16_t dig_p3;
    int16_t dig_p4;
    int16_t dig_p5;
    int16_t dig_p6;
    int16_t dig_p7;
    int16_t dig_p8;
    int16_t dig_p9;
} iot_bmp280_calibration_t;

typedef struct {
    float temperature_c;
    float pressure_pa;
} iot_bmp280_sample_t;

/* 只有 0x58 被接受；其他 ID 返回 IOT_SENSOR_ERR_CHIP_ID。 */
iot_sensor_error_t iot_bmp280_validate_chip_id(uint8_t chip_id);

/*
 * 解析 24 字节小端校准块。
 * dig_t1 或 dig_p1 为 0 表示校准数据无效，返回
 * IOT_SENSOR_ERR_PROTOCOL；失败时不修改 out。
 */
iot_sensor_error_t iot_bmp280_decode_calibration(
    const uint8_t raw[IOT_BMP280_CALIBRATION_SIZE],
    iot_bmp280_calibration_t *out);

/*
 * 解析 6 字节测量块：气压 20 位在前，温度 20 位在后。
 * 数据手册保留值（气压 0xFFFFF、温度 0x80000）返回
 * IOT_SENSOR_ERR_NOT_READY；失败时不修改输出。
 */
iot_sensor_error_t iot_bmp280_decode_measurement(
    const uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE],
    int32_t *adc_pressure, int32_t *adc_temperature);

/*
 * 按数据手册的 64 位整数算法补偿，输出摄氏度与帕斯卡。
 * 温度超出 -40..85 C、气压超出 30000..110000 Pa 时返回
 * IOT_SENSOR_ERR_RANGE；失败时不修改 out。
 */
iot_sensor_error_t iot_bmp280_compensate(
    const iot_bmp280_calibration_t *calibration,
    int32_t adc_pressure, int32_t adc_temperature,
    iot_bmp280_sample_t *out);

/* 解析测量块并补偿；任一阶段失败都不修改 out。 */
iot_sensor_error_t iot_bmp280_decode_frame(
    const uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE],
    const iot_bmp280_calibration_t *calibration,
    iot_bmp280_sample_t *out);

#ifdef __cplusplus
}
#endif
