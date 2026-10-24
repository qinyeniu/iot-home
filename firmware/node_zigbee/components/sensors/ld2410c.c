#include "ld2410c.h"

#include <stdlib.h>

#include "esp_log.h"

static const char *TAG = "ld2410c";

struct ld2410c_device {
    gpio_num_t gpio;
    bool active_high;
};

esp_err_t ld2410c_init(const ld2410c_config_t *cfg, ld2410c_handle_t *out)
{
    if (cfg == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    gpio_num_t gpio = (cfg->out_gpio == GPIO_NUM_NC) ? LD2410C_PRESENCE_GPIO_DEFAULT : cfg->out_gpio;
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return ESP_ERR_INVALID_ARG;
    }

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }

    ld2410c_handle_t h = calloc(1, sizeof(*h));
    if (h == NULL) {
        return ESP_ERR_NO_MEM;
    }
    h->gpio = gpio;
    h->active_high = cfg->active_high;
    *out = h;
    return ESP_OK;
}

esp_err_t ld2410c_read(const ld2410c_handle_t handle, ld2410c_data_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    out->level = gpio_get_level(handle->gpio);
    out->presence = handle->active_high ? (out->level == 1) : (out->level == 0);
    return ESP_OK;
}

esp_err_t ld2410c_deinit(ld2410c_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    free(handle);
    return ESP_OK;
}