#include "iot_actuator_core.h"

#include <stddef.h>
#include <stdio.h>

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

bool iot_actuator_snapshot_format_json(const iot_actuator_snapshot_t *snapshot,
                                       char *out, size_t out_size)
{
    if (out == NULL || out_size == 0U) {
        return false;
    }
    out[0] = '\0';
    if (snapshot == NULL) {
        return false;
    }

    int written = snprintf(
        out, out_size,
        "{\"v\":1,\"seq\":%lu,\"up_ms\":%llu,"
        "\"relay\":{\"ok\":%u,\"cmd\":%u,\"acc\":%u,\"conf\":%u,"
        "\"sup\":%u,\"sw\":%lu,\"seq\":%lu},"
        "\"buzzer\":{\"ok\":%u,\"cmd\":%u,\"acc\":%u,\"conf\":%u,"
        "\"sup\":%u,\"rem_ms\":%lu,\"auto\":%lu,\"seq\":%lu},"
        "\"fan\":{\"ok\":%u,\"cmd\":%u,\"act\":%u,\"pend\":%u,"
        "\"acc\":%u,\"conf\":%u,\"sup\":%u,\"trans\":%lu,\"seq\":%lu},"
        "\"servo\":{\"ok\":%u,\"cmd_us\":%u,\"applied_us\":%u,"
        "\"safe_us\":%u,\"acc\":%u,\"conf\":%u,\"sup\":%u,"
        "\"moves\":%lu,\"seq\":%lu},"
        "\"ws2812\":{\"ok\":%u,\"cmd\":%lu,\"applied\":%lu,"
        "\"acc\":%u,\"conf\":%u,\"sup\":%u,\"frames\":%lu,\"seq\":%lu}}",
        (unsigned long)snapshot->sequence,
        (unsigned long long)(snapshot->timestamp_us / 1000U),
        (unsigned)snapshot->relay.available,
        (unsigned)snapshot->relay.commanded_on,
        (unsigned)snapshot->relay.accepted_on,
        (unsigned)snapshot->relay.confirmed_on,
        (unsigned)snapshot->relay.confirmation_supported,
        (unsigned long)snapshot->relay.switch_count,
        (unsigned long)snapshot->relay.sequence,
        (unsigned)snapshot->buzzer.available,
        (unsigned)snapshot->buzzer.commanded_on,
        (unsigned)snapshot->buzzer.accepted_on,
        (unsigned)snapshot->buzzer.confirmed_on,
        (unsigned)snapshot->buzzer.confirmation_supported,
        (unsigned long)snapshot->buzzer.remaining_ms,
        (unsigned long)snapshot->buzzer.auto_off_count,
        (unsigned long)snapshot->buzzer.sequence,
        (unsigned)snapshot->fan.available,
        (unsigned)snapshot->fan.commanded_mode,
        (unsigned)snapshot->fan.active_mode,
        (unsigned)snapshot->fan.pending,
        (unsigned)snapshot->fan.accepted,
        (unsigned)snapshot->fan.confirmed,
        (unsigned)snapshot->fan.confirmation_supported,
        (unsigned long)snapshot->fan.transition_count,
        (unsigned long)snapshot->fan.sequence,
        (unsigned)snapshot->servo.available,
        (unsigned)snapshot->servo.commanded_pulse_us,
        (unsigned)snapshot->servo.applied_pulse_us,
        (unsigned)snapshot->servo.safe_pulse_us,
        (unsigned)snapshot->servo.accepted,
        (unsigned)snapshot->servo.confirmed,
        (unsigned)snapshot->servo.confirmation_supported,
        (unsigned long)snapshot->servo.move_count,
        (unsigned long)snapshot->servo.sequence,
        (unsigned)snapshot->ws2812.available,
        (unsigned long)snapshot->ws2812.commanded_rgb,
        (unsigned long)snapshot->ws2812.applied_rgb,
        (unsigned)snapshot->ws2812.accepted,
        (unsigned)snapshot->ws2812.confirmed,
        (unsigned)snapshot->ws2812.confirmation_supported,
        (unsigned long)snapshot->ws2812.frame_count,
        (unsigned long)snapshot->ws2812.sequence);
    if (written < 0 || (size_t)written >= out_size) {
        out[0] = '\0';
        return false;
    }
    return true;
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
