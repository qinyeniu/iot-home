#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "iot_actuator_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_WS2812_RESOLUTION_HZ_DEFAULT 10000000U
#define IOT_WS2812_TIMEOUT_MS_DEFAULT    100U

typedef struct {
    gpio_num_t gpio;
    uint32_t resolution_hz; /* 0 表示 10 MHz */
    uint16_t max_channel;   /* 0 表示 255；每通道上限 */
    uint32_t timeout_ms;    /* 0 表示 100 ms */
} iot_ws2812_config_t;

typedef struct {
    uint32_t commanded_rgb;
    uint32_t applied_rgb;
    uint16_t max_channel;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t frame_count;
    uint32_t sequence;
    uint64_t last_change_us;
} iot_ws2812_state_t;

typedef struct iot_ws2812_device *iot_ws2812_handle_t;

uint32_t iot_ws2812_clamp_rgb(uint32_t rgb, uint16_t max_channel);
/* rgb = 0xRRGGBB；输出 WS2812 需要的 G,R,B 字节序。 */
void iot_ws2812_rgb_to_grb(uint32_t rgb, uint8_t out[3]);

esp_err_t iot_ws2812_init(const iot_ws2812_config_t *config,
                          iot_ws2812_handle_t *out);
esp_err_t iot_ws2812_set_rgb(iot_ws2812_handle_t handle, uint32_t rgb);
esp_err_t iot_ws2812_get_state(iot_ws2812_handle_t handle,
                               iot_ws2812_state_t *out);
esp_err_t iot_ws2812_get_health(iot_ws2812_handle_t handle,
                                iot_actuator_health_t *out);
esp_err_t iot_ws2812_deinit(iot_ws2812_handle_t handle);

#ifdef __cplusplus
}
#endif
