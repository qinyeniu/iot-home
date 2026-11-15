#pragma once

#include "driver/gpio.h"

void fake_gpio_reset(void);
void fake_gpio_set_level(gpio_num_t gpio, int level);
void fake_gpio_set_config_error(int error);
void fake_gpio_set_level_error(gpio_num_t gpio, int error);
void fake_gpio_set_level_error_once(gpio_num_t gpio, int error);
void fake_gpio_set_readback(gpio_num_t gpio, int level);
void fake_gpio_clear_readback(gpio_num_t gpio);
void fake_gpio_set_reset_error(int error);
int fake_gpio_config_count(void);
