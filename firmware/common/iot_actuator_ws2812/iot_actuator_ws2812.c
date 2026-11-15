#include "iot_actuator_ws2812.h"

#include <stdlib.h>

#include "driver/rmt_tx.h"
#include "esp_timer.h"

struct iot_ws2812_device {
    iot_ws2812_config_t config;
    iot_actuator_health_t health;
    iot_actuator_command_state_t command;
    rmt_channel_handle_t channel;
    rmt_encoder_handle_t encoder;
    bool encoder_deleted;
    bool channel_deleted;
    uint32_t commanded_rgb;
    uint32_t applied_rgb;
    uint32_t frame_count;
    uint64_t last_change_us;
};

static uint8_t clamp_channel(uint32_t value, uint16_t max_channel)
{
    return value > max_channel ? (uint8_t)max_channel : (uint8_t)value;
}

uint32_t iot_ws2812_clamp_rgb(uint32_t rgb, uint16_t max_channel)
{
    uint32_t r = clamp_channel((rgb >> 16) & 0xFFU, max_channel);
    uint32_t g = clamp_channel((rgb >> 8) & 0xFFU, max_channel);
    uint32_t b = clamp_channel(rgb & 0xFFU, max_channel);
    return (r << 16) | (g << 8) | b;
}

void iot_ws2812_rgb_to_grb(uint32_t rgb, uint8_t out[3])
{
    if (out == NULL) {
        return;
    }
    out[0] = (uint8_t)((rgb >> 8) & 0xFFU);  /* G */
    out[1] = (uint8_t)((rgb >> 16) & 0xFFU); /* R */
    out[2] = (uint8_t)(rgb & 0xFFU);         /* B */
}

static esp_err_t ws2812_transmit_rgb(iot_ws2812_handle_t handle, uint32_t rgb,
                                     uint64_t now_us)
{
    uint8_t pixels[3];
    iot_ws2812_rgb_to_grb(rgb, pixels);
    rmt_transmit_config_t tx_cfg = {
        .loop_count = 0,
    };
    esp_err_t err = rmt_transmit(handle->channel, handle->encoder, pixels,
                                 sizeof(pixels), &tx_cfg);
    if (err == ESP_OK) {
        err = rmt_tx_wait_all_done(handle->channel,
                                   (int)handle->config.timeout_ms);
    }
    if (err != ESP_OK) {
        iot_actuator_health_on_error(
            &handle->health,
            err == ESP_ERR_TIMEOUT ? IOT_ACTUATOR_ERR_TIMEOUT
                                   : IOT_ACTUATOR_ERR_INTERNAL,
            now_us);
        iot_actuator_command_state_set(&handle->command, rgb != 0U, false,
                                       now_us);
        return err;
    }
    handle->commanded_rgb = rgb;
    handle->applied_rgb = rgb;
    handle->frame_count++;
    handle->last_change_us = now_us;
    iot_actuator_health_on_accept(&handle->health, now_us);
    iot_actuator_command_state_set(&handle->command, rgb != 0U, true, now_us);
    return ESP_OK;
}

static void ws2812_release(iot_ws2812_handle_t handle)
{
    if (handle->encoder != NULL && !handle->encoder_deleted) {
        if (rmt_del_encoder(handle->encoder) == ESP_OK) {
            handle->encoder_deleted = true;
        }
    }
    if (handle->channel != NULL && !handle->channel_deleted) {
        (void)rmt_disable(handle->channel);
        if (rmt_del_channel(handle->channel) == ESP_OK) {
            handle->channel_deleted = true;
        }
    }
}

