#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "esp_netif.h"
#include "iot_provisioning_http.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t iot_provisioning_runtime_http_start(
    const char *ap_ssid,
    const char *firmware_version,
    esp_netif_t *ap_netif,
    iot_http_test_enqueued_handler_t enqueue_handler,
    iot_http_cancel_handler_t cancel_handler,
    void *command_context,
    iot_http_commit_handler_t commit_handler,
    void *commit_context);

esp_err_t iot_provisioning_runtime_http_stop(void);

iot_http_adapter_t *iot_provisioning_runtime_http_adapter(void);

/** Recursive lock shared by the HTTP task and provisioning worker. */
bool iot_provisioning_runtime_http_lock(void);
void iot_provisioning_runtime_http_unlock(void);

#ifdef __cplusplus
}
#endif
