#include "iot_actuator_core.h"

#include <stddef.h>

void iot_actuator_health_reset(iot_actuator_health_t *health)
{
    if (health == NULL) {
        return;
    }
    *health = (iot_actuator_health_t){0};
    health->last_error = IOT_ACTUATOR_OK;
}

void iot_actuator_health_mark_initialized(iot_actuator_health_t *health)
{
    if (health == NULL) {
        return;
    }
    health->initialized = true;
    health->online = true;
    health->last_error = IOT_ACTUATOR_OK;
    health->consecutive_failures = 0U;
}

void iot_actuator_health_mark_deinitialized(iot_actuator_health_t *health)
{
    if (health == NULL) {
        return;
    }
    health->initialized = false;
    health->online = false;
}

void iot_actuator_health_on_command(iot_actuator_health_t *health)
{
    if (health == NULL) {
        return;
    }
    health->command_count++;
}

void iot_actuator_health_on_accept(iot_actuator_health_t *health,
                                   uint64_t now_us)
{
    if (health == NULL) {
        return;
    }
    health->accepted_count++;
    health->consecutive_failures = 0U;
    health->online = true;
    health->last_error = IOT_ACTUATOR_OK;
    health->last_accepted_us = now_us;
}

void iot_actuator_health_on_error(iot_actuator_health_t *health,
                                  iot_actuator_error_t error,
                                  uint64_t now_us)
{
    if (health == NULL) {
        return;
    }
    health->rejected_count++;
    health->consecutive_failures++;
    health->online = false;
    health->last_error = error;
    health->last_error_us = now_us;
    switch (error) {
    case IOT_ACTUATOR_ERR_GPIO:
        health->gpio_errors++;
        break;
    case IOT_ACTUATOR_ERR_TIMEOUT:
        health->timeout_errors++;
        break;
    case IOT_ACTUATOR_ERR_RANGE:
        health->range_errors++;
        break;
    default:
        break;
    }
}

void iot_actuator_command_state_reset(iot_actuator_command_state_t *state)
{
    if (state == NULL) {
        return;
    }
    *state = (iot_actuator_command_state_t){0};
}

void iot_actuator_command_state_set(iot_actuator_command_state_t *state,
                                    bool commanded, bool accepted,
                                    uint64_t now_us)
{
    if (state == NULL) {
        return;
    }
    state->commanded = commanded;
    state->accepted = accepted;
    state->confirmed = false;
    state->confirmation_supported = false;
    state->sequence++;
    state->last_command_us = now_us;
}

const char *iot_actuator_error_to_string(iot_actuator_error_t error)
{
    switch (error) {
    case IOT_ACTUATOR_OK:
        return "ok";
    case IOT_ACTUATOR_ERR_INVALID_ARG:
        return "invalid_arg";
    case IOT_ACTUATOR_ERR_NOT_INITIALIZED:
        return "not_initialized";
    case IOT_ACTUATOR_ERR_GPIO:
        return "gpio";
    case IOT_ACTUATOR_ERR_TIMEOUT:
        return "timeout";
    case IOT_ACTUATOR_ERR_RANGE:
        return "range";
    case IOT_ACTUATOR_ERR_UNSUPPORTED:
        return "unsupported";
    case IOT_ACTUATOR_ERR_INTERNAL:
        return "internal";
    default:
        return "unknown";
    }
}
