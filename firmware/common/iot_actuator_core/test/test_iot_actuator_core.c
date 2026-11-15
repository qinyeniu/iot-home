#include <stdio.h>

#include "iot_actuator_core.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static void test_health_lifecycle(void)
{
    iot_actuator_health_t health;

    iot_actuator_health_reset(&health);
    CHECK(!health.initialized);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_ACTUATOR_OK);
    CHECK(health.command_count == 0U);

    iot_actuator_health_mark_initialized(&health);
    CHECK(health.initialized);
    CHECK(health.online);

    iot_actuator_health_on_command(&health);
    CHECK(health.command_count == 1U);
    iot_actuator_health_on_accept(&health, 1234U);
    CHECK(health.accepted_count == 1U);
    CHECK(health.last_accepted_us == 1234U);
    CHECK(health.online);

    iot_actuator_health_on_error(&health, IOT_ACTUATOR_ERR_GPIO, 5678U);
    CHECK(!health.online);
    CHECK(health.consecutive_failures == 1U);
    CHECK(health.rejected_count == 1U);
    CHECK(health.gpio_errors == 1U);
    CHECK(health.last_error == IOT_ACTUATOR_ERR_GPIO);
    CHECK(health.last_error_us == 5678U);

    iot_actuator_health_on_error(&health, IOT_ACTUATOR_ERR_TIMEOUT, 6000U);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.consecutive_failures == 2U);

    iot_actuator_health_on_error(&health, IOT_ACTUATOR_ERR_RANGE, 7000U);
    CHECK(health.range_errors == 1U);

    iot_actuator_health_on_error(&health, IOT_ACTUATOR_ERR_INTERNAL, 8000U);
    CHECK(health.consecutive_failures == 4U);

    iot_actuator_health_on_accept(&health, 9000U);
    CHECK(health.consecutive_failures == 0U);
    CHECK(health.last_error == IOT_ACTUATOR_OK);

    iot_actuator_health_mark_deinitialized(&health);
    CHECK(!health.initialized);
    CHECK(!health.online);
}

static void test_command_state(void)
{
    iot_actuator_command_state_t state;

    iot_actuator_command_state_reset(&state);
    CHECK(state.sequence == 0U);
    CHECK(!state.commanded);
    CHECK(!state.confirmed);
    CHECK(!state.confirmation_supported);

    iot_actuator_command_state_set(&state, true, true, 100U);
    CHECK(state.sequence == 1U);
    CHECK(state.commanded);
    CHECK(state.accepted);
    CHECK(!state.confirmed);
    CHECK(!state.confirmation_supported);
    CHECK(state.last_command_us == 100U);

    iot_actuator_command_state_set(&state, false, false, 200U);
    CHECK(state.sequence == 2U);
    CHECK(!state.commanded);
    CHECK(!state.accepted);
    CHECK(state.last_command_us == 200U);
}

static void test_null_safety(void)
{
    iot_actuator_health_reset(NULL);
    iot_actuator_health_mark_initialized(NULL);
    iot_actuator_health_mark_deinitialized(NULL);
    iot_actuator_health_on_command(NULL);
    iot_actuator_health_on_accept(NULL, 1U);
    iot_actuator_health_on_error(NULL, IOT_ACTUATOR_ERR_GPIO, 1U);
    iot_actuator_command_state_reset(NULL);
    iot_actuator_command_state_set(NULL, true, true, 1U);
    CHECK(true);
}

static void test_error_strings(void)
{
    CHECK(iot_actuator_error_to_string(IOT_ACTUATOR_OK) != NULL);
    CHECK(iot_actuator_error_to_string(
              IOT_ACTUATOR_ERR_INVALID_ARG) != NULL);
    CHECK(iot_actuator_error_to_string(
              IOT_ACTUATOR_ERR_NOT_INITIALIZED) != NULL);
    CHECK(iot_actuator_error_to_string(IOT_ACTUATOR_ERR_GPIO) != NULL);
    CHECK(iot_actuator_error_to_string(IOT_ACTUATOR_ERR_TIMEOUT) != NULL);
    CHECK(iot_actuator_error_to_string(IOT_ACTUATOR_ERR_RANGE) != NULL);
    CHECK(iot_actuator_error_to_string(
              IOT_ACTUATOR_ERR_UNSUPPORTED) != NULL);
    CHECK(iot_actuator_error_to_string(IOT_ACTUATOR_ERR_INTERNAL) != NULL);
    CHECK(iot_actuator_error_to_string((iot_actuator_error_t)99) != NULL);
}

int main(void)
{
    test_health_lifecycle();
    test_command_state();
    test_null_safety();
    test_error_strings();

    if (s_failures != 0) {
        printf("%d actuator core checks failed\n", s_failures);
        return 1;
    }
    printf("all actuator core tests passed\n");
    return 0;
}
