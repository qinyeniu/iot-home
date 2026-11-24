#include <stdio.h>

#include "fake_gpio.h"
#include "iot_actuator_relay.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

#define NODE_A_RELAY_GPIO GPIO_NUM_4

static iot_relay_handle_t make_relay(void)
{
    iot_relay_handle_t relay = NULL;
    const iot_relay_config_t config = {
        .gpio = NODE_A_RELAY_GPIO,
        .active_low = true,
    };

    fake_gpio_reset();
    CHECK(iot_relay_init(&config, &relay) == ESP_OK);
    return relay;
}

static void test_safe_default(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;
    iot_actuator_health_t health;

    CHECK(relay != NULL);
    CHECK(gpio_get_level(NODE_A_RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(!state.confirmed_on);
    CHECK(!state.confirmation_supported);
    CHECK(state.switch_count == 0U);
    CHECK(iot_relay_get_health(relay, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_active_low_set_and_state(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;
    iot_actuator_health_t health;
    iot_actuator_health_t baseline;

    CHECK(iot_relay_get_health(relay, &baseline) == ESP_OK);
    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(gpio_get_level(NODE_A_RELAY_GPIO) == 0);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(!state.confirmed_on);
    CHECK(state.switch_count == 1U);
    CHECK(iot_relay_get_health(relay, &health) == ESP_OK);
    CHECK(health.command_count == baseline.command_count + 1U);
    CHECK(health.accepted_count == baseline.accepted_count + 1U);

    CHECK(iot_relay_set(relay, false) == ESP_OK);
    CHECK(gpio_get_level(NODE_A_RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.switch_count == 2U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_gpio_error_is_not_accepted(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;
    iot_actuator_health_t health;

    fake_gpio_set_level_error(NODE_A_RELAY_GPIO, ESP_FAIL);
    CHECK(iot_relay_set(relay, true) == ESP_FAIL);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(!state.accepted_on);
    CHECK(!state.confirmed_on);
    CHECK(iot_relay_get_health(relay, &health) == ESP_OK);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_ACTUATOR_ERR_GPIO);
    CHECK(health.gpio_errors == 1U);
    CHECK(health.rejected_count == 1U);

    fake_gpio_set_level_error(NODE_A_RELAY_GPIO, 0);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_repeated_switching(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;

    for (uint32_t i = 0U; i < 20U; ++i) {
        bool on = (i % 2U) == 0U;
        CHECK(iot_relay_set(relay, on) == ESP_OK);
        CHECK(gpio_get_level(NODE_A_RELAY_GPIO) == (on ? 0 : 1));
    }
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.switch_count == 20U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

int main(void)
{
    test_safe_default();
    test_active_low_set_and_state();
    test_gpio_error_is_not_accepted();
    test_repeated_switching();

    if (s_failures != 0) {
        printf("%d node relay config checks failed\n", s_failures);
        return 1;
    }
    printf("all node relay config checks passed\n");
    return 0;
}
