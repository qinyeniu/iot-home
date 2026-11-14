#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 传感器驱动统一错误码。0 表示成功，便于与 esp_err_t 的成功值对齐。 */
typedef enum {
    IOT_SENSOR_OK = 0,
    IOT_SENSOR_ERR_INVALID_ARG,
    IOT_SENSOR_ERR_NOT_INITIALIZED,
    IOT_SENSOR_ERR_BUS,
    IOT_SENSOR_ERR_TIMEOUT,
    IOT_SENSOR_ERR_CRC,
    IOT_SENSOR_ERR_RANGE,
    IOT_SENSOR_ERR_CHIP_ID,
    IOT_SENSOR_ERR_NOT_READY,
    IOT_SENSOR_ERR_PROTOCOL,
    IOT_SENSOR_ERR_UNSUPPORTED,
    IOT_SENSOR_ERR_INTERNAL,
} iot_sensor_error_t;

/* 单次样本元数据：业务数据与有效性/时间戳/序号分离保存。 */
typedef struct {
    bool valid;
    uint32_t sequence;
    uint64_t timestamp_us;
    iot_sensor_error_t error;
} iot_sensor_sample_meta_t;

/* 驱动健康快照。所有字段由驱动在读写/恢复路径中维护。 */
typedef struct {
    bool initialized;
    bool online;
    iot_sensor_error_t last_error;
    uint32_t consecutive_failures;
    uint32_t read_ok;
    uint32_t read_fail;
    uint32_t invalid_samples;
    uint32_t recover_attempts;
    uint32_t recover_ok;
    uint32_t bus_errors;
    uint32_t timeout_errors;
    uint32_t crc_errors;
    uint32_t protocol_errors;
    uint64_t last_ok_us;
    uint64_t last_error_us;
    uint64_t last_sample_us;
} iot_driver_health_t;

void iot_sensor_health_reset(iot_driver_health_t *health);
void iot_sensor_health_mark_initialized(iot_driver_health_t *health);
void iot_sensor_health_mark_deinitialized(iot_driver_health_t *health);
void iot_sensor_health_on_success(iot_driver_health_t *health, uint64_t now_us,
                                  bool sample_valid);
void iot_sensor_health_on_failure(iot_driver_health_t *health,
                                  iot_sensor_error_t error, uint64_t now_us);
void iot_sensor_health_on_recover_attempt(iot_driver_health_t *health);
void iot_sensor_health_on_recover_result(iot_driver_health_t *health,
                                         bool success, uint64_t now_us);

void iot_sensor_sample_meta_init(iot_sensor_sample_meta_t *meta,
                                 uint32_t sequence, uint64_t timestamp_us);
void iot_sensor_sample_meta_set_valid(iot_sensor_sample_meta_t *meta);
void iot_sensor_sample_meta_set_error(iot_sensor_sample_meta_t *meta,
                                      iot_sensor_error_t error);

const char *iot_sensor_error_to_string(iot_sensor_error_t error);

#ifdef __cplusplus
}
#endif
