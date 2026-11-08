#pragma once

#include "esp_err.h"
#include "esp_netif.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t iot_provisioning_runtime_http_start(
    const char *ap_ssid,
    const char *firmware_version,
    esp_netif_t *ap_netif);

esp_err_t iot_provisioning_runtime_http_stop(void);

#ifdef __cplusplus
}
#endif
