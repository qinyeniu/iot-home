#include <stdio.h>

#include "esp_timer.h"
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

#define RELAY_GPIO GPIO_NUM_4

static iot_relay_handle_t make_relay(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    fake_gpio_reset();
    CHECK(iot_relay_init(&config, &relay) == ESP_OK);
    return relay;
}

static iot_relay_handle_t make_relay_with_max_on(uint32_t max_on_ms)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
        .max_on_ms = max_on_ms,
    };

    fake_gpio_reset();
    fake_esp_timer_reset();
    CHECK(iot_relay_init(&config, &relay) == ESP_OK);
    return relay;
}

static void test_init_rejects_invalid_args(void)
{
    iot_relay_handle_t relay = (iot_relay_handle_t)1;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    CHECK(iot_relay_init(NULL, &relay) == ESP_ERR_INVALID_ARG);
    CHECK(iot_relay_init(&config, NULL) == ESP_ERR_INVALID_ARG);
    config.gpio = GPIO_NUM_NC;
    CHECK(iot_relay_init(&config, &relay) == ESP_ERR_INVALID_ARG);
}

static void test_init_reports_config_error(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    fake_gpio_reset();
    fake_gpio_set_config_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_relay_init(&config, &relay) == ESP_ERR_INVALID_STATE);
    CHECK(relay == NULL);
}

static void test_init_reports_safe_off_error(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    fake_gpio_reset();
    fake_gpio_set_level_error(RELAY_GPIO, ESP_FAIL);
    CHECK(iot_relay_init(&config, &relay) == ESP_FAIL);
    CHECK(relay == NULL);
}

