#include "iot_actuator_fan.h"

#include <stdlib.h>

#include "esp_timer.h"

struct iot_fan_device {
    iot_fan_config_t config;
    iot_actuator_health_t health;
    iot_actuator_command_state_t command;
    iot_fan_mode_t active_mode;
    iot_fan_mode_t commanded_mode;
    iot_fan_mode_t pending_mode;
    bool pending;
    uint64_t transition_at_us;
    uint64_t last_change_us;
    uint32_t transition_count;
};

const char *iot_fan_mode_to_string(iot_fan_mode_t mode)
{
    switch (mode) {
    case IOT_FAN_MODE_STOP:
        return "stop";
    case IOT_FAN_MODE_FORWARD:
        return "forward";
    case IOT_FAN_MODE_REVERSE:
        return "reverse";
    default:
        return "invalid";
    }
}

static int fan_level_for(const iot_fan_config_t *config, bool active)
{
    int active_level = active ? 0 : 1;
    return config->active_low ? active_level
                              : (active_level == 0 ? 1 : 0);
}

static bool fan_mode_is_direction(iot_fan_mode_t mode)
{
    return mode == IOT_FAN_MODE_FORWARD || mode == IOT_FAN_MODE_REVERSE;
}

static esp_err_t fan_write_levels(iot_fan_handle_t handle, int ina, int inb,
                                  uint64_t now_us)
{
    esp_err_t ina_err =
        gpio_set_level(handle->config.ina_gpio, (uint32_t)ina);
    esp_err_t inb_err =
        gpio_set_level(handle->config.inb_gpio, (uint32_t)inb);
    esp_err_t err = ina_err != ESP_OK ? ina_err : inb_err;
    if (err != ESP_OK) {
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        return err;
    }
    if (gpio_get_level(handle->config.ina_gpio) != ina ||
        gpio_get_level(handle->config.inb_gpio) != inb) {
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

static esp_err_t fan_write_mode(iot_fan_handle_t handle, iot_fan_mode_t mode,
                                uint64_t now_us)
{
    bool active = fan_mode_is_direction(mode);
    int ina = fan_level_for(&handle->config,
                            active && mode == IOT_FAN_MODE_FORWARD);
    int inb = fan_level_for(&handle->config,
                            active && mode == IOT_FAN_MODE_REVERSE);

    /*
     * 先强制两路无效，再给出目标方向；任何时刻都不会同时输出有效电平。
     * 这也是正反转切换死区的硬件保障。
     */
    int inactive = fan_level_for(&handle->config, false);
    esp_err_t err = fan_write_levels(handle, inactive, inactive, now_us);
    if (err != ESP_OK) {
        handle->command.accepted = false;
        return err;
    }
    if (active) {
        err = fan_write_levels(handle, ina, inb, now_us);
        if (err != ESP_OK) {
            handle->command.accepted = false;
            (void)fan_write_levels(handle, inactive, inactive, now_us);
            return err;
        }
    }
    handle->active_mode = mode;
    handle->last_change_us = now_us;
    handle->transition_count++;
    handle->pending = false;
    return ESP_OK;
}

static esp_err_t fan_enter_dead_time(iot_fan_handle_t handle,
                                     iot_fan_mode_t mode, uint64_t now_us)
{
    int inactive = fan_level_for(&handle->config, false);
    esp_err_t err = fan_write_levels(handle, inactive, inactive, now_us);
    if (err != ESP_OK) {
        return err;
    }
    handle->active_mode = IOT_FAN_MODE_STOP;
    handle->last_change_us = now_us;
    handle->transition_count++;
    handle->pending = true;
    handle->pending_mode = mode;
    handle->transition_at_us =
        now_us + (uint64_t)handle->config.dead_time_ms * 1000U;
    return ESP_OK;
}

esp_err_t iot_fan_init(const iot_fan_config_t *config, iot_fan_handle_t *out)
{
    if (config == NULL || out == NULL ||
        !GPIO_IS_VALID_OUTPUT_GPIO(config->ina_gpio) ||
        !GPIO_IS_VALID_OUTPUT_GPIO(config->inb_gpio) ||
        config->ina_gpio == config->inb_gpio) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t dead_time_ms = config->dead_time_ms == 0U
                                ? IOT_FAN_DEAD_TIME_MS_DEFAULT
                                : config->dead_time_ms;
    if (dead_time_ms > IOT_FAN_DEAD_TIME_MS_LIMIT) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    iot_fan_handle_t handle = calloc(1, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->config = *config;
    handle->config.dead_time_ms = dead_time_ms;
    handle->active_mode = IOT_FAN_MODE_STOP;
    handle->commanded_mode = IOT_FAN_MODE_STOP;
    iot_actuator_health_reset(&handle->health);
    iot_actuator_command_state_reset(&handle->command);

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << config->ina_gpio) |
                        (1ULL << config->inb_gpio),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        free(handle);
        return err;
    }
    err = fan_write_mode(handle, IOT_FAN_MODE_STOP,
                         (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        (void)gpio_reset_pin(config->ina_gpio);
        (void)gpio_reset_pin(config->inb_gpio);
        free(handle);
        return err;
    }
    handle->transition_count = 0U;
    handle->last_change_us = 0U;
    iot_actuator_command_state_set(&handle->command, false, true, 0U);
    iot_actuator_health_mark_initialized(&handle->health);
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_fan_set_mode(iot_fan_handle_t handle, iot_fan_mode_t mode)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (mode != IOT_FAN_MODE_STOP && mode != IOT_FAN_MODE_FORWARD &&
        mode != IOT_FAN_MODE_REVERSE) {
        iot_actuator_health_on_command(&handle->health);
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_RANGE,
                                     (uint64_t)esp_timer_get_time());
        return ESP_ERR_INVALID_ARG;
    }

    uint64_t now_us = (uint64_t)esp_timer_get_time();
    iot_actuator_health_on_command(&handle->health);
    handle->commanded_mode = mode;
    if (mode == IOT_FAN_MODE_STOP) {
        handle->pending = false;
        esp_err_t err = fan_write_mode(handle, mode, now_us);
        if (err != ESP_OK) {
            iot_actuator_command_state_set(&handle->command, false, false,
                                           now_us);
        } else {
            iot_actuator_health_on_accept(&handle->health, now_us);
            iot_actuator_command_state_set(&handle->command, false, true,
                                           now_us);
        }
        return err;
    }
    if (handle->pending) {
        /*
         * 死区期间硬件已强制停止，active_mode 固定为 STOP；
         * 这里只更新待执行方向，不能把 STOP 误当成已完成的目标方向。
         */
        handle->pending_mode = mode;
        iot_actuator_health_on_accept(&handle->health, now_us);
        iot_actuator_command_state_set(&handle->command, true, true, now_us);
        return ESP_OK;
    }
    if (mode == handle->active_mode) {
        iot_actuator_health_on_accept(&handle->health, now_us);
        iot_actuator_command_state_set(&handle->command, true, true, now_us);
        return ESP_OK;
    }
    if (handle->active_mode == IOT_FAN_MODE_STOP) {
        esp_err_t err = fan_write_mode(handle, mode, now_us);
        if (err != ESP_OK) {
            iot_actuator_command_state_set(&handle->command, true, false,
                                           now_us);
        } else {
            iot_actuator_health_on_accept(&handle->health, now_us);
            iot_actuator_command_state_set(&handle->command, true, true,
                                           now_us);
        }
        return err;
    }

    esp_err_t err = fan_enter_dead_time(handle, mode, now_us);
    if (err != ESP_OK) {
        iot_actuator_command_state_set(&handle->command, true, false, now_us);
    } else {
        iot_actuator_health_on_accept(&handle->health, now_us);
        iot_actuator_command_state_set(&handle->command, true, true, now_us);
    }
    return err;
}

esp_err_t iot_fan_tick(iot_fan_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!handle->pending) {
        return ESP_OK;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    if (now_us < handle->transition_at_us) {
        return ESP_OK;
    }
    esp_err_t err = fan_write_mode(handle, handle->pending_mode, now_us);
    if (err != ESP_OK) {
        handle->transition_at_us =
            now_us + (uint64_t)handle->config.dead_time_ms * 1000U;
        iot_actuator_command_state_set(&handle->command, true, false, now_us);
    } else {
        iot_actuator_health_on_accept(&handle->health, now_us);
        iot_actuator_command_state_set(&handle->command, true, true, now_us);
    }
    return err;
}

esp_err_t iot_fan_get_state(iot_fan_handle_t handle, iot_fan_state_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    *out = (iot_fan_state_t){
        .active_mode = handle->active_mode,
        .commanded_mode = handle->commanded_mode,
        .pending = handle->pending,
        .accepted = handle->command.accepted,
        .confirmed = false,
        .confirmation_supported = false,
        .transition_count = handle->transition_count,
        .sequence = handle->command.sequence,
        .last_change_us = handle->last_change_us,
        .ina_level = gpio_get_level(handle->config.ina_gpio),
        .inb_level = gpio_get_level(handle->config.inb_gpio),
    };
    return ESP_OK;
}

esp_err_t iot_fan_get_health(iot_fan_handle_t handle,
                             iot_actuator_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = handle->health;
    return ESP_OK;
}

esp_err_t iot_fan_deinit(iot_fan_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = fan_write_mode(handle, IOT_FAN_MODE_STOP,
                                   (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_reset_pin(handle->config.ina_gpio);
    if (err == ESP_OK) {
        err = gpio_reset_pin(handle->config.inb_gpio);
    }
    if (err != ESP_OK) {
        return err;
    }
    iot_actuator_health_mark_deinitialized(&handle->health);
    free(handle);
    return ESP_OK;
}
