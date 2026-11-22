#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SSD1306_INIT_FAIL_LOG_INTERVAL_MS 60000U

/* 首次失败立即放行；之后同一串失败每 60 s 聚合打印一次。 */
bool ssd1306_init_failure_should_log(uint32_t now_ms);
uint32_t ssd1306_init_failure_take_suppressed(void);
void ssd1306_note_init_success(void);
