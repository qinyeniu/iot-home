#pragma once

#include <stdint.h>

#include "driver/ledc.h"

void fake_ledc_reset(void);
void fake_ledc_set_timer_error(int error);
void fake_ledc_set_channel_error(int error);
void fake_ledc_set_duty_error(int error);
void fake_ledc_set_stop_error(int error);
void fake_ledc_set_readback(ledc_channel_t channel, uint32_t duty);
void fake_ledc_clear_readback(ledc_channel_t channel);
uint32_t fake_ledc_get_duty(ledc_channel_t channel);
uint32_t fake_ledc_update_count(ledc_channel_t channel);
uint32_t fake_ledc_stop_count(ledc_channel_t channel);
uint32_t fake_ledc_last_idle_level(ledc_channel_t channel);
