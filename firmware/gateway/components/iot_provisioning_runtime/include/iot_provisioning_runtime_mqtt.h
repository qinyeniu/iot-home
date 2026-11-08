#pragma once

#include "esp_err.h"
#include "iot_provisioning_command.h"
#include "iot_provisioning_session.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*iot_provisioning_runtime_mqtt_event_cb_t)(
    iot_prov_mqtt_event_t event,
    void *context);

esp_err_t iot_provisioning_runtime_mqtt_start(
    const iot_prov_mqtt_test_config_t *config,
    iot_provisioning_runtime_mqtt_event_cb_t event_cb,
    void *context);

esp_err_t iot_provisioning_runtime_mqtt_stop(void);

#ifdef __cplusplus
}
#endif