static void test_init_defaults_to_off(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;

    CHECK(relay != NULL);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(!state.confirmed_on);
    CHECK(!state.confirmation_supported);
    CHECK(state.switch_count == 0U);
    CHECK(state.sequence == 1U);
    CHECK(state.gpio_level == 1);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_init_preloads_off_before_enabling_output(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    /*
     * 低电平有效的继电器在引脚刚被配置为输出时默认是 0，也就是吸合。
     * 必须在 gpio_config() 之前预置安全电平，避免启动瞬间打一下继电器。
     */
    fake_gpio_reset();
    CHECK(iot_relay_init(&config, &relay) == ESP_OK);
    CHECK(relay != NULL);
    CHECK(fake_gpio_config_count() == 1);
    CHECK(fake_gpio_level_at_config(RELAY_GPIO) == 1);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_init_does_not_enable_output_if_preload_fails(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    /* 无法预置安全电平时宁可不使能输出，也不冒险吸合继电器。 */
    fake_gpio_reset();
    fake_gpio_set_level_error_once(RELAY_GPIO, ESP_FAIL);
    CHECK(iot_relay_init(&config, &relay) == ESP_FAIL);
    CHECK(relay == NULL);
    CHECK(fake_gpio_config_count() == 0);
}

static void test_init_reports_post_config_off_error(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };

    /* 预置成功、输出已使能，但随后的安全 OFF 写入失败。 */
    fake_gpio_reset();
    fake_gpio_set_level_error_nth(RELAY_GPIO, 2, ESP_FAIL);
    CHECK(iot_relay_init(&config, &relay) == ESP_FAIL);
    CHECK(relay == NULL);
    CHECK(fake_gpio_config_count() == 1);
}

static void test_set_on_off_and_idempotent(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 0);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.switch_count == 1U);

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.switch_count == 1U);

    CHECK(iot_relay_set(relay, false) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.switch_count == 2U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_set_reports_gpio_write_error(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;
    iot_actuator_health_t health;

    fake_gpio_set_level_error(RELAY_GPIO, ESP_FAIL);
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

    fake_gpio_set_level_error(RELAY_GPIO, 0);
    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(iot_relay_get_health(relay, &health) == ESP_OK);
    CHECK(health.online);
    CHECK(health.last_error == IOT_ACTUATOR_OK);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_set_does_not_use_input_readback_as_confirmation(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;

    /*
     * ESP32-C6 的输出模式不保证 gpio_get_level() 能反映输出锁存值。
     * 驱动只把 gpio_set_level() 成功视为 accepted；该输入值不能作为
     * 继电器物理确认，也不能阻断安全写入。
     */
    fake_gpio_set_readback(RELAY_GPIO, 1);
    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(!state.confirmed_on);
    fake_gpio_clear_readback(RELAY_GPIO);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_active_high_mapping(void)
{
    iot_relay_handle_t relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = false,
    };
    iot_relay_state_t state;

    fake_gpio_reset();
    CHECK(iot_relay_init(&config, &relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 0);
    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_deinit_turns_off_and_retries(void)
{
    iot_relay_handle_t relay = make_relay();

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    fake_gpio_set_reset_error(ESP_FAIL);
    CHECK(iot_relay_deinit(relay) == ESP_FAIL);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);

    fake_gpio_set_reset_error(0);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_deinit_reports_off_failure(void)
{
    iot_relay_handle_t relay = make_relay();

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    fake_gpio_set_level_error(RELAY_GPIO, ESP_FAIL);
    CHECK(iot_relay_deinit(relay) == ESP_FAIL);
    CHECK(gpio_get_level(RELAY_GPIO) == 0);

    fake_gpio_set_level_error(RELAY_GPIO, 0);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
}

static void test_null_accessors(void)
{
    iot_relay_state_t state;
    iot_actuator_health_t health;

    CHECK(iot_relay_set(NULL, true) == ESP_ERR_INVALID_ARG);
    CHECK(iot_relay_get_state(NULL, &state) == ESP_ERR_INVALID_ARG);
    CHECK(iot_relay_get_state(NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_relay_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_relay_get_health(NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_relay_deinit(NULL) == ESP_ERR_INVALID_ARG);
}

static void test_500_switch_cycles(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;

    for (uint32_t i = 0; i < 500U; ++i) {
        bool on = (i % 2U) == 0U;
        CHECK(iot_relay_set(relay, on) == ESP_OK);
        CHECK(gpio_get_level(RELAY_GPIO) == (on ? 0 : 1));
    }
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.switch_count == 500U);
    CHECK(state.sequence == 501U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_max_on_default_and_limit(void)
{
    iot_relay_handle_t relay = make_relay();
    iot_relay_state_t state;

    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.max_on_ms == IOT_RELAY_MAX_ON_MS_DEFAULT);
    CHECK(iot_relay_deinit(relay) == ESP_OK);

    relay = NULL;
    iot_relay_config_t config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
        .max_on_ms = IOT_RELAY_MAX_ON_MS_LIMIT + 1U,
    };
    CHECK(iot_relay_init(&config, &relay) == ESP_ERR_INVALID_ARG);
    CHECK(relay == NULL);
}

static void test_max_on_auto_off_at_deadline(void)
{
    iot_relay_handle_t relay = make_relay_with_max_on(1000U);
    iot_relay_state_t state;

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 0);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.remaining_ms > 0U);
    CHECK(state.remaining_ms <= 1000U);

    fake_esp_timer_advance(900000);
    CHECK(iot_relay_tick(relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 0);

    fake_esp_timer_advance(100000);
    CHECK(iot_relay_tick(relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(!state.confirmed_on);
    CHECK(state.auto_off_count == 1U);
    CHECK(state.remaining_ms == 0U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_repeated_on_does_not_extend_max_on(void)
{
    iot_relay_handle_t relay = make_relay_with_max_on(1000U);
    iot_relay_state_t state;

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    fake_esp_timer_advance(600000);
    CHECK(iot_relay_set(relay, true) == ESP_OK);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.remaining_ms <= 400U);

    fake_esp_timer_advance(399000);
    CHECK(iot_relay_tick(relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(state.auto_off_count == 0U);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(state.auto_off_count == 1U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_manual_off_cancels_max_on(void)
{
    iot_relay_handle_t relay = make_relay_with_max_on(1000U);
    iot_relay_state_t state;

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    fake_esp_timer_advance(500000);
    CHECK(iot_relay_set(relay, false) == ESP_OK);
    fake_esp_timer_advance(1000000);
    CHECK(iot_relay_tick(relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.auto_off_count == 0U);
    CHECK(state.remaining_ms == 0U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_max_on_off_failure_is_retried(void)
{
    iot_relay_handle_t relay = make_relay_with_max_on(1000U);
    iot_relay_state_t state;

    CHECK(iot_relay_set(relay, true) == ESP_OK);
    fake_esp_timer_advance(1001000);
    fake_gpio_set_level_error(RELAY_GPIO, ESP_FAIL);
    CHECK(iot_relay_tick(relay) == ESP_FAIL);
    CHECK(gpio_get_level(RELAY_GPIO) == 0);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(!state.accepted_on);
    CHECK(state.auto_off_count == 0U);

    fake_gpio_set_level_error(RELAY_GPIO, 0);
    CHECK(iot_relay_tick(relay) == ESP_OK);
    CHECK(gpio_get_level(RELAY_GPIO) == 1);
    CHECK(iot_relay_get_state(relay, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.auto_off_count == 1U);
    CHECK(iot_relay_deinit(relay) == ESP_OK);
}

static void test_tick_rejects_null(void)
{
    CHECK(iot_relay_tick(NULL) == ESP_ERR_INVALID_ARG);
}

int main(void)
{
    test_init_rejects_invalid_args();
    test_init_reports_config_error();
    test_init_reports_safe_off_error();
    test_init_defaults_to_off();
    test_init_preloads_off_before_enabling_output();
    test_init_does_not_enable_output_if_preload_fails();
    test_init_reports_post_config_off_error();
    test_set_on_off_and_idempotent();
    test_set_reports_gpio_write_error();
    test_set_does_not_use_input_readback_as_confirmation();
    test_active_high_mapping();
    test_deinit_turns_off_and_retries();
    test_deinit_reports_off_failure();
    test_null_accessors();
    test_500_switch_cycles();
    test_max_on_default_and_limit();
    test_max_on_auto_off_at_deadline();
    test_repeated_on_does_not_extend_max_on();
    test_manual_off_cancels_max_on();
    test_max_on_off_failure_is_retried();
    test_tick_rejects_null();

    if (s_failures != 0) {
        printf("%d relay checks failed\n", s_failures);
        return 1;
    }
    printf("all relay tests passed\n");
    return 0;
}
