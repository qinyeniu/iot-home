#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_err.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iot_rule_engine.h"
#include "nvs.h"

#define HOST_NVS_MAX_KEYS 24

typedef struct {
    bool used;
    char key[16];
    char value[768];
} host_nvs_entry_t;

static host_nvs_entry_t s_nvs[HOST_NVS_MAX_KEYS];
static uint32_t s_now_ms;
static uint32_t s_random_state = 1;
static int s_fail_erase_times;
static int s_fail_erase_after = -1;

void host_test_reset(void)
{
    memset(s_nvs, 0, sizeof(s_nvs));
    s_now_ms = 0;
    s_random_state = 1;
    s_fail_erase_times = 0;
    s_fail_erase_after = -1;
}

void host_test_set_now_ms(uint32_t now_ms)
{
    s_now_ms = now_ms;
}

void host_test_advance_ms(uint32_t delta_ms)
{
    s_now_ms += delta_ms;
}

uint32_t host_test_now_ms(void)
{
    return s_now_ms;
}

uint32_t host_test_random_seed(uint32_t seed)
{
    s_random_state = seed == 0 ? 1 : seed;
    return s_random_state;
}

int host_test_nvs_key_count(void)
{
    int count = 0;
    for (int i = 0; i < HOST_NVS_MAX_KEYS; ++i) {
        if (s_nvs[i].used) {
            ++count;
        }
    }
    return count;
}

void host_test_nvs_fail_erase(int times)
{
    s_fail_erase_times = times;
}

void host_test_nvs_fail_erase_after(int successes)
{
    s_fail_erase_after = successes;
}

size_t strlcpy(char *dst, const char *src, size_t size)
{
    const size_t src_len = strlen(src);
    if (size != 0) {
        const size_t copy_len = src_len < size - 1 ? src_len : size - 1;
        memcpy(dst, src, copy_len);
        dst[copy_len] = '\0';
    }
    return src_len;
}

const char *esp_err_to_name(esp_err_t code)
{
    switch (code) {
    case ESP_OK:
        return "ESP_OK";
    case ESP_FAIL:
        return "ESP_FAIL";
    case ESP_ERR_NO_MEM:
        return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG:
        return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE:
        return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_INVALID_SIZE:
        return "ESP_ERR_INVALID_SIZE";
    case ESP_ERR_NVS_NOT_FOUND:
        return "ESP_ERR_NVS_NOT_FOUND";
    case ESP_ERR_NVS_INVALID_LENGTH:
        return "ESP_ERR_NVS_INVALID_LENGTH";
    default:
        return "ESP_ERR_UNKNOWN";
    }
}

uint32_t esp_random(void)
{
    s_random_state = s_random_state * 1664525U + 1013904223U;
    return s_random_state;
}

int64_t esp_timer_get_time(void)
{
    return (int64_t)s_now_ms * 1000;
}

TickType_t xTaskGetTickCount(void)
{
    return (TickType_t)(s_now_ms / 10U);
}

static host_nvs_entry_t *find_key(const char *key)
{
    for (int i = 0; i < HOST_NVS_MAX_KEYS; ++i) {
        if (s_nvs[i].used && strcmp(s_nvs[i].key, key) == 0) {
            return &s_nvs[i];
        }
    }
    return NULL;
}

void host_test_nvs_seed(const char *key, const char *value)
{
    if (key == NULL || value == NULL) {
        return;
    }
    host_nvs_entry_t *entry = find_key(key);
    if (entry == NULL) {
        for (int i = 0; i < HOST_NVS_MAX_KEYS; ++i) {
            if (!s_nvs[i].used) {
                entry = &s_nvs[i];
                break;
            }
        }
    }
    if (entry == NULL) {
        return;
    }
    entry->used = true;
    strlcpy(entry->key, key, sizeof(entry->key));
    strlcpy(entry->value, value, sizeof(entry->value));
}

esp_err_t nvs_open(const char *name, int open_mode, nvs_handle_t *out_handle)
{
    (void)name;
    if (out_handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (open_mode == NVS_READONLY && host_test_nvs_key_count() == 0) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *out_handle = 1;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    (void)handle;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    (void)handle;
    return ESP_OK;
}

esp_err_t nvs_get_str(nvs_handle_t handle, const char *key, char *out_value,
                      size_t *length)
{
    (void)handle;
    if (key == NULL || length == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const host_nvs_entry_t *entry = find_key(key);
    if (entry == NULL) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    const size_t needed = strlen(entry->value) + 1;
    if (out_value == NULL) {
        *length = needed;
        return ESP_OK;
    }
    if (*length < needed) {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    memcpy(out_value, entry->value, needed);
    *length = needed;
    return ESP_OK;
}

esp_err_t nvs_set_str(nvs_handle_t handle, const char *key, const char *value)
{
    (void)handle;
    if (key == NULL || value == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    host_nvs_entry_t *entry = find_key(key);
    if (entry == NULL) {
        for (int i = 0; i < HOST_NVS_MAX_KEYS; ++i) {
            if (!s_nvs[i].used) {
                entry = &s_nvs[i];
                entry->used = true;
                strlcpy(entry->key, key, sizeof(entry->key));
                break;
            }
        }
    }
    if (entry == NULL) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    strlcpy(entry->value, value, sizeof(entry->value));
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char *key)
{
    (void)handle;
    if (s_fail_erase_times != 0) {
        if (s_fail_erase_times > 0) {
            --s_fail_erase_times;
        }
        return ESP_FAIL;
    }
    if (s_fail_erase_after >= 0) {
        if (s_fail_erase_after == 0) {
            s_fail_erase_after = -1;
            return ESP_FAIL;
        }
        --s_fail_erase_after;
    }
    host_nvs_entry_t *entry = find_key(key);
    if (entry == NULL) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    memset(entry, 0, sizeof(*entry));
    return ESP_OK;
}
