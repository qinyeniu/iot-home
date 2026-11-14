#include "esp_timer.h"

static int64_t s_now_us = 1000;

int64_t esp_timer_get_time(void)
{
    s_now_us += 1000;
    return s_now_us;
}

void fake_esp_timer_reset(void)
{
    s_now_us = 1000;
}

void fake_esp_timer_advance(int64_t delta_us)
{
    s_now_us += delta_us;
}
