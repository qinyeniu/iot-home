#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "freertos/semphr.h"

void fake_semphr_reset(void);
void fake_semphr_set_create_null(bool enabled);
void fake_semphr_set_take_ok(bool enabled);
uint32_t fake_semphr_create_count(void);
uint32_t fake_semphr_delete_count(void);
uint32_t fake_semphr_take_count(void);
uint32_t fake_semphr_give_count(void);
