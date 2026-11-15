#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "iot_actuator_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    gpio_num_t gpio;
    bool active_low;
} iot_relay_config_t;

typedef struct {
    bool commanded_on;
    bool accepted_on;
    bool confirmed_on;
    bool confirmation_supported;
    uint32_t switch_count;
    uint32_t sequence;
    uint64_t last_change_us;
    int gpio_level;
} iot_relay_state_t;

typedef struct iot_relay_device *iot_relay_handle_t;

/*
 * 初始化后强制进入安全默认状态：继电器释放（OFF）。
 * 本驱动没有物理反馈，confirmed_on 始终为 false。
 */
esp_err_t iot_relay_init(const iot_relay_config_t *config,
                         iot_relay_handle_t *out);
esp_err_t iot_relay_set(iot_relay_handle_t handle, bool on);
esp_err_t iot_relay_get_state(iot_relay_handle_t handle,
                              iot_relay_state_t *out);
esp_err_t iot_relay_get_health(iot_relay_handle_t handle,
                               iot_actuator_health_t *out);
esp_err_t iot_relay_deinit(iot_relay_handle_t handle);

#ifdef __cplusplus
}
#endif
