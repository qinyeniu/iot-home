#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 执行器驱动统一错误码。0 表示成功，与 esp_err_t 的成功值一致。 */
typedef enum {
    IOT_ACTUATOR_OK = 0,
    IOT_ACTUATOR_ERR_INVALID_ARG,
    IOT_ACTUATOR_ERR_NOT_INITIALIZED,
    IOT_ACTUATOR_ERR_GPIO,
    IOT_ACTUATOR_ERR_TIMEOUT,
    IOT_ACTUATOR_ERR_RANGE,
    IOT_ACTUATOR_ERR_UNSUPPORTED,
    IOT_ACTUATOR_ERR_INTERNAL,
} iot_actuator_error_t;

/* 驱动健康快照：只记录可观测事实，不把命令接受当成物理确认。 */
typedef struct {
    bool initialized;
    bool online;
    iot_actuator_error_t last_error;
    uint32_t consecutive_failures;
    uint32_t command_count;
    uint32_t accepted_count;
    uint32_t rejected_count;
    uint32_t gpio_errors;
    uint32_t timeout_errors;
    uint32_t range_errors;
    uint64_t last_accepted_us;
    uint64_t last_error_us;
} iot_actuator_health_t;

/*
 * 命令状态三元组：
 * - commanded：调用方最后一次请求的目标状态；
 * - accepted：驱动已成功写入 HAL/外设；
 * - confirmed：物理动作已确认。
 * 继电器、蜂鸣器、风扇、舵机和 WS2812 均无物理反馈，
 * 因此 confirmed 固定为 false，confirmation_supported 固定为 false。
 */
typedef struct {
    bool commanded;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t sequence;
    uint64_t last_command_us;
} iot_actuator_command_state_t;

void iot_actuator_health_reset(iot_actuator_health_t *health);
void iot_actuator_health_mark_initialized(iot_actuator_health_t *health);
void iot_actuator_health_mark_deinitialized(iot_actuator_health_t *health);
void iot_actuator_health_on_command(iot_actuator_health_t *health);
void iot_actuator_health_on_accept(iot_actuator_health_t *health,
                                   uint64_t now_us);
void iot_actuator_health_on_error(iot_actuator_health_t *health,
                                  iot_actuator_error_t error,
                                  uint64_t now_us);

void iot_actuator_command_state_reset(iot_actuator_command_state_t *state);
void iot_actuator_command_state_set(iot_actuator_command_state_t *state,
                                    bool commanded, bool accepted,
                                    uint64_t now_us);

const char *iot_actuator_error_to_string(iot_actuator_error_t error);

#ifdef __cplusplus
}
#endif
