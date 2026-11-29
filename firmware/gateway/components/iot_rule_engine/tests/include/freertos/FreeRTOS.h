#pragma once

#include <stdint.h>

typedef uint32_t TickType_t;

#define pdMS_TO_TICKS(ms) ((TickType_t)((uint32_t)(ms) / 10U))
#define pdTICKS_TO_MS(ticks) ((uint32_t)(ticks) * 10U)
