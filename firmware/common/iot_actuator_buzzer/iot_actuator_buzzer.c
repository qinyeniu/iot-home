#include "iot_actuator_buzzer.h"

#include <stdlib.h>

#include "esp_timer.h"

struct iot_buzzer_device {
    iot_buzzer_config_t config;
    iot_actuator_health_t health;
    iot_actuator_command_state_t command;
    bool commanded_on;
    bool accepted_on;
    bool sounding;          /* 最近一次成功写入的物理状态 */
    bool off_pending;       /* 关闭写入失败，tick 需继续重试 */
    bool off_pending_auto;  /* 待重试的关闭来自最长鸣响超时 */
    uint64_t on_since_us;
    uint32_t auto_off_count;
    uint64_t last_change_us;
};

static int buzzer_level_for(const iot_buzzer_config_t *config, bool on)
{
    int active = on ? 0 : 1;
    return config->active_low ? active : (active == 0 ? 1 : 0);
}

static esp_err_t buzzer_apply(iot_buzzer_handle_t handle, bool on,
                              uint64_t now_us)
{
    int level = buzzer_level_for(&handle->config, on);
    esp_err_t err = gpio_set_level(handle->config.gpio, (uint32_t)level);
    if (err != ESP_OK) {
        handle->commanded_on = on;
        handle->accepted_on = false;
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        iot_actuator_command_state_set(&handle->command, on, false, now_us);
        return err;
    }
    /*
     * ESP32-C6 输出模式下 gpio_get_level() 不保证反映输出锁存值，
     * 不能作为执行确认，更不能阻断安全静音写入。
     */

    handle->commanded_on = on;
    handle->accepted_on = true;
    handle->sounding = on;
    handle->last_change_us = now_us;
    if (on) {
        handle->on_since_us = now_us;
    } else {
        handle->on_since_us = 0U;
    }
    iot_actuator_health_on_accept(&handle->health, now_us);
    iot_actuator_command_state_set(&handle->command, on, true, now_us);
    return ESP_OK;
}

esp_err_t iot_buzzer_init(const iot_buzzer_config_t *config,
                          iot_buzzer_handle_t *out)
{
    if (config == NULL || out == NULL || !GPIO_IS_VALID_OUTPUT_GPIO(config->gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t max_on_ms = config->max_on_ms == 0U
                             ? IOT_BUZZER_MAX_ON_MS_DEFAULT
                             : config->max_on_ms;
    if (max_on_ms > IOT_BUZZER_MAX_ON_MS_LIMIT) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    iot_buzzer_handle_t handle = calloc(1, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->config = *config;
    handle->config.max_on_ms = max_on_ms;
    iot_actuator_health_reset(&handle->health);
    iot_actuator_command_state_reset(&handle->command);
    handle->accepted_on = true; /* 初始化静音不算一次切换 */

    /*
     * 低电平有效的蜂鸣器在引脚刚被使能为输出时默认输出 0，也就是响。
     * 先把输出锁存预置成静音电平，再使能输出，避免上电瞬间响一下。
     */
    int safe_level = buzzer_level_for(&handle->config, false);
    esp_err_t err = gpio_set_level(config->gpio, (uint32_t)safe_level);
    if (err != ESP_OK) {
        /* 不能保证静音电平时宁可不使能输出。 */
        free(handle);
        return err;
    }

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << config->gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&io);
    if (err != ESP_OK) {
        free(handle);
        return err;
    }
    err = buzzer_apply(handle, false, (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        (void)gpio_reset_pin(config->gpio);
        free(handle);
        return err;
    }
    iot_actuator_health_mark_initialized(&handle->health);
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_buzzer_set(iot_buzzer_handle_t handle, bool on)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    iot_actuator_health_on_command(&handle->health);
    esp_err_t err = buzzer_apply(handle, on, now_us);
    if (err == ESP_OK) {
        handle->off_pending = false;
        handle->off_pending_auto = false;
    } else if (!on) {
        /* 关闭写失败必须保留重试，不能让蜂鸣器一直响。 */
        handle->off_pending = true;
        handle->off_pending_auto = false;
    }
    return err;
}

esp_err_t iot_buzzer_tick(iot_buzzer_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    if (handle->off_pending) {
        bool was_auto = handle->off_pending_auto;
        esp_err_t err = buzzer_apply(handle, false, now_us);
        if (err == ESP_OK) {
            handle->off_pending = false;
            handle->off_pending_auto = false;
            if (was_auto) {
                handle->auto_off_count++;
            }
        }
        return err;
    }
    /*
     * 只有最近一次成功写入仍是 ON 时才需要超时保护。
     * 重复 ON 写失败不能清掉 on_since_us，否则会绕过最长鸣响限制。
     */
    if (!handle->sounding || !handle->commanded_on) {
        return ESP_OK;
    }
    uint64_t limit_us = (uint64_t)handle->config.max_on_ms * 1000U;
    if (now_us < handle->on_since_us ||
        now_us - handle->on_since_us < limit_us) {
        return ESP_OK;
    }
    esp_err_t err = buzzer_apply(handle, false, now_us);
    if (err == ESP_OK) {
        handle->auto_off_count++;
    } else {
        handle->off_pending = true;
        handle->off_pending_auto = true;
    }
    return err;
}

esp_err_t iot_buzzer_get_state(iot_buzzer_handle_t handle,
                               iot_buzzer_state_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t remaining_ms = 0U;
    if (handle->sounding) {
        uint64_t now_us = (uint64_t)esp_timer_get_time();
        uint64_t limit_us = (uint64_t)handle->config.max_on_ms * 1000U;
        uint64_t elapsed = now_us >= handle->on_since_us
                               ? now_us - handle->on_since_us
                               : 0U;
        if (elapsed < limit_us) {
            remaining_ms = (uint32_t)((limit_us - elapsed + 999U) / 1000U);
        }
    }
    *out = (iot_buzzer_state_t){
        .commanded_on = handle->commanded_on,
        .accepted_on = handle->accepted_on,
        .confirmed_on = false,
        .confirmation_supported = false,
        .max_on_ms = handle->config.max_on_ms,
        .remaining_ms = remaining_ms,
        .auto_off_count = handle->auto_off_count,
        .sequence = handle->command.sequence,
        .last_change_us = handle->last_change_us,
        .gpio_level = gpio_get_level(handle->config.gpio),
    };
    return ESP_OK;
}

esp_err_t iot_buzzer_get_health(iot_buzzer_handle_t handle,
                                iot_actuator_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = handle->health;
    return ESP_OK;
}

esp_err_t iot_buzzer_deinit(iot_buzzer_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = buzzer_apply(handle, false,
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
