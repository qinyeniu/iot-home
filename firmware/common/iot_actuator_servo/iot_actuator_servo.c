#include "iot_actuator_servo.h"

#include <stdlib.h>

#include "esp_timer.h"

struct iot_servo_device {
    iot_servo_config_t config;
    iot_actuator_health_t health;
    iot_actuator_command_state_t command;
    uint16_t commanded_pulse_us;
    uint16_t applied_pulse_us;
    uint32_t duty;
    uint32_t move_count;
    uint64_t last_change_us;
};

uint16_t iot_servo_clamp_pulse_us(uint16_t pulse_us, uint16_t min_pulse_us,
                                  uint16_t max_pulse_us)
{
    if (pulse_us < min_pulse_us) {
        return min_pulse_us;
    }
    if (pulse_us > max_pulse_us) {
        return max_pulse_us;
    }
    return pulse_us;
}

uint32_t iot_servo_pulse_to_duty(uint16_t pulse_us, uint32_t max_duty,
                                 uint32_t period_us)
{
    if (period_us == 0U) {
        return 0U;
    }
    return ((uint32_t)pulse_us * max_duty) / period_us;
}

static uint32_t servo_period_us(const iot_servo_config_t *config)
{
    return 1000000U / config->freq_hz;
}

static uint32_t servo_max_duty(const iot_servo_config_t *config)
{
    return (1U << (uint32_t)config->duty_resolution) - 1U;
}

static esp_err_t servo_apply_pulse(iot_servo_handle_t handle,
                                   uint16_t pulse_us, uint64_t now_us)
{
    uint32_t duty = iot_servo_pulse_to_duty(pulse_us,
                                            servo_max_duty(&handle->config),
                                            servo_period_us(&handle->config));
    esp_err_t err = ledc_set_duty(handle->config.speed_mode,
                                  handle->config.channel, duty);
    if (err == ESP_OK) {
        err = ledc_update_duty(handle->config.speed_mode,
                               handle->config.channel);
    }
    if (err != ESP_OK) {
        handle->commanded_pulse_us = pulse_us;
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        iot_actuator_command_state_set(&handle->command, true, false, now_us);
        return err;
    }
    if (ledc_get_duty(handle->config.speed_mode, handle->config.channel) !=
        duty) {
        handle->commanded_pulse_us = pulse_us;
        iot_actuator_health_on_error(&handle->health, IOT_ACTUATOR_ERR_GPIO,
                                     now_us);
        iot_actuator_command_state_set(&handle->command, true, false, now_us);
        return ESP_ERR_INVALID_STATE;
    }

    if (handle->applied_pulse_us != pulse_us) {
        handle->move_count++;
    }
    handle->commanded_pulse_us = pulse_us;
    handle->applied_pulse_us = pulse_us;
    handle->duty = duty;
    handle->last_change_us = now_us;
    iot_actuator_health_on_accept(&handle->health, now_us);
    iot_actuator_command_state_set(&handle->command, true, true, now_us);
    return ESP_OK;
}

