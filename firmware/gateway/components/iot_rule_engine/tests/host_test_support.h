#pragma once

#include <stdbool.h>
#include <stdint.h>

void host_test_reset(void);
void host_test_set_now_ms(uint32_t now_ms);
void host_test_advance_ms(uint32_t delta_ms);
uint32_t host_test_now_ms(void);
uint32_t host_test_random_seed(uint32_t seed);
int host_test_nvs_key_count(void);
void host_test_nvs_seed(const char *key, const char *value);
void host_test_nvs_fail_erase(int times);
void host_test_nvs_fail_erase_after(int successes);
