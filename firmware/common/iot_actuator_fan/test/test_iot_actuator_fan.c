#include <stdio.h>

#include "esp_timer.h"
#include "fake_gpio.h"
#include "iot_actuator_fan.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

#define FAN_INA GPIO_NUM_6
#define FAN_INB GPIO_NUM_7

static iot_fan_handle_t make_fan(bool active_low, uint32_t dead_time_ms)
{
    iot_fan_handle_t fan = NULL;
    iot_fan_config_t config = {
        .ina_gpio = FAN_INA,
        .inb_gpio = FAN_INB,
        .active_low = active_low,
        .dead_time_ms = dead_time_ms,
    };

    fake_gpio_reset();
    fake_esp_timer_reset();
    CHECK(iot_fan_init(&config, &fan) == ESP_OK);
    return fan;
}

static bool fan_is_stopped(void)
{
    return gpio_get_level(FAN_INA) == 1 && gpio_get_level(FAN_INB) == 1;
}

static void test_init_validation(void)
{
    iot_fan_handle_t fan = (iot_fan_handle_t)1;
    iot_fan_config_t config = {
        .ina_gpio = FAN_INA,
        .inb_gpio = FAN_INB,
        .active_low = true,
        .dead_time_ms = 50U,
    };

    CHECK(iot_fan_init(NULL, &fan) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_init(&config, NULL) == ESP_ERR_INVALID_ARG);
    config.inb_gpio = FAN_INA;
    CHECK(iot_fan_init(&config, &fan) == ESP_ERR_INVALID_ARG);
    config.inb_gpio = FAN_INB;
    config.ina_gpio = GPIO_NUM_NC;
    CHECK(iot_fan_init(&config, &fan) == ESP_ERR_INVALID_ARG);
    config.ina_gpio = FAN_INA;
    config.dead_time_ms = IOT_FAN_DEAD_TIME_MS_LIMIT + 1U;
    CHECK(iot_fan_init(&config, &fan) == ESP_ERR_INVALID_ARG);
}

