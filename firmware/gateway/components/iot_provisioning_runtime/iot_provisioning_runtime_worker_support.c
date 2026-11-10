#include "iot_provisioning_runtime_worker_support.h"

#include <stddef.h>
#include <string.h>

#include "esp_timer.h"
#include "esp_wifi.h"
#include "iot_provisioning_runtime_http.h"

static void secure_clear(void *buffer, size_t size)
{
    volatile unsigned char *p = (volatile unsigned char *)buffer;

    if (buffer == NULL) {
        return;
    }
    for (size_t i = 0U; i < size; ++i) {
        p[i] = 0U;
    }
}

uint32_t iot_provisioning_runtime_worker_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

void iot_provisioning_runtime_worker_clear_wifi_test_config(
    iot_prov_wifi_test_config_t *config)
{
    if (config != NULL) {
        secure_clear(config, sizeof(*config));
    }
}

void iot_provisioning_runtime_worker_clear_wifi_driver_config(
    wifi_config_t *config)
{
    if (config != NULL) {
        secure_clear(config, sizeof(*config));
    }
}

void iot_provisioning_runtime_worker_clear_mqtt_test_config(
    iot_prov_mqtt_test_config_t *config)
{
    if (config != NULL) {
        secure_clear(config, sizeof(*config));
    }
}

bool iot_provisioning_runtime_worker_note_wifi_failure(
    const char *test_id,
    iot_prov_error_t error)
{
    const uint32_t now_ms = iot_provisioning_runtime_worker_now_ms();
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    iot_prov_field_t field = IOT_PROV_FIELD_NONE;
    iot_prov_error_t result;

    if (adapter == NULL || test_id == NULL) {
        return false;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return false;
    }
    if (error == IOT_PROV_ERR_WIFI_AUTH_FAILED) {
        field = IOT_PROV_FIELD_WIFI_PASSWORD;
    } else if (error == IOT_PROV_ERR_WIFI_ASSOC_TIMEOUT) {
        field = IOT_PROV_FIELD_WIFI_SSID;
    }
    result = iot_prov_note_wifi_result(
        iot_http_adapter_session(adapter), test_id, now_ms, false, error,
        field);
    iot_provisioning_runtime_http_unlock();
    return result == IOT_PROV_OK;
}

bool iot_provisioning_runtime_worker_note_mqtt_failure(
    const char *test_id,
    iot_prov_error_t error)
{
    const uint32_t now_ms = iot_provisioning_runtime_worker_now_ms();
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    iot_prov_error_t result;

    if (adapter == NULL || test_id == NULL) {
        return false;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return false;
    }
    result = iot_prov_note_mqtt_result(
        iot_http_adapter_session(adapter), test_id, now_ms, false, error,
        IOT_PROV_FIELD_MQTT_HOST);
    iot_provisioning_runtime_http_unlock();
    return result == IOT_PROV_OK;
}

void iot_provisioning_runtime_worker_save_sta_config(
    iot_provisioning_runtime_worker_saved_sta_t *saved)
{
    if (saved == NULL) {
        return;
    }
    memset(saved, 0, sizeof(*saved));
    saved->valid =
        esp_wifi_get_config(WIFI_IF_STA, &saved->config) == ESP_OK &&
        saved->config.sta.ssid[0] != '\0';
}

void iot_provisioning_runtime_worker_restore_sta_config(
    iot_provisioning_runtime_worker_saved_sta_t *saved)
{
    if (saved == NULL) {
        return;
    }

    (void)esp_wifi_disconnect();
    if (saved->valid && saved->config.sta.ssid[0] != '\0') {
        if (esp_wifi_set_config(WIFI_IF_STA, &saved->config) == ESP_OK) {
            (void)esp_wifi_connect();
        }
    } else {
        wifi_config_t empty_config = {0};

        (void)esp_wifi_set_config(WIFI_IF_STA, &empty_config);
        iot_provisioning_runtime_worker_clear_wifi_driver_config(
            &empty_config);
    }

    iot_provisioning_runtime_worker_clear_wifi_driver_config(&saved->config);
    saved->valid = false;
}
