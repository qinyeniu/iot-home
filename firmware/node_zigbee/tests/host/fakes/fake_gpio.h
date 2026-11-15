#pragma once

#include "driver/gpio.h"

void fake_gpio_reset(void);
void fake_gpio_set_level(gpio_num_t gpio, int level);
void fake_gpio_set_config_error(int error);
int fake_gpio_config_count(void);
