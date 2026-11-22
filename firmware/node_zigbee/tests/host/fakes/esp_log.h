#pragma once

static inline void fake_esp_log_discard(const char *fmt, ...)
{
    (void)fmt;
}

#define ESP_LOGE(tag, fmt, ...)                                              \
    do {                                                                     \
        (void)(tag);                                                         \
        fake_esp_log_discard((fmt), ##__VA_ARGS__);                          \
    } while (0)
#define ESP_LOGW(tag, fmt, ...)                                              \
    do {                                                                     \
        (void)(tag);                                                         \
        fake_esp_log_discard((fmt), ##__VA_ARGS__);                          \
    } while (0)
#define ESP_LOGI(tag, fmt, ...)                                              \
    do {                                                                     \
        (void)(tag);                                                         \
        fake_esp_log_discard((fmt), ##__VA_ARGS__);                          \
    } while (0)
#define ESP_LOGD(tag, fmt, ...)                                              \
    do {                                                                     \
        (void)(tag);                                                         \
        fake_esp_log_discard((fmt), ##__VA_ARGS__);                          \
    } while (0)
