#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "iot_provisioning_command.h"
#include "iot_provisioning_wifi_owner.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Return true only when a queued command belongs to the current worker state.
 *
 * External START/CANCEL commands are allowed while normal recovery owns the
 * radio. Wi-Fi events and timer ticks additionally require the matching active
 * provisioning owner, test ID and generation.
 */
bool iot_provisioning_runtime_command_is_current(
    const iot_prov_command_t *command,
    const iot_wifi_owner_state_t *owner,
    const char *active_test_id,
    uint32_t active_generation);

#ifdef __cplusplus
}
#endif
