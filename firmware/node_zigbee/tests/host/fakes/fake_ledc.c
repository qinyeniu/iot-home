#include "fake_ledc.h"

static uint32_t s_duty[LEDC_CHANNEL_MAX];
static uint32_t s_update_count[LEDC_CHANNEL_MAX];
static uint32_t s_stop_count[LEDC_CHANNEL_MAX];
static uint32_t s_idle_level[LEDC_CHANNEL_MAX];
static uint32_t s_readback[LEDC_CHANNEL_MAX];
static int s_readback_valid[LEDC_CHANNEL_MAX];
static int s_timer_error;
static int s_channel_error;
static int s_duty_error;
static int s_stop_error;

void fake_ledc_reset(void)
{
    for (int i = 0; i < LEDC_CHANNEL_MAX; ++i) {
        s_duty[i] = 0;
        s_update_count[i] = 0;
        s_stop_count[i] = 0;
        s_idle_level[i] = 0;
        s_readback[i] = 0;
        s_readback_valid[i] = 0;
    }
    s_timer_error = 0;
    s_channel_error = 0;
    s_duty_error = 0;
    s_stop_error = 0;
}

void fake_ledc_set_timer_error(int error)
{
    s_timer_error = error;
}

void fake_ledc_set_channel_error(int error)
{
    s_channel_error = error;
}

void fake_ledc_set_duty_error(int error)
{
    s_duty_error = error;
}

void fake_ledc_set_stop_error(int error)
{
    s_stop_error = error;
}

void fake_ledc_set_readback(ledc_channel_t channel, uint32_t duty)
{
    if (channel >= 0 && channel < LEDC_CHANNEL_MAX) {
        s_readback[channel] = duty;
        s_readback_valid[channel] = 1;
    }
}

void fake_ledc_clear_readback(ledc_channel_t channel)
{
    if (channel >= 0 && channel < LEDC_CHANNEL_MAX) {
        s_readback_valid[channel] = 0;
    }
}

uint32_t fake_ledc_get_duty(ledc_channel_t channel)
{
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return 0;
    }
    return s_duty[channel];
}

uint32_t fake_ledc_update_count(ledc_channel_t channel)
{
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return 0;
    }
    return s_update_count[channel];
}

uint32_t fake_ledc_stop_count(ledc_channel_t channel)
{
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return 0;
    }
    return s_stop_count[channel];
}

uint32_t fake_ledc_last_idle_level(ledc_channel_t channel)
{
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return 0;
    }
    return s_idle_level[channel];
}

esp_err_t ledc_timer_config(const ledc_timer_config_t *config)
{
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_timer_error != 0) {
        return s_timer_error;
    }
    return ESP_OK;
}

esp_err_t ledc_channel_config(const ledc_channel_config_t *config)
{
    if (config == NULL || config->channel < 0 ||
        config->channel >= LEDC_CHANNEL_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_channel_error != 0) {
        return s_channel_error;
    }
    s_duty[config->channel] = config->duty;
    return ESP_OK;
}

esp_err_t ledc_set_duty(ledc_mode_t speed_mode, ledc_channel_t channel,
                        uint32_t duty)
{
    (void)speed_mode;
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_duty_error != 0) {
        return s_duty_error;
    }
    s_duty[channel] = duty;
    s_update_count[channel]++;
    return ESP_OK;
}

esp_err_t ledc_update_duty(ledc_mode_t speed_mode, ledc_channel_t channel)
{
    (void)speed_mode;
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_duty_error != 0) {
        return s_duty_error;
    }
    s_update_count[channel]++;
    return ESP_OK;
}

uint32_t ledc_get_duty(ledc_mode_t speed_mode, ledc_channel_t channel)
{
    (void)speed_mode;
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return 0;
    }
    if (s_readback_valid[channel]) {
        return s_readback[channel];
    }
    return s_duty[channel];
}

esp_err_t ledc_stop(ledc_mode_t speed_mode, ledc_channel_t channel,
                    uint32_t idle_level)
{
    (void)speed_mode;
    if (channel < 0 || channel >= LEDC_CHANNEL_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_stop_error != 0) {
        return s_stop_error;
    }
    s_stop_count[channel]++;
    s_idle_level[channel] = idle_level;
    s_duty[channel] = 0;
    return ESP_OK;
}
