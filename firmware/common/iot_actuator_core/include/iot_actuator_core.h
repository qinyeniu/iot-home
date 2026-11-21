#pragma once

#include <stdbool.h>
#include <stddef.h>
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

/*
 * 节点 B 执行器快照 v1。available=false 表示读取状态失败，其余字段保持 0。
 * fan 的 cmd/act 取值与 iot_fan_mode_t 一致：0=stop、1=forward、2=reverse。
 */
typedef struct {
    bool available;
    bool commanded_on;
    bool accepted_on;
    bool confirmed_on;
    bool confirmation_supported;
    uint32_t switch_count;
    uint32_t sequence;
} iot_actuator_snapshot_relay_t;

typedef struct {
    bool available;
    bool commanded_on;
    bool accepted_on;
    bool confirmed_on;
    bool confirmation_supported;
    uint32_t remaining_ms;
    uint32_t auto_off_count;
    uint32_t sequence;
} iot_actuator_snapshot_buzzer_t;

typedef struct {
    bool available;
    uint8_t commanded_mode;
    uint8_t active_mode;
    bool pending;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t transition_count;
    uint32_t sequence;
} iot_actuator_snapshot_fan_t;

typedef struct {
    bool available;
    uint16_t commanded_pulse_us;
    uint16_t applied_pulse_us;
    uint16_t safe_pulse_us;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t move_count;
    uint32_t sequence;
} iot_actuator_snapshot_servo_t;

typedef struct {
    bool available;
    uint32_t commanded_rgb;
    uint32_t applied_rgb;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t frame_count;
    uint32_t sequence;
} iot_actuator_snapshot_ws2812_t;

typedef struct {
    uint32_t sequence;
    uint64_t timestamp_us;
    iot_actuator_snapshot_relay_t relay;
    iot_actuator_snapshot_buzzer_t buzzer;
    iot_actuator_snapshot_fan_t fan;
    iot_actuator_snapshot_servo_t servo;
    iot_actuator_snapshot_ws2812_t ws2812;
} iot_actuator_snapshot_t;

/*
 * 输出单行 JSON 快照 {"v":1,...}。缓冲区不足时写空字符串并返回 false，
 * 不产生截断 JSON；snapshot 或 out 为 NULL 时返回 false。
 */
bool iot_actuator_snapshot_format_json(const iot_actuator_snapshot_t *snapshot,
                                       char *out, size_t out_size);

const char *iot_actuator_error_to_string(iot_actuator_error_t error);

#ifdef __cplusplus
}
#endif
