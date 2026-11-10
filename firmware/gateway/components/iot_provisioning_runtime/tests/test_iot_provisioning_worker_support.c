#include "iot_provisioning_runtime_worker_support.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "iot_provisioning_runtime_http.h"

static int s_failures;

#define CHECK(condition) do {                                         \
    if (!(condition)) {                                               \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,    \
               __LINE__);                                             \
        ++s_failures;                                                 \
    }                                                                 \
} while (0)

static iot_http_adapter_t s_adapter;
static bool s_adapter_available;
static bool s_lock_result;
static int s_lock_calls;
static int s_unlock_calls;
static iot_prov_error_t s_wifi_note_result;
static iot_prov_error_t s_mqtt_note_result;
static int s_wifi_note_calls;
static int s_mqtt_note_calls;
static char s_last_test_id[IOT_PROV_TEST_ID_MAX_LEN + 1];
static bool s_last_passed;
static iot_prov_error_t s_last_error;
static iot_prov_field_t s_last_field;
static uint32_t s_last_now_ms;

static int64_t s_timer_us;
static wifi_config_t s_get_config;
static wifi_config_t s_set_config;
static esp_err_t s_get_result;
static esp_err_t s_set_result;
static int s_get_calls;
static int s_set_calls;
static int s_connect_calls;
static int s_disconnect_calls;

static void reset_runtime_stubs(void)
{
    memset(&s_adapter, 0, sizeof(s_adapter));
    s_adapter.initialized = true;
    s_adapter_available = true;
    s_lock_result = true;
    s_lock_calls = 0;
    s_unlock_calls = 0;
    s_wifi_note_result = IOT_PROV_OK;
    s_mqtt_note_result = IOT_PROV_OK;
    s_wifi_note_calls = 0;
    s_mqtt_note_calls = 0;
    memset(s_last_test_id, 0, sizeof(s_last_test_id));
    s_last_passed = false;
    s_last_error = IOT_PROV_OK;
    s_last_field = IOT_PROV_FIELD_NONE;
    s_last_now_ms = 0U;
}

static void reset_wifi_stubs(void)
{
    s_timer_us = 0;
    memset(&s_get_config, 0, sizeof(s_get_config));
    memset(&s_set_config, 0, sizeof(s_set_config));
    s_get_result = ESP_OK;
    s_set_result = ESP_OK;
    s_get_calls = 0;
    s_set_calls = 0;
    s_connect_calls = 0;
    s_disconnect_calls = 0;
}

static void fill_bytes(void *buffer, size_t size, unsigned char value)
{
    unsigned char *p = buffer;

    for (size_t i = 0U; i < size; ++i) {
        p[i] = value;
    }
}

static bool bytes_are_zero(const void *buffer, size_t size)
{
    const unsigned char *p = buffer;

    for (size_t i = 0U; i < size; ++i) {
        if (p[i] != 0U) {
            return false;
        }
    }
    return true;
}

int64_t esp_timer_get_time(void)
{
    return s_timer_us;
}

esp_err_t esp_wifi_get_config(wifi_interface_t interface, wifi_config_t *config)
{
    (void)interface;
    ++s_get_calls;
    if (s_get_result == ESP_OK) {
        *config = s_get_config;
    }
    return s_get_result;
}

esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *config)
{
    (void)interface;
    ++s_set_calls;
    s_set_config = *config;
    return s_set_result;
}

esp_err_t esp_wifi_connect(void)
{
    ++s_connect_calls;
    return ESP_OK;
}

esp_err_t esp_wifi_disconnect(void)
{
    ++s_disconnect_calls;
    return ESP_OK;
}

iot_http_adapter_t *iot_provisioning_runtime_http_adapter(void)
{
    return s_adapter_available ? &s_adapter : NULL;
}

bool iot_provisioning_runtime_http_lock(void)
{
    ++s_lock_calls;
    return s_lock_result;
}

void iot_provisioning_runtime_http_unlock(void)
{
    ++s_unlock_calls;
}

iot_prov_session_t *iot_http_adapter_session(iot_http_adapter_t *adapter)
{
    return adapter != NULL ? &adapter->session : NULL;
}

