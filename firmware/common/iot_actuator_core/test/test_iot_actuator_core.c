#include <stdio.h>
#include <string.h>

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

static void test_snapshot_json(void)
{
    iot_actuator_snapshot_t snapshot = {0};
    char json[640];

    snapshot.sequence = 7U;
    snapshot.timestamp_us = 1234567U;

    snapshot.relay.available = true;
    snapshot.relay.commanded_on = true;
    snapshot.relay.accepted_on = true;
    snapshot.relay.confirmed_on = false;
    snapshot.relay.confirmation_supported = false;
    snapshot.relay.switch_count = 3U;
    snapshot.relay.sequence = 9U;

    snapshot.buzzer.available = true;
    snapshot.buzzer.commanded_on = false;
    snapshot.buzzer.accepted_on = true;
    snapshot.buzzer.confirmed_on = false;
    snapshot.buzzer.confirmation_supported = false;
    snapshot.buzzer.remaining_ms = 0U;
    snapshot.buzzer.auto_off_count = 2U;
    snapshot.buzzer.sequence = 4U;

    snapshot.fan.available = true;
    snapshot.fan.commanded_mode = 1U;
    snapshot.fan.active_mode = 1U;
    snapshot.fan.pending = false;
    snapshot.fan.accepted = true;
    snapshot.fan.confirmed = false;
    snapshot.fan.confirmation_supported = false;
    snapshot.fan.transition_count = 5U;
    snapshot.fan.sequence = 8U;

    snapshot.servo.available = true;
    snapshot.servo.commanded_pulse_us = 1500U;
    snapshot.servo.applied_pulse_us = 1500U;
    snapshot.servo.safe_pulse_us = 1500U;
    snapshot.servo.accepted = true;
    snapshot.servo.confirmed = false;
    snapshot.servo.confirmation_supported = false;
    snapshot.servo.move_count = 6U;
    snapshot.servo.sequence = 10U;

    snapshot.ws2812.available = true;
    snapshot.ws2812.commanded_rgb = 0x112233U;
    snapshot.ws2812.applied_rgb = 0x112233U;
    snapshot.ws2812.accepted = true;
    snapshot.ws2812.confirmed = false;
    snapshot.ws2812.confirmation_supported = false;
    snapshot.ws2812.frame_count = 7U;
    snapshot.ws2812.sequence = 11U;

    CHECK(iot_actuator_snapshot_format_json(&snapshot, json, sizeof(json)));
    CHECK(strcmp(
              json,
              "{\"v\":1,\"seq\":7,\"up_ms\":1234,"
              "\"relay\":{\"ok\":1,\"cmd\":1,\"acc\":1,\"conf\":0,"
              "\"sup\":0,\"sw\":3,\"seq\":9},"
              "\"buzzer\":{\"ok\":1,\"cmd\":0,\"acc\":1,\"conf\":0,"
              "\"sup\":0,\"rem_ms\":0,\"auto\":2,\"seq\":4},"
              "\"fan\":{\"ok\":1,\"cmd\":1,\"act\":1,\"pend\":0,"
              "\"acc\":1,\"conf\":0,\"sup\":0,\"trans\":5,\"seq\":8},"
              "\"servo\":{\"ok\":1,\"cmd_us\":1500,\"applied_us\":1500,"
              "\"safe_us\":1500,\"acc\":1,\"conf\":0,\"sup\":0,"
              "\"moves\":6,\"seq\":10},"
              "\"ws2812\":{\"ok\":1,\"cmd\":1122867,\"applied\":1122867,"
              "\"acc\":1,\"conf\":0,\"sup\":0,\"frames\":7,\"seq\":11}}") == 0);

    snapshot.relay.available = false;
    snapshot.relay.commanded_on = false;
    snapshot.relay.accepted_on = false;
    snapshot.relay.switch_count = 0U;
    snapshot.relay.sequence = 0U;
    CHECK(iot_actuator_snapshot_format_json(&snapshot, json, sizeof(json)));
    CHECK(strstr(json,
                 "\"relay\":{\"ok\":0,\"cmd\":0,\"acc\":0,\"conf\":0,"
                 "\"sup\":0,\"sw\":0,\"seq\":0}") != NULL);

    size_t needed = strlen(json) + 1U;
    CHECK(iot_actuator_snapshot_format_json(&snapshot, json, needed));
    CHECK(iot_actuator_snapshot_format_json(&snapshot, json, needed - 1U) ==
          false);
    CHECK(json[0] == '\0');
    CHECK(iot_actuator_snapshot_format_json(&snapshot, json, 0U) == false);
    CHECK(iot_actuator_snapshot_format_json(&snapshot, NULL, sizeof(json)) ==
          false);
    CHECK(iot_actuator_snapshot_format_json(NULL, json, sizeof(json)) == false);
}

int main(void)
{
    test_health_lifecycle();
    test_command_state();
    test_null_safety();
    test_error_strings();
    test_snapshot_json();

    if (s_failures != 0) {
        printf("%d actuator core checks failed\n", s_failures);
        return 1;
    }
    printf("all actuator core tests passed\n");
    return 0;
}
