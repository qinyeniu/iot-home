#pragma once

#include "driver/gpio.h"

void fake_gpio_reset(void);
void fake_gpio_set_level(gpio_num_t gpio, int level);
void fake_gpio_set_config_error(int error);
void fake_gpio_set_level_error(gpio_num_t gpio, int error);
void fake_gpio_set_level_error_once(gpio_num_t gpio, int error);
/* 该引脚第 nth 次 gpio_set_level() 调用失败一次；nth<=0 取消。 */
void fake_gpio_set_level_error_nth(gpio_num_t gpio, int nth, int error);
void fake_gpio_set_readback(gpio_num_t gpio, int level);
void fake_gpio_clear_readback(gpio_num_t gpio);
void fake_gpio_set_reset_error(int error);
int fake_gpio_config_count(void);
/* 返回该引脚被 gpio_config() 使能输出瞬间的输出锁存电平，未记录返回 -1。 */
int fake_gpio_level_at_config(gpio_num_t gpio);
