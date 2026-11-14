#pragma once

#include <stdint.h>

int64_t esp_timer_get_time(void);

void fake_esp_timer_reset(void);
void fake_esp_timer_advance(int64_t delta_us);
