#include <stdio.h>

#include "esp_timer.h"
#include "fake_gpio.h"
#include "iot_actuator_buzzer.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

#define BUZZER_GPIO GPIO_NUM_1

static iot_buzzer_handle_t make_buzzer(uint32_t max_on_ms)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = max_on_ms,
    };

    fake_gpio_reset();
    fake_esp_timer_reset();
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_OK);
    return buzzer;
}

static void test_init_rejects_invalid_args(void)
{
    iot_buzzer_handle_t buzzer = (iot_buzzer_handle_t)1;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = 1000U,
    };

    CHECK(iot_buzzer_init(NULL, &buzzer) == ESP_ERR_INVALID_ARG);
    CHECK(iot_buzzer_init(&config, NULL) == ESP_ERR_INVALID_ARG);
    config.gpio = GPIO_NUM_NC;
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_ERR_INVALID_ARG);
    config.gpio = BUZZER_GPIO;
    config.max_on_ms = IOT_BUZZER_MAX_ON_MS_LIMIT + 1U;
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_ERR_INVALID_ARG);
    config.max_on_ms = 1000U;
    config.gpio = 64;
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_ERR_INVALID_ARG);
}

static void test_init_defaults_to_off(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(0U);
    iot_buzzer_state_t state;

    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(!state.confirmed_on);
    CHECK(!state.confirmation_supported);
    CHECK(state.max_on_ms == IOT_BUZZER_MAX_ON_MS_DEFAULT);
    CHECK(state.remaining_ms == 0U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_on_off_and_remaining(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.remaining_ms > 0U);
    CHECK(state.remaining_ms <= 1000U);

    fake_esp_timer_advance(400000);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.remaining_ms <= 600U);

    CHECK(iot_buzzer_set(buzzer, false) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.remaining_ms == 0U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_auto_off_and_refresh(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);

    fake_esp_timer_advance(900000);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);

    /* 重复 ON 刷新最长鸣响窗口。 */
    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    fake_esp_timer_advance(900000);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);

    fake_esp_timer_advance(200000);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(state.accepted_on);
    CHECK(state.auto_off_count == 1U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_gpio_error_keeps_safe_state(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;
    iot_actuator_health_t health;

    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_set(buzzer, true) == ESP_FAIL);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(!state.accepted_on);
    CHECK(iot_buzzer_get_health(buzzer, &health) == ESP_OK);
    CHECK(health.gpio_errors == 1U);
    CHECK(!health.online);

    fake_gpio_set_level_error(BUZZER_GPIO, 0);
    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_init_ignores_stale_input_readback(void)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = 1000U,
    };

    /*
     * ESP32-C6 输出模式不保证 gpio_get_level() 反映输出锁存值。
     * 安全静音写入不能因为输入回读不一致而让初始化失败。
     */
    fake_gpio_reset();
    fake_esp_timer_reset();
    fake_gpio_set_readback(BUZZER_GPIO, 0);
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_OK);
    fake_gpio_clear_readback(BUZZER_GPIO);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_set_does_not_use_input_readback_as_confirmation(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    fake_gpio_set_readback(BUZZER_GPIO, 1);
    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.commanded_on);
    CHECK(state.accepted_on);
    fake_gpio_clear_readback(BUZZER_GPIO);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_tick_guards(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);

    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_set(buzzer, true) == ESP_FAIL);
    fake_gpio_set_level_error(BUZZER_GPIO, 0);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    fake_esp_timer_reset();
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);

    fake_esp_timer_advance(2000000);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.remaining_ms == 0U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_auto_off_gpio_error(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;
    iot_actuator_health_t health;

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    fake_esp_timer_advance(1100000);
    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_tick(buzzer) == ESP_FAIL);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(!state.commanded_on);
    CHECK(!state.accepted_on);
    CHECK(state.auto_off_count == 0U);
    CHECK(iot_buzzer_get_health(buzzer, &health) == ESP_OK);
    CHECK(health.gpio_errors == 1U);
    fake_gpio_set_level_error(BUZZER_GPIO, 0);
    /*
     * 安全关闭失败后不能就此放弃：tick() 必须继续重试静音，
     * 否则蜂鸣器会一直响到人工断电。
     */
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.auto_off_count == 1U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_tick_retries_manual_off_after_gpio_error(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);
    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_set(buzzer, false) == ESP_FAIL);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);

    fake_gpio_set_level_error(BUZZER_GPIO, 0);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    /* 人工关闭的重试不是超时自动关闭，不应计入 auto_off_count。 */
    CHECK(state.auto_off_count == 0U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_tick_auto_off_survives_failed_repeat_on(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    fake_esp_timer_advance(500000);

    /* 重复 ON 写失败时，蜂鸣器仍在响，最长鸣响计时不能被清掉。 */
    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_set(buzzer, true) == ESP_FAIL);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);
    fake_gpio_set_level_error(BUZZER_GPIO, 0);

    fake_esp_timer_advance(700000);
    CHECK(iot_buzzer_tick(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.auto_off_count == 1U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_init_failure_paths(void)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = 1000U,
    };

    fake_gpio_reset();
    fake_gpio_set_config_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_ERR_INVALID_STATE);
    CHECK(buzzer == NULL);

    fake_gpio_reset();
    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_FAIL);
    CHECK(buzzer == NULL);
}

