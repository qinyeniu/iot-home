#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_wifi.h"
#include "iot_provisioning_session.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    wifi_config_t config;
    bool valid;
} iot_provisioning_runtime_worker_saved_sta_t;

uint32_t iot_provisioning_runtime_worker_now_ms(void);

void iot_provisioning_runtime_worker_clear_wifi_test_config(
    iot_prov_wifi_test_config_t *config);
void iot_provisioning_runtime_worker_clear_wifi_driver_config(
    wifi_config_t *config);
void iot_provisioning_runtime_worker_clear_mqtt_test_config(
    iot_prov_mqtt_test_config_t *config);

bool iot_provisioning_runtime_worker_note_wifi_failure(
    const char *test_id,
    iot_prov_error_t error);
bool iot_provisioning_runtime_worker_note_mqtt_failure(
    const char *test_id,
    iot_prov_error_t error);

void iot_provisioning_runtime_worker_save_sta_config(
    iot_provisioning_runtime_worker_saved_sta_t *saved);
void iot_provisioning_runtime_worker_restore_sta_config(
    iot_provisioning_runtime_worker_saved_sta_t *saved);

#ifdef __cplusplus
}
#endif
