#include "iot_actuator_relay.h"

#include <stdlib.h>

#include "esp_timer.h"

struct iot_relay_device {
    iot_relay_config_t config;
    iot_actuator_health_t health;
    iot_actuator_command_state_t command;
    bool commanded_on;
    bool accepted_on;
    uint32_t switch_count;
    uint64_t last_change_us;
};

static int relay_level_for(const iot_relay_config_t *config, bool on)
{
    int active = on ? 0 : 1;
    return config->active_low ? active : (active == 0 ? 1 : 0);
}

static esp_err_t relay_apply(iot_relay_handle_t handle, bool on,
                             uint64_t now_us)
{
    int level = relay_level_for(&handle->config, on);
    esp_err_t err = gpio_set_level(handle->config.gpio, (uint32_t)level);
    if (err != ESP_OK) {
        handle->commanded_on = on;
        handle->accepted_on = false;
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        iot_actuator_command_state_set(&handle->command, on, false, now_us);
        return err;
    }
    if (gpio_get_level(handle->config.gpio) != level) {
        handle->commanded_on = on;
        handle->accepted_on = false;
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        iot_actuator_command_state_set(&handle->command, on, false, now_us);
        return ESP_ERR_INVALID_STATE;
    }

    if (handle->commanded_on != on || !handle->accepted_on) {
        handle->last_change_us = now_us;
        handle->switch_count++;
    }
    handle->commanded_on = on;
    handle->accepted_on = true;
    iot_actuator_health_on_accept(&handle->health, now_us);
    iot_actuator_command_state_set(&handle->command, on, true, now_us);
    return ESP_OK;
}

esp_err_t iot_relay_init(const iot_relay_config_t *config,
                         iot_relay_handle_t *out)
{
    if (config == NULL || out == NULL || !GPIO_IS_VALID_OUTPUT_GPIO(config->gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    iot_relay_handle_t handle = calloc(1, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->config = *config;
    iot_actuator_health_reset(&handle->health);
    iot_actuator_command_state_reset(&handle->command);
    /* 初始化写入安全状态不算一次用户切换。 */
    handle->commanded_on = false;
    handle->accepted_on = true;

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << config->gpio,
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

    /* 安全默认：初始化阶段绝不吸合继电器。 */
    err = relay_apply(handle, false, (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        (void)gpio_reset_pin(config->gpio);
        free(handle);
        return err;
    }
    iot_actuator_health_mark_initialized(&handle->health);
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_relay_set(iot_relay_handle_t handle, bool on)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    iot_actuator_health_on_command(&handle->health);
    return relay_apply(handle, on, now_us);
}

esp_err_t iot_relay_get_state(iot_relay_handle_t handle,
                              iot_relay_state_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    *out = (iot_relay_state_t){
        .commanded_on = handle->commanded_on,
        .accepted_on = handle->accepted_on,
        .confirmed_on = false,
        .confirmation_supported = false,
        .switch_count = handle->switch_count,
        .sequence = handle->command.sequence,
        .last_change_us = handle->last_change_us,
        .gpio_level = gpio_get_level(handle->config.gpio),
    };
    return ESP_OK;
}

esp_err_t iot_relay_get_health(iot_relay_handle_t handle,
                               iot_actuator_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = handle->health;
    return ESP_OK;
}

esp_err_t iot_relay_deinit(iot_relay_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = relay_apply(handle, false,
                                (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_reset_pin(handle->config.gpio);
    if (err != ESP_OK) {
        return err;
    }
    iot_actuator_health_mark_deinitialized(&handle->health);
    free(handle);
    return ESP_OK;
}
