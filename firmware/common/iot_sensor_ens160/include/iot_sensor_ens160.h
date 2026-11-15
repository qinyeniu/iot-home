#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "iot_i2c_bus.h"
#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_ENS160_I2C_ADDR_DEFAULT 0x53U
#define IOT_ENS160_PART_ID          0x0160U

#define IOT_ENS160_MEASUREMENT_SIZE 5U
#define IOT_ENS160_STATUS_NEWDAT    0x01U
#define IOT_ENS160_STATUS_VALIDITY_MASK 0x0CU
#define IOT_ENS160_STATUS_STATER    0x40U
#define IOT_ENS160_STATUS_STATAS    0x80U

#define IOT_ENS160_TEMPERATURE_MIN_C (-40.0f)
#define IOT_ENS160_TEMPERATURE_MAX_C 85.0f
#define IOT_ENS160_HUMIDITY_MIN_PCT  0.0f
#define IOT_ENS160_HUMIDITY_MAX_PCT  100.0f

#define IOT_ENS160_SCL_SPEED_DEFAULT  100000U
#define IOT_ENS160_TIMEOUT_MS_DEFAULT 100U
#define IOT_ENS160_TIMEOUT_MS_MAX     1000U

typedef struct {
    uint16_t eco2_ppm;
    uint16_t tvoc_ppb;
    uint8_t aqi;
    bool valid;
    bool data_error;
} iot_ens160_sample_t;

typedef struct {
    iot_i2c_bus_t *bus;
    uint8_t address;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} iot_ens160_config_t;

typedef struct iot_ens160_device *iot_ens160_handle_t;

/* 只有 0x0160 被接受；其他 ID 返回 IOT_SENSOR_ERR_CHIP_ID。 */
iot_sensor_error_t iot_ens160_validate_part_id(uint16_t part_id);

/*
 * 解析 DEV_STATUS：
 * - STATAS=0、warm-up、initial start-up、NEWDAT=0 返回 NOT_READY；
 * - STATER=1 或 validity=invalid 返回 PROTOCOL，并置 data_error；
 * - 其余返回 OK 且 valid=true。
 */
iot_sensor_error_t iot_ens160_decode_status(uint8_t status, bool *valid,
                                            bool *data_error);

/*
 * 解析 0x21 起的 5 字节数据：AQI、TVOC（小端）、eCO2（小端）。
 * 状态未 valid 或 AQI 保留值返回错误；失败时不修改 out。
 */
iot_sensor_error_t iot_ens160_decode_measurement(
    const uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE], uint8_t status,
    iot_ens160_sample_t *out);

/*
 * 编码温湿度补偿：TEMP_IN=(C+273.15)*64，RH_IN=RH%*512，小端输出
 * {temp_l, temp_h, rh_l, rh_h}。超量程返回 RANGE。
 */
iot_sensor_error_t iot_ens160_encode_temp_humidity(float temp_c,
                                                   float humidity_pct,
                                                   uint8_t out[4]);

esp_err_t iot_ens160_init(const iot_ens160_config_t *config,
                          iot_ens160_handle_t *out);
esp_err_t iot_ens160_probe(iot_ens160_handle_t handle);
esp_err_t iot_ens160_read(iot_ens160_handle_t handle,
                          iot_ens160_sample_t *out);
esp_err_t iot_ens160_set_temp_humidity(iot_ens160_handle_t handle,
                                       float temp_c, float humidity_pct);
esp_err_t iot_ens160_recover(iot_ens160_handle_t handle);
esp_err_t iot_ens160_get_health(iot_ens160_handle_t handle,
                                iot_driver_health_t *out);
esp_err_t iot_ens160_deinit(iot_ens160_handle_t handle);

#ifdef __cplusplus
}
#endif
