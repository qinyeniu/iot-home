#include "iot_log_throttle.h"

void iot_log_throttle_reset(iot_log_throttle_t *throttle)
{
    if (throttle == NULL) {
        return;
    }
    throttle->last_log_ms = 0U;
    throttle->suppressed = 0U;
    throttle->started = false;
}

bool iot_log_throttle_should_log(iot_log_throttle_t *throttle, uint32_t now_ms,
                                 uint32_t interval_ms)
{
    if (throttle == NULL) {
        return false;
    }
    if (interval_ms == 0U) {
        return true;
    }

    uint32_t elapsed = now_ms - throttle->last_log_ms;
    if (!throttle->started || elapsed >= interval_ms) {
        throttle->started = true;
        throttle->last_log_ms = now_ms;
        return true;
    }

    throttle->suppressed++;
    return false;
}

uint32_t iot_log_throttle_take_suppressed(iot_log_throttle_t *throttle)
{
    if (throttle == NULL) {
        return 0U;
    }
    uint32_t suppressed = throttle->suppressed;
    throttle->suppressed = 0U;
    return suppressed;
}
