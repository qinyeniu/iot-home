#include "fake_gpio.h"

static int s_levels[64];
static int s_config_count;
static int s_config_error;

void fake_gpio_reset(void)
{
    for (int i = 0; i < 64; ++i) {
        s_levels[i] = 0;
    }
    s_config_count = 0;
    s_config_error = 0;
}

void fake_gpio_set_level(gpio_num_t gpio, int level)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_levels[gpio] = level;
    }
}

void fake_gpio_set_config_error(int error)
{
    s_config_error = error;
}

int fake_gpio_config_count(void)
{
    return s_config_count;
}

esp_err_t gpio_config(const gpio_config_t *config)
{
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_config_error != 0) {
        return s_config_error;
    }
    s_config_count++;
    return ESP_OK;
}

esp_err_t gpio_reset_pin(gpio_num_t gpio)
{
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

int gpio_get_level(gpio_num_t gpio)
{
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return 0;
    }
    return s_levels[gpio];
}

esp_err_t gpio_set_level(gpio_num_t gpio, uint32_t level)
{
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    s_levels[gpio] = level != 0U ? 1 : 0;
    return ESP_OK;
}
