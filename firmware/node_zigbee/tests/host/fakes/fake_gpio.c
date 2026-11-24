#include "fake_gpio.h"

static int s_levels[64];
static int s_readback[64];
static int s_readback_valid[64];
static int s_level_error[64];
static int s_level_error_once[64];
static int s_level_nth[64];
static int s_level_nth_error[64];
static int s_level_call_count[64];
static int s_level_at_config[64];
static int s_level_at_config_valid[64];
static int s_config_count;
static int s_config_error;
static int s_reset_error;

void fake_gpio_reset(void)
{
    for (int i = 0; i < 64; ++i) {
        s_levels[i] = 0;
        s_readback[i] = 0;
        s_readback_valid[i] = 0;
        s_level_error[i] = 0;
        s_level_error_once[i] = 0;
        s_level_nth[i] = 0;
        s_level_nth_error[i] = 0;
        s_level_call_count[i] = 0;
        s_level_at_config[i] = 0;
        s_level_at_config_valid[i] = 0;
    }
    s_config_count = 0;
    s_config_error = 0;
    s_reset_error = 0;
}

void fake_gpio_set_level(gpio_num_t gpio, int level)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_levels[gpio] = level;
        s_readback[gpio] = level != 0 ? 1 : 0;
        s_readback_valid[gpio] = 1;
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

int fake_gpio_level_at_config(gpio_num_t gpio)
{
    if (!GPIO_IS_VALID_GPIO(gpio) || !s_level_at_config_valid[gpio]) {
        return -1;
    }
    return s_level_at_config[gpio];
}

void fake_gpio_set_level_error(gpio_num_t gpio, int error)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_level_error[gpio] = error;
    }
}

void fake_gpio_set_level_error_once(gpio_num_t gpio, int error)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_level_error_once[gpio] = error;
    }
}

void fake_gpio_set_level_error_nth(gpio_num_t gpio, int nth, int error)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_level_nth[gpio] = nth;
        s_level_nth_error[gpio] = error;
        s_level_call_count[gpio] = 0;
    }
}

void fake_gpio_set_readback(gpio_num_t gpio, int level)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_readback[gpio] = level != 0 ? 1 : 0;
        s_readback_valid[gpio] = 1;
    }
}

void fake_gpio_clear_readback(gpio_num_t gpio)
{
    if (GPIO_IS_VALID_GPIO(gpio)) {
        s_readback_valid[gpio] = 0;
    }
}

void fake_gpio_set_reset_error(int error)
{
    s_reset_error = error;
}

esp_err_t gpio_config(const gpio_config_t *config)
{
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_config_error != 0) {
        return s_config_error;
    }
    for (int i = 0; i < 64; ++i) {
        if ((config->pin_bit_mask & (1ULL << i)) != 0U) {
            s_level_at_config[i] = s_levels[i];
            s_level_at_config_valid[i] = 1;
        }
    }
    s_config_count++;
    return ESP_OK;
}

esp_err_t gpio_reset_pin(gpio_num_t gpio)
{
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_reset_error != 0) {
        return s_reset_error;
    }
    return ESP_OK;
}

int gpio_get_level(gpio_num_t gpio)
{
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return 0;
    }
    if (s_readback_valid[gpio]) {
        return s_readback[gpio];
    }
    return s_levels[gpio];
}

esp_err_t gpio_set_level(gpio_num_t gpio, uint32_t level)
{
    if (!GPIO_IS_VALID_GPIO(gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    s_level_call_count[gpio]++;
    if (s_level_nth[gpio] != 0 &&
        s_level_call_count[gpio] == s_level_nth[gpio] &&
        s_level_nth_error[gpio] != 0) {
        int error = s_level_nth_error[gpio];
        s_level_nth[gpio] = 0;
        return error;
    }
    if (s_level_error_once[gpio] != 0) {
        int error = s_level_error_once[gpio];
        s_level_error_once[gpio] = 0;
        return error;
    }
    if (s_level_error[gpio] != 0) {
        return s_level_error[gpio];
    }
    s_levels[gpio] = level != 0U ? 1 : 0;
    return ESP_OK;
}
