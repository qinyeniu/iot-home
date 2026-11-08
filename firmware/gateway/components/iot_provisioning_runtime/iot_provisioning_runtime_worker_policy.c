#include "iot_provisioning_runtime_worker_policy.h"

#include <stddef.h>

bool iot_provisioning_runtime_command_is_current(
    const iot_prov_command_t *command,
    const iot_wifi_owner_state_t *owner,
    const char *active_test_id,
    uint32_t active_generation)
{
    if (command == NULL || owner == NULL ||
        iot_prov_command_is_stale(command, active_test_id,
                                   active_generation)) {
        return false;
    }

    switch (command->type) {
    case IOT_PROV_COMMAND_START_TEST:
        return iot_wifi_owner_normal_recovery_allowed(owner);

    case IOT_PROV_COMMAND_CANCEL_TEST:
        return true;

    case IOT_PROV_COMMAND_WIFI_EVENT:
    case IOT_PROV_COMMAND_MQTT_EVENT:
        return iot_wifi_owner_event_is_current(
            owner, command->test_id, command->owner_generation);

    case IOT_PROV_COMMAND_TIMER_TICK:
        return iot_wifi_owner_is_provision(owner) &&
               owner->provision_generation == command->owner_generation;
    }
    return false;
}
