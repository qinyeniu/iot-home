#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t last_log_ms;
    uint32_t suppressed;
    bool started;
} iot_log_throttle_t;

/* 清空状态，下一次 should_log() 必定放行。传 NULL 无副作用。 */
void iot_log_throttle_reset(iot_log_throttle_t *throttle);

/*
 * 首次调用放行；之后仅当 now_ms 与上次放行的差值达到 interval_ms 时放行。
 * interval_ms 为 0 表示不限制。now_ms 允许 32 位回绕。传 NULL 返回 false。
 */
bool iot_log_throttle_should_log(iot_log_throttle_t *throttle, uint32_t now_ms,
                                 uint32_t interval_ms);

/* 返回并清零自上次调用以来被抑制的次数。传 NULL 返回 0。 */
uint32_t iot_log_throttle_take_suppressed(iot_log_throttle_t *throttle);
