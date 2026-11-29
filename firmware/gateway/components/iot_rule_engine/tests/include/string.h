#pragma once

#include_next <string.h>

#ifdef __cplusplus
extern "C" {
#endif

size_t strlcpy(char *dst, const char *src, size_t size);

#ifdef __cplusplus
}
#endif