esp_err_t iot_servo_init(const iot_servo_config_t *config,
                         iot_servo_handle_t *out)
{
    if (config == NULL || out == NULL ||
        !GPIO_IS_VALID_OUTPUT_GPIO(config->gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    iot_servo_config_t cfg = *config;
    if (cfg.min_pulse_us == 0U) {
        cfg.min_pulse_us = IOT_SERVO_PULSE_MIN_US_DEFAULT;
    }
    if (cfg.max_pulse_us == 0U) {
        cfg.max_pulse_us = IOT_SERVO_PULSE_MAX_US_DEFAULT;
    }
    if (cfg.safe_pulse_us == 0U) {
        cfg.safe_pulse_us = IOT_SERVO_PULSE_SAFE_US_DEFAULT;
    }
    if (cfg.freq_hz == 0U) {
        cfg.freq_hz = IOT_SERVO_FREQ_HZ_DEFAULT;
    }
    if (cfg.duty_resolution == 0) {
        cfg.duty_resolution = IOT_SERVO_DUTY_RES_DEFAULT;
    }
    if (cfg.min_pulse_us < 100U || cfg.max_pulse_us > 3000U ||
        cfg.min_pulse_us >= cfg.max_pulse_us ||
        cfg.safe_pulse_us < cfg.min_pulse_us ||
        cfg.safe_pulse_us > cfg.max_pulse_us ||
        cfg.freq_hz != IOT_SERVO_FREQ_HZ_DEFAULT ||
        cfg.duty_resolution < LEDC_TIMER_10_BIT ||
        cfg.duty_resolution > LEDC_TIMER_14_BIT) {
        return ESP_ERR_INVALID_ARG;
    }

    iot_servo_handle_t handle = calloc(1, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->config = cfg;
    iot_actuator_health_reset(&handle->health);
    iot_actuator_command_state_reset(&handle->command);

    ledc_timer_config_t timer_cfg = {
        .speed_mode = cfg.speed_mode,
        .duty_resolution = cfg.duty_resolution,
        .timer_num = cfg.timer,
        .freq_hz = cfg.freq_hz,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&timer_cfg);
    if (err != ESP_OK) {
        free(handle);
        return err;
    }

    uint32_t safe_duty = iot_servo_pulse_to_duty(
        cfg.safe_pulse_us, servo_max_duty(&cfg), servo_period_us(&cfg));
    ledc_channel_config_t channel_cfg = {
        .gpio_num = cfg.gpio,
        .speed_mode = cfg.speed_mode,
        .channel = cfg.channel,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = cfg.timer,
        .duty = safe_duty,
        .hpoint = 0,
    };
    err = ledc_channel_config(&channel_cfg);
    if (err != ESP_OK) {
        free(handle);
        return err;
    }
    err = ledc_update_duty(cfg.speed_mode, cfg.channel);
    if (err == ESP_OK &&
        ledc_get_duty(cfg.speed_mode, cfg.channel) != safe_duty) {
        err = ESP_ERR_INVALID_STATE;
    }
    if (err != ESP_OK) {
        (void)ledc_stop(cfg.speed_mode, cfg.channel, 0U);
        free(handle);
        return err;
    }

    handle->commanded_pulse_us = cfg.safe_pulse_us;
    handle->applied_pulse_us = cfg.safe_pulse_us;
    handle->duty = safe_duty;
    iot_actuator_health_on_accept(&handle->health,
                                  (uint64_t)esp_timer_get_time());
    iot_actuator_health_mark_initialized(&handle->health);
    iot_actuator_command_state_set(&handle->command, true, true,
                                   (uint64_t)esp_timer_get_time());
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_servo_set_pulse_us(iot_servo_handle_t handle,
                                 uint16_t pulse_us)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    iot_actuator_health_on_command(&handle->health);
    uint16_t clamped = iot_servo_clamp_pulse_us(
        pulse_us, handle->config.min_pulse_us, handle->config.max_pulse_us);
    return servo_apply_pulse(handle, clamped, now_us);
}

esp_err_t iot_servo_get_state(iot_servo_handle_t handle,
                              iot_servo_state_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    *out = (iot_servo_state_t){
        .commanded_pulse_us = handle->commanded_pulse_us,
        .applied_pulse_us = handle->applied_pulse_us,
        .safe_pulse_us = handle->config.safe_pulse_us,
        .duty = handle->duty,
        .accepted = handle->command.accepted,
        .confirmed = false,
        .confirmation_supported = false,
        .move_count = handle->move_count,
        .sequence = handle->command.sequence,
        .last_change_us = handle->last_change_us,
    };
    return ESP_OK;
}

esp_err_t iot_servo_get_health(iot_servo_handle_t handle,
                               iot_actuator_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = handle->health;
    return ESP_OK;
}

esp_err_t iot_servo_deinit(iot_servo_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = servo_apply_pulse(handle, handle->config.safe_pulse_us,
                                      (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        return err;
    }
    err = ledc_stop(handle->config.speed_mode, handle->config.channel, 0U);
    if (err == ESP_OK) {
        err = gpio_reset_pin(handle->config.gpio);
    }
    if (err != ESP_OK) {
        return err;
    }
    iot_actuator_health_mark_deinitialized(&handle->health);
    free(handle);
    return ESP_OK;
}