static void test_init_stops_fan(void)
{
    iot_fan_handle_t fan = make_fan(true, 0U);
    iot_fan_state_t state;

    CHECK(fan_is_stopped());
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.active_mode == IOT_FAN_MODE_STOP);
    CHECK(state.commanded_mode == IOT_FAN_MODE_STOP);
    CHECK(!state.pending);
    CHECK(state.accepted);
    CHECK(!state.confirmed);
    CHECK(!state.confirmation_supported);
    CHECK(state.transition_count == 0U);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_forward_and_reverse_from_stop(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(gpio_get_level(FAN_INA) == 0);
    CHECK(gpio_get_level(FAN_INB) == 1);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.active_mode == IOT_FAN_MODE_FORWARD);
    CHECK(!state.pending);

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_STOP) == ESP_OK);
    CHECK(fan_is_stopped());
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
    CHECK(gpio_get_level(FAN_INA) == 1);
    CHECK(gpio_get_level(FAN_INB) == 0);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_direction_change_uses_dead_time(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.active_mode == IOT_FAN_MODE_STOP);
    CHECK(state.commanded_mode == IOT_FAN_MODE_REVERSE);
    CHECK(state.pending);
    CHECK(state.accepted);
    CHECK(fan_is_stopped());
    CHECK(state.transition_count == 2U);

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.active_mode == IOT_FAN_MODE_STOP);
    CHECK(state.commanded_mode == IOT_FAN_MODE_REVERSE);
    CHECK(state.pending);
    CHECK(state.accepted);
    CHECK(state.transition_count == 2U);

    CHECK(iot_fan_tick(fan) == ESP_OK);
    CHECK(fan_is_stopped());

    fake_esp_timer_advance(60000);
    CHECK(iot_fan_tick(fan) == ESP_OK);
    CHECK(gpio_get_level(FAN_INA) == 1);
    CHECK(gpio_get_level(FAN_INB) == 0);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.active_mode == IOT_FAN_MODE_REVERSE);
    CHECK(!state.pending);
    CHECK(state.transition_count == 3U);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_stop_cancels_pending(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_STOP) == ESP_OK);
    CHECK(fan_is_stopped());
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(!state.pending);
    CHECK(state.commanded_mode == IOT_FAN_MODE_STOP);
    fake_esp_timer_advance(100000);
    CHECK(iot_fan_tick(fan) == ESP_OK);
    CHECK(fan_is_stopped());
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_invalid_mode_and_idempotent(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;
    iot_actuator_health_t health;

    CHECK(iot_fan_set_mode(fan, (iot_fan_mode_t)9) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_get_health(fan, &health) == ESP_OK);
    CHECK(health.range_errors == 1U);

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.transition_count == 1U);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_gpio_errors_and_retry(void)
{
    iot_fan_handle_t fan = NULL;
    iot_fan_config_t config = {
        .ina_gpio = FAN_INA,
        .inb_gpio = FAN_INB,
        .active_low = true,
        .dead_time_ms = 50U,
    };
    iot_fan_state_t state;
    iot_actuator_health_t health;

    fake_gpio_reset();
    fake_gpio_set_config_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_fan_init(&config, &fan) == ESP_ERR_INVALID_STATE);
    CHECK(fan == NULL);

    fake_gpio_reset();
    fake_gpio_set_level_error(FAN_INA, ESP_FAIL);
    CHECK(iot_fan_init(&config, &fan) == ESP_FAIL);
    CHECK(fan == NULL);

    fan = make_fan(true, 50U);
    fake_gpio_set_level_error_once(FAN_INB, ESP_FAIL);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) != ESP_OK);
    CHECK(fan_is_stopped());
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(!state.pending);
    CHECK(!state.accepted);

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    fake_gpio_set_level_error(FAN_INB, ESP_FAIL);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) != ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(!state.pending);
    CHECK(!state.accepted);
    CHECK(iot_fan_get_health(fan, &health) == ESP_OK);
    CHECK(health.gpio_errors > 0U);

    fake_gpio_set_level_error(FAN_INB, 0);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.pending);
    fake_esp_timer_advance(60000);
    CHECK(iot_fan_tick(fan) == ESP_OK);
    CHECK(gpio_get_level(FAN_INB) == 0);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_pending_tick_gpio_error_retries(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
    fake_gpio_set_level_error_once(FAN_INB, ESP_FAIL);
    fake_esp_timer_advance(60000);
    CHECK(iot_fan_tick(fan) != ESP_OK);
    CHECK(fan_is_stopped());
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.pending);
    CHECK(!state.accepted);
    CHECK(state.active_mode == IOT_FAN_MODE_STOP);

    fake_esp_timer_advance(60000);
    CHECK(iot_fan_tick(fan) == ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(!state.pending);
    CHECK(state.accepted);
    CHECK(state.active_mode == IOT_FAN_MODE_REVERSE);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_init_ignores_stale_input_readback(void)
{
    iot_fan_handle_t fan = NULL;
    iot_fan_config_t config = {
        .ina_gpio = FAN_INA,
        .inb_gpio = FAN_INB,
        .active_low = true,
        .dead_time_ms = 50U,
    };

    /*
     * ESP32-C6 输出模式不保证 gpio_get_level() 反映输出锁存值。
     * 安全 STOP 写入不能因为输入回读不一致而让初始化失败。
     */
    fake_gpio_reset();
    fake_esp_timer_reset();
    fake_gpio_set_readback(FAN_INB, 0);
    CHECK(iot_fan_init(&config, &fan) == ESP_OK);
    fake_gpio_clear_readback(FAN_INB);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_set_does_not_use_input_readback_as_confirmation(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;

    fake_gpio_set_readback(FAN_INB, 0);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.accepted);
    CHECK(!state.confirmed);
    CHECK(state.active_mode == IOT_FAN_MODE_FORWARD);
    fake_gpio_clear_readback(FAN_INB);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_active_high_mapping(void)
{
    iot_fan_handle_t fan = make_fan(false, 50U);

    CHECK(gpio_get_level(FAN_INA) == 0);
    CHECK(gpio_get_level(FAN_INB) == 0);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    CHECK(gpio_get_level(FAN_INA) == 1);
    CHECK(gpio_get_level(FAN_INB) == 0);
    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_STOP) == ESP_OK);
    CHECK(gpio_get_level(FAN_INA) == 0);
    CHECK(gpio_get_level(FAN_INB) == 0);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_deinit_failure_retries(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);

    CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
    fake_gpio_set_reset_error(ESP_FAIL);
    CHECK(iot_fan_deinit(fan) == ESP_FAIL);
    CHECK(fan_is_stopped());
    fake_gpio_set_reset_error(0);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

static void test_null_and_mode_strings(void)
{
    iot_fan_state_t state;
    iot_actuator_health_t health;

    CHECK(iot_fan_set_mode(NULL, IOT_FAN_MODE_STOP) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_tick(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_get_state(NULL, &state) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_get_state(NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_deinit(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_fan_mode_to_string(IOT_FAN_MODE_STOP) != NULL);
    CHECK(iot_fan_mode_to_string(IOT_FAN_MODE_FORWARD) != NULL);
    CHECK(iot_fan_mode_to_string(IOT_FAN_MODE_REVERSE) != NULL);
    CHECK(iot_fan_mode_to_string((iot_fan_mode_t)9) != NULL);
}

static void test_100_cycles(void)
{
    iot_fan_handle_t fan = make_fan(true, 50U);
    iot_fan_state_t state;

    for (uint32_t i = 0; i < 100U; ++i) {
        CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_FORWARD) == ESP_OK);
        fake_esp_timer_advance(10000);
        CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_STOP) == ESP_OK);
        CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_REVERSE) == ESP_OK);
        fake_esp_timer_advance(60000);
        CHECK(iot_fan_tick(fan) == ESP_OK);
        CHECK(iot_fan_set_mode(fan, IOT_FAN_MODE_STOP) == ESP_OK);
    }
    CHECK(iot_fan_get_state(fan, &state) == ESP_OK);
    CHECK(state.active_mode == IOT_FAN_MODE_STOP);
    CHECK(state.transition_count == 400U);
    CHECK(iot_fan_deinit(fan) == ESP_OK);
}

int main(void)
{
    test_init_validation();
    test_init_stops_fan();
    test_forward_and_reverse_from_stop();
    test_direction_change_uses_dead_time();
    test_stop_cancels_pending();
    test_invalid_mode_and_idempotent();
    test_gpio_errors_and_retry();
    test_pending_tick_gpio_error_retries();
    test_init_ignores_stale_input_readback();
    test_set_does_not_use_input_readback_as_confirmation();
    test_active_high_mapping();
    test_deinit_failure_retries();
    test_null_and_mode_strings();
    test_100_cycles();

    if (s_failures != 0) {
        printf("%d fan checks failed\n", s_failures);
        return 1;
    }
    printf("all fan tests passed\n");
    return 0;
}
