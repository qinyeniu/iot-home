#pragma once

#include <stdint.h>

typedef uint32_t TickType_t;

typedef int portMUX_TYPE;

#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)(mux))
#define portEXIT_CRITICAL(mux) ((void)(mux))

#define pdMS_TO_TICKS(ms) ((TickType_t)((uint32_t)(ms) / 10U))
#define pdTICKS_TO_MS(ticks) ((uint32_t)(ticks) * 10U)