static void record_note(
    const char *test_id,
    uint32_t now_ms,
    bool passed,
    iot_prov_error_t error,
    iot_prov_field_t field)
{
    (void)snprintf(s_last_test_id, sizeof(s_last_test_id), "%s", test_id);
    s_last_now_ms = now_ms;
    s_last_passed = passed;
    s_last_error = error;
    s_last_field = field;
}

iot_prov_error_t iot_prov_note_wifi_result(
    iot_prov_session_t *session,
    const char *test_id,
    uint32_t now_ms,
    bool passed,
    iot_prov_error_t error_code,
    iot_prov_field_t error_field)
{
    (void)session;
    ++s_wifi_note_calls;
    record_note(test_id, now_ms, passed, error_code, error_field);
    return s_wifi_note_result;
}

iot_prov_error_t iot_prov_note_mqtt_result(
    iot_prov_session_t *session,
    const char *test_id,
    uint32_t now_ms,
    bool passed,
    iot_prov_error_t error_code,
    iot_prov_field_t error_field)
{
    (void)session;
    ++s_mqtt_note_calls;
    record_note(test_id, now_ms, passed, error_code, error_field);
    return s_mqtt_note_result;
}

static void test_now_ms_conversion(void)
{
    reset_wifi_stubs();
    s_timer_us = 12345678;
    CHECK(iot_provisioning_runtime_worker_now_ms() == 12345U);
}

static void test_secret_buffers_are_cleared(void)
{
    iot_prov_wifi_test_config_t wifi_test;
    iot_prov_mqtt_test_config_t mqtt_test;
    wifi_config_t driver_config;

    fill_bytes(&wifi_test, sizeof(wifi_test), 0xA5U);
    fill_bytes(&mqtt_test, sizeof(mqtt_test), 0x5AU);
    fill_bytes(&driver_config, sizeof(driver_config), 0xC3U);

    iot_provisioning_runtime_worker_clear_wifi_test_config(&wifi_test);
    iot_provisioning_runtime_worker_clear_mqtt_test_config(&mqtt_test);
    iot_provisioning_runtime_worker_clear_wifi_driver_config(&driver_config);
    iot_provisioning_runtime_worker_clear_wifi_test_config(NULL);
    iot_provisioning_runtime_worker_clear_mqtt_test_config(NULL);
    iot_provisioning_runtime_worker_clear_wifi_driver_config(NULL);

    CHECK(bytes_are_zero(&wifi_test, sizeof(wifi_test)));
    CHECK(bytes_are_zero(&mqtt_test, sizeof(mqtt_test)));
    CHECK(bytes_are_zero(&driver_config, sizeof(driver_config)));
}

static void test_wifi_failure_mapping(void)
{
    reset_runtime_stubs();
    reset_wifi_stubs();
    s_timer_us = 9000000;

    CHECK(iot_provisioning_runtime_worker_note_wifi_failure(
              "tmp-auth", IOT_PROV_ERR_WIFI_AUTH_FAILED));
    CHECK(s_wifi_note_calls == 1);
    CHECK(strcmp(s_last_test_id, "tmp-auth") == 0);
    CHECK(s_last_now_ms == 9000U);
    CHECK(!s_last_passed);
    CHECK(s_last_error == IOT_PROV_ERR_WIFI_AUTH_FAILED);
    CHECK(s_last_field == IOT_PROV_FIELD_WIFI_PASSWORD);

    CHECK(iot_provisioning_runtime_worker_note_wifi_failure(
              "tmp-assoc", IOT_PROV_ERR_WIFI_ASSOC_TIMEOUT));
    CHECK(s_last_field == IOT_PROV_FIELD_WIFI_SSID);

    CHECK(iot_provisioning_runtime_worker_note_wifi_failure(
              "tmp-other", IOT_PROV_ERR_INTERNAL));
    CHECK(s_last_field == IOT_PROV_FIELD_NONE);

    s_wifi_note_result = IOT_PROV_ERR_INVALID_STATE;
    CHECK(!iot_provisioning_runtime_worker_note_wifi_failure(
        "tmp-result", IOT_PROV_ERR_INTERNAL));

    s_adapter_available = false;
    CHECK(!iot_provisioning_runtime_worker_note_wifi_failure(
        "tmp-no-adapter", IOT_PROV_ERR_INTERNAL));

    s_adapter_available = true;
    s_lock_result = false;
    CHECK(!iot_provisioning_runtime_worker_note_wifi_failure(
        "tmp-no-lock", IOT_PROV_ERR_INTERNAL));
    CHECK(!iot_provisioning_runtime_worker_note_wifi_failure(
        NULL, IOT_PROV_ERR_INTERNAL));
}

