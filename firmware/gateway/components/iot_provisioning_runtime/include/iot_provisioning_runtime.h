/*
 * Canonical runtime owner for gateway SoftAP provisioning.
 *
 * This component owns provisioning hardware actions. The existing session,
 * HTTP adapter, command queue, owner, Wi-Fi event, phase, worker, and recovery
 * policy components remain hardware-independent.
 */

#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize the provisioning runtime without starting hardware. */
esp_err_t iot_provisioning_runtime_init(void);

/** Start provisioning. Returns ESP_ERR_INVALID_STATE before initialization. */
esp_err_t iot_provisioning_runtime_start(void);

/** Stop provisioning resources. Returns ESP_ERR_INVALID_STATE before init. */
esp_err_t iot_provisioning_runtime_stop(void);

#ifdef __cplusplus
}
#endif
