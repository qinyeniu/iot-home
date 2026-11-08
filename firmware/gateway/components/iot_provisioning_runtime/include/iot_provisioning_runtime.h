/*
 * Canonical runtime owner for gateway SoftAP provisioning.
 *
 * This component owns provisioning hardware actions. The existing session,
 * HTTP adapter, command queue, owner, Wi-Fi event, phase, worker, and recovery
 * policy components remain hardware-independent.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_PROVISIONING_AP_SSID_CAPACITY 14U

/**
 * Generate the stable SoftAP SSID from the last two MAC bytes.
 *
 * The 6-byte MAC is intentionally reduced to four uppercase hex digits so the
 * SSID identifies the device without exposing the full hardware address.
 */
esp_err_t iot_provisioning_runtime_make_ap_ssid(
    const uint8_t mac[6],
    char *ssid,
    size_t capacity);

/** Initialize the provisioning runtime without starting hardware. */
esp_err_t iot_provisioning_runtime_init(void);

/** Start provisioning. Returns ESP_ERR_INVALID_STATE before initialization. */
esp_err_t iot_provisioning_runtime_start(void);

/** Stop provisioning resources. Returns ESP_ERR_INVALID_STATE before init. */
esp_err_t iot_provisioning_runtime_stop(void);

#ifdef __cplusplus
}
#endif
