#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "iot_actuator_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_BUZZER_MAX_ON_MS_DEFAULT 5000U
#define IOT_BUZZER_MAX_ON_MS_LIMIT   60000U

typedef struct {
    gpio_num_t gpio;
    bool active_low;
    uint32_t max_on_ms; /* 0 表示使用默认值 5000 ms */
} iot_buzzer_config_t;

typedef struct {
    bool commanded_on;
    bool accepted_on;
    bool confirmed_on;
    bool confirmation_supported;
    uint32_t max_on_ms;
    uint32_t remaining_ms;
    uint32_t auto_off_count;
    uint32_t sequence;
    uint64_t last_change_us;
    int gpio_level;
} iot_buzzer_state_t;

typedef struct iot_buzzer_device *iot_buzzer_handle_t;

esp_err_t iot_buzzer_init(const iot_buzzer_config_t *config,
                          iot_buzzer_handle_t *out);
esp_err_t iot_buzzer_set(iot_buzzer_handle_t handle, bool on);
/* 周期调用；到达最长鸣响时间后自动关闭。非阻塞。 */
esp_err_t iot_buzzer_tick(iot_buzzer_handle_t handle);
esp_err_t iot_buzzer_get_state(iot_buzzer_handle_t handle,
                               iot_buzzer_state_t *out);
esp_err_t iot_buzzer_get_health(iot_buzzer_handle_t handle,
                                iot_actuator_health_t *out);
esp_err_t iot_buzzer_deinit(iot_buzzer_handle_t handle);

#ifdef __cplusplus
}
#endif
