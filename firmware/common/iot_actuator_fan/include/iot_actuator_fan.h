#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "iot_actuator_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_FAN_DEAD_TIME_MS_DEFAULT 50U
#define IOT_FAN_DEAD_TIME_MS_LIMIT   500U

typedef enum {
    IOT_FAN_MODE_STOP = 0,
    IOT_FAN_MODE_FORWARD = 1,
    IOT_FAN_MODE_REVERSE = 2,
} iot_fan_mode_t;

typedef struct {
    gpio_num_t ina_gpio;
    gpio_num_t inb_gpio;
    bool active_low; /* 模块实测：低电平有效，停止时两路均为高 */
    uint32_t dead_time_ms; /* 0 表示使用默认值 50 ms */
} iot_fan_config_t;

typedef struct {
    iot_fan_mode_t active_mode;
    iot_fan_mode_t commanded_mode;
    bool pending;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t transition_count;
    uint32_t sequence;
    uint64_t last_change_us;
    int ina_level;
    int inb_level;
} iot_fan_state_t;

typedef struct iot_fan_device *iot_fan_handle_t;

esp_err_t iot_fan_init(const iot_fan_config_t *config, iot_fan_handle_t *out);
esp_err_t iot_fan_set_mode(iot_fan_handle_t handle, iot_fan_mode_t mode);
/* 周期调用；死区结束后执行待处理的方向切换。 */
esp_err_t iot_fan_tick(iot_fan_handle_t handle);
esp_err_t iot_fan_get_state(iot_fan_handle_t handle, iot_fan_state_t *out);
esp_err_t iot_fan_get_health(iot_fan_handle_t handle,
                             iot_actuator_health_t *out);
esp_err_t iot_fan_deinit(iot_fan_handle_t handle);

const char *iot_fan_mode_to_string(iot_fan_mode_t mode);

#ifdef __cplusplus
}
#endif
