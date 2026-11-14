#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iot_i2c_bus.h"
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

#define IOT_BMP280_SCL_SPEED_DEFAULT    100000U
#define IOT_BMP280_TIMEOUT_MS_DEFAULT   100U
#define IOT_BMP280_TIMEOUT_MS_MAX       1000U
#define IOT_BMP280_CONVERSION_TIME_MS   10U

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

typedef struct {
    iot_i2c_bus_t *bus;
    uint8_t address;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} iot_bmp280_config_t;

typedef struct iot_bmp280_device *iot_bmp280_handle_t;

/*
 * 初始化 BMP280：注册设备、探测地址、校验芯片 ID、读取校准并写入
 * 正常模式配置。任一阶段失败都会回滚设备注册，不返回部分可用句柄。
 * 芯片 ID 不匹配返回 ESP_ERR_NOT_FOUND，校准损坏返回
 * ESP_ERR_INVALID_RESPONSE。
 */
esp_err_t iot_bmp280_init(const iot_bmp280_config_t *config,
                          iot_bmp280_handle_t *out);

/* 探测地址并校验芯片 ID；NACK 返回 ESP_ERR_NOT_FOUND。 */
esp_err_t iot_bmp280_probe(iot_bmp280_handle_t handle);

/*
 * 读取 6 字节测量帧并补偿。失败时不修改 out；错误映射：
 * NOT_READY -> ESP_ERR_INVALID_STATE，RANGE/PROTOCOL ->
 * ESP_ERR_INVALID_RESPONSE，总线错误原样返回。
 */
esp_err_t iot_bmp280_read(iot_bmp280_handle_t handle,
                          iot_bmp280_sample_t *out);

/* 复位总线、重新校验 ID/校准并重写配置。 */
esp_err_t iot_bmp280_recover(iot_bmp280_handle_t handle);

esp_err_t iot_bmp280_get_health(iot_bmp280_handle_t handle,
                                iot_driver_health_t *out);

/* 从总线移除设备并释放句柄；移除失败时保留句柄供重试。 */
esp_err_t iot_bmp280_deinit(iot_bmp280_handle_t handle);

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