static void test_init_preloads_silence_before_enabling_output(void)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = 1000U,
    };

    /*
     * 低电平有效的蜂鸣器在引脚刚被使能为输出时默认是 0，也就是响。
     * 必须在 gpio_config() 之前预置静音电平，避免每次上电都响一下。
     */
    fake_gpio_reset();
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_OK);
    CHECK(buzzer != NULL);
    CHECK(fake_gpio_config_count() == 1);
    CHECK(fake_gpio_level_at_config(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_init_does_not_enable_output_if_preload_fails(void)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = 1000U,
    };

    fake_gpio_reset();
    fake_gpio_set_level_error_once(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_FAIL);
    CHECK(buzzer == NULL);
    CHECK(fake_gpio_config_count() == 0);
}

static void test_init_reports_post_config_silence_error(void)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = 1000U,
    };

    /* 预置成功、输出已使能，但随后的静音写入失败。 */
    fake_gpio_reset();
    fake_gpio_set_level_error_nth(BUZZER_GPIO, 2, ESP_FAIL);
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_FAIL);
    CHECK(buzzer == NULL);
    CHECK(fake_gpio_config_count() == 1);
}

static void test_active_high_and_nulls(void)
{
    iot_buzzer_handle_t buzzer = NULL;
    iot_buzzer_config_t config = {
        .gpio = BUZZER_GPIO,
        .active_low = false,
        .max_on_ms = 1000U,
    };
    iot_buzzer_state_t state;
    iot_actuator_health_t health;

    fake_gpio_reset();
    CHECK(iot_buzzer_init(&config, &buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 0);
    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);

    CHECK(iot_buzzer_set(NULL, true) == ESP_ERR_INVALID_ARG);
    CHECK(iot_buzzer_tick(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_buzzer_get_state(NULL, &state) == ESP_ERR_INVALID_ARG);
    CHECK(iot_buzzer_get_state(NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_buzzer_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_buzzer_deinit(NULL) == ESP_ERR_INVALID_ARG);
}

static void test_deinit_failure_retries(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);

    CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
    fake_gpio_set_level_error(BUZZER_GPIO, ESP_FAIL);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_FAIL);
    fake_gpio_set_level_error(BUZZER_GPIO, 0);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
    CHECK(gpio_get_level(BUZZER_GPIO) == 1);
}

static void test_deinit_reset_failure_retries(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);

    fake_gpio_set_reset_error(ESP_FAIL);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_FAIL);
    fake_gpio_set_reset_error(0);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

static void test_100_beep_cycles(void)
{
    iot_buzzer_handle_t buzzer = make_buzzer(1000U);
    iot_buzzer_state_t state;

    for (uint32_t i = 0; i < 100U; ++i) {
        CHECK(iot_buzzer_set(buzzer, true) == ESP_OK);
        fake_esp_timer_advance(10000);
        CHECK(iot_buzzer_set(buzzer, false) == ESP_OK);
    }
    CHECK(iot_buzzer_get_state(buzzer, &state) == ESP_OK);
    CHECK(state.sequence == 201U);
    CHECK(iot_buzzer_deinit(buzzer) == ESP_OK);
}

int main(void)
{
    test_init_rejects_invalid_args();
    test_init_defaults_to_off();
    test_on_off_and_remaining();
    test_auto_off_and_refresh();
    test_gpio_error_keeps_safe_state();
    test_init_ignores_stale_input_readback();
    test_set_does_not_use_input_readback_as_confirmation();
    test_tick_guards();
    test_auto_off_gpio_error();
    test_tick_retries_manual_off_after_gpio_error();
    test_tick_auto_off_survives_failed_repeat_on();
    test_init_failure_paths();
    test_init_preloads_silence_before_enabling_output();
    test_init_does_not_enable_output_if_preload_fails();
    test_init_reports_post_config_silence_error();
    test_active_high_and_nulls();
    test_deinit_failure_retries();
    test_deinit_reset_failure_retries();
    test_100_beep_cycles();

    if (s_failures != 0) {
        printf("%d buzzer checks failed\n", s_failures);
        return 1;
    }
    printf("all buzzer tests passed\n");
    return 0;
}
