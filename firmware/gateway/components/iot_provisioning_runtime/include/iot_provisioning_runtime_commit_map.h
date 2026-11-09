#pragma once

#include "esp_err.h"
#include "iot_product_config.h"
#include "iot_provisioning_session.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t iot_provisioning_runtime_map_bundle(
    const iot_prov_bundle_t *bundle,
    iot_wifi_config_t *wifi,
    iot_mqtt_config_t *mqtt);

void iot_provisioning_runtime_clear_product_config(
    iot_wifi_config_t *wifi,
    iot_mqtt_config_t *mqtt);

#ifdef __cplusplus
}
#endif
