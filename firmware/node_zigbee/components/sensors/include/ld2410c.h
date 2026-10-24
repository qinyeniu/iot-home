#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "driver/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LD2410C_PRESENCE_GPIO_DEFAULT GPIO_NUM_0

typedef struct {
    gpio_num_t out_gpio;
    bool active_high;   /* true：高电平=有人（LD2410C-P OUT 默认行为） */
} ld2410c_config_t;

typedef struct {
    bool presence;
    int  level;         /* 原始 GPIO 电平 */
} ld2410c_data_t;

typedef struct ld2410c_device *ld2410c_handle_t;

esp_err_t ld2410c_init(const ld2410c_config_t *cfg, ld2410c_handle_t *out);
esp_err_t ld2410c_read(const ld2410c_handle_t handle, ld2410c_data_t *out);
esp_err_t ld2410c_deinit(ld2410c_handle_t handle);

#ifdef __cplusplus
}
#endif