static void test_mqtt_failure_mapping(void)
{
    reset_runtime_stubs();
    reset_wifi_stubs();
    s_timer_us = 7654000;

    CHECK(iot_provisioning_runtime_worker_note_mqtt_failure(
              "tmp-mqtt", IOT_PROV_ERR_MQTT_CONNECT_FAILED));
    CHECK(s_mqtt_note_calls == 1);
    CHECK(strcmp(s_last_test_id, "tmp-mqtt") == 0);
    CHECK(s_last_now_ms == 7654U);
    CHECK(s_last_error == IOT_PROV_ERR_MQTT_CONNECT_FAILED);
    CHECK(s_last_field == IOT_PROV_FIELD_MQTT_HOST);

    s_mqtt_note_result = IOT_PROV_ERR_INVALID_STATE;
    CHECK(!iot_provisioning_runtime_worker_note_mqtt_failure(
        "tmp-mqtt-result", IOT_PROV_ERR_MQTT_CONNECT_FAILED));
}

static void test_save_sta_config(void)
{
    iot_provisioning_runtime_worker_saved_sta_t saved;

    reset_wifi_stubs();
    memcpy(s_get_config.sta.ssid, "home", 5U);
    memset(&saved, 0xA5, sizeof(saved));

    iot_provisioning_runtime_worker_save_sta_config(&saved);
    CHECK(s_get_calls == 1);
    CHECK(saved.valid);
    CHECK(strcmp((const char *)saved.config.sta.ssid, "home") == 0);

    s_get_result = ESP_FAIL;
    iot_provisioning_runtime_worker_save_sta_config(&saved);
    CHECK(!saved.valid);
    CHECK(bytes_are_zero(&saved, sizeof(saved)));

    s_get_result = ESP_OK;
    memset(s_get_config.sta.ssid, 0, sizeof(s_get_config.sta.ssid));
    iot_provisioning_runtime_worker_save_sta_config(&saved);
    CHECK(!saved.valid);
    iot_provisioning_runtime_worker_save_sta_config(NULL);
}

static void test_restore_sta_config(void)
{
    iot_provisioning_runtime_worker_saved_sta_t saved;

    reset_wifi_stubs();
    memset(&saved, 0, sizeof(saved));
    saved.valid = true;
    memcpy(saved.config.sta.ssid, "home", 5U);
    memcpy(saved.config.sta.password, "secret", 7U);

    s_set_result = ESP_OK;
    iot_provisioning_runtime_worker_restore_sta_config(&saved);
    CHECK(s_disconnect_calls == 1);
    CHECK(s_set_calls == 1);
    CHECK(s_connect_calls == 1);
    CHECK(strcmp((const char *)s_set_config.sta.ssid, "home") == 0);
    CHECK(!saved.valid);
    CHECK(bytes_are_zero(&saved.config, sizeof(saved.config)));

    reset_wifi_stubs();
    memset(&saved, 0, sizeof(saved));
    saved.valid = true;
    memcpy(saved.config.sta.ssid, "home", 5U);
    s_set_result = ESP_FAIL;
    iot_provisioning_runtime_worker_restore_sta_config(&saved);
    CHECK(s_disconnect_calls == 1);
    CHECK(s_set_calls == 1);
    CHECK(s_connect_calls == 0);
    CHECK(!saved.valid);
    CHECK(bytes_are_zero(&saved.config, sizeof(saved.config)));

    reset_wifi_stubs();
    memset(&saved, 0, sizeof(saved));
    iot_provisioning_runtime_worker_restore_sta_config(&saved);
    CHECK(s_disconnect_calls == 1);
    CHECK(s_set_calls == 1);
    CHECK(s_set_config.sta.ssid[0] == 0U);
    CHECK(!saved.valid);
    iot_provisioning_runtime_worker_restore_sta_config(NULL);
}

int main(void)
{
    test_now_ms_conversion();
    test_secret_buffers_are_cleared();
    test_wifi_failure_mapping();
    test_mqtt_failure_mapping();
    test_save_sta_config();
    test_restore_sta_config();
    return s_failures == 0 ? 0 : 1;
}