esp_err_t iot_ws2812_init(const iot_ws2812_config_t *config,
                          iot_ws2812_handle_t *out)
{
    if (config == NULL || out == NULL ||
        !GPIO_IS_VALID_OUTPUT_GPIO(config->gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    iot_ws2812_handle_t handle = calloc(1, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->config = *config;
    handle->config.resolution_hz = config->resolution_hz == 0U
                                       ? IOT_WS2812_RESOLUTION_HZ_DEFAULT
                                       : config->resolution_hz;
    handle->config.max_channel = config->max_channel == 0U
                                     ? 255U
                                     : config->max_channel;
    handle->config.timeout_ms = config->timeout_ms == 0U
                                    ? IOT_WS2812_TIMEOUT_MS_DEFAULT
                                    : config->timeout_ms;
    iot_actuator_health_reset(&handle->health);
    iot_actuator_command_state_reset(&handle->command);

    rmt_tx_channel_config_t channel_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .gpio_num = config->gpio,
        .mem_block_symbols = 64,
        .trans_queue_depth = 4,
        .resolution_hz = handle->config.resolution_hz,
    };
    esp_err_t err = rmt_new_tx_channel(&channel_cfg, &handle->channel);
    if (err != ESP_OK) {
        free(handle);
        return err;
    }

    /*
     * 10 MHz 下 1 tick = 0.1 us：
     * bit0 = 0.3 us 高 + 0.9 us 低，bit1 = 0.9 us 高 + 0.3 us 低。
     */
    rmt_bytes_encoder_config_t encoder_cfg = {
        .bit0 = {.duration0 = 3U, .level0 = 1U,
                 .duration1 = 9U, .level1 = 0U},
        .bit1 = {.duration0 = 9U, .level0 = 1U,
                 .duration1 = 3U, .level1 = 0U},
        .flags = {
            .msb_first = true,
        },
    };
    err = rmt_new_bytes_encoder(&encoder_cfg, &handle->encoder);
    if (err == ESP_OK) {
        err = rmt_enable(handle->channel);
    }
    if (err == ESP_OK) {
        err = ws2812_transmit_rgb(handle, 0U,
                                  (uint64_t)esp_timer_get_time());
    }
    if (err != ESP_OK) {
        ws2812_release(handle);
        free(handle);
        return err;
    }
    handle->frame_count = 0U;
    handle->command.sequence = 1U;
    iot_actuator_health_mark_initialized(&handle->health);
    *out = handle;
    return ESP_OK;
}

esp_err_t iot_ws2812_set_rgb(iot_ws2812_handle_t handle, uint32_t rgb)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    iot_actuator_health_on_command(&handle->health);
    uint32_t clamped = iot_ws2812_clamp_rgb(rgb, handle->config.max_channel);
    handle->commanded_rgb = clamped;
    return ws2812_transmit_rgb(handle, clamped, now_us);
}

esp_err_t iot_ws2812_get_state(iot_ws2812_handle_t handle,
                               iot_ws2812_state_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!handle->health.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    *out = (iot_ws2812_state_t){
        .commanded_rgb = handle->commanded_rgb,
        .applied_rgb = handle->applied_rgb,
        .max_channel = handle->config.max_channel,
        .accepted = handle->command.accepted,
        .confirmed = false,
        .confirmation_supported = false,
        .frame_count = handle->frame_count,
        .sequence = handle->command.sequence,
        .last_change_us = handle->last_change_us,
    };
    return ESP_OK;
}

esp_err_t iot_ws2812_get_health(iot_ws2812_handle_t handle,
                                iot_actuator_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = handle->health;
    return ESP_OK;
}

esp_err_t iot_ws2812_deinit(iot_ws2812_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = ws2812_transmit_rgb(handle, 0U,
                                        (uint64_t)esp_timer_get_time());
    if (err != ESP_OK) {
        return err;
    }
    if (handle->encoder != NULL && !handle->encoder_deleted) {
        err = rmt_del_encoder(handle->encoder);
        if (err != ESP_OK) {
            return err;
        }
        handle->encoder_deleted = true;
    }
    if (handle->channel != NULL && !handle->channel_deleted) {
        err = rmt_disable(handle->channel);
        if (err != ESP_OK) {
            return err;
        }
        err = rmt_del_channel(handle->channel);
        if (err != ESP_OK) {
            return err;
        }
        handle->channel_deleted = true;
    }
    /*
     * RMT 资源已经释放，句柄不能再用于重试；GPIO 复位失败只上报错误，
     * 仍释放句柄，避免后续访问已删除的 RMT 通道。
     */
    err = gpio_reset_pin(handle->config.gpio);
    iot_actuator_health_mark_deinitialized(&handle->health);
    free(handle);
    return err;
}
