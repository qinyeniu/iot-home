#include <stdio.h>

#include "fake_gpio.h"
#include "fake_ledc.h"
#include "iot_actuator_servo.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

#define SERVO_GPIO GPIO_NUM_0
#define SERVO_CHANNEL LEDC_CHANNEL_0

static iot_servo_handle_t make_servo(void)
{
    iot_servo_handle_t servo = NULL;
    iot_servo_config_t config = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = SERVO_CHANNEL,
        .min_pulse_us = 500U,
        .max_pulse_us = 2500U,
        .safe_pulse_us = 1500U,
        .freq_hz = 50U,
        .duty_resolution = LEDC_TIMER_14_BIT,
    };

    fake_gpio_reset();
    fake_ledc_reset();
    CHECK(iot_servo_init(&config, &servo) == ESP_OK);
    return servo;
}

static void test_clamp_and_duty_math(void)
{
    CHECK(iot_servo_clamp_pulse_us(100U, 500U, 2500U) == 500U);
    CHECK(iot_servo_clamp_pulse_us(1500U, 500U, 2500U) == 1500U);
    CHECK(iot_servo_clamp_pulse_us(3000U, 500U, 2500U) == 2500U);
    CHECK(iot_servo_pulse_to_duty(500U, 16383U, 20000U) == 409U);
    CHECK(iot_servo_pulse_to_duty(1500U, 16383U, 20000U) == 1228U);
    CHECK(iot_servo_pulse_to_duty(2500U, 16383U, 20000U) == 2047U);
    CHECK(iot_servo_pulse_to_duty(1500U, 16383U, 0U) == 0U);
}

static void test_init_validation(void)
{
    iot_servo_handle_t servo = (iot_servo_handle_t)1;
    iot_servo_config_t config = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = SERVO_CHANNEL,
        .min_pulse_us = 500U,
        .max_pulse_us = 2500U,
        .safe_pulse_us = 1500U,
        .freq_hz = 50U,
        .duty_resolution = LEDC_TIMER_14_BIT,
    };

    CHECK(iot_servo_init(NULL, &servo) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_init(&config, NULL) == ESP_ERR_INVALID_ARG);
    config.gpio = GPIO_NUM_NC;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.gpio = 64;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.gpio = SERVO_GPIO;
    config.min_pulse_us = 2500U;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.min_pulse_us = 500U;
    config.safe_pulse_us = 400U;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.safe_pulse_us = 1500U;
    config.freq_hz = 60U;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.freq_hz = 50U;
    config.min_pulse_us = 50U;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.min_pulse_us = 500U;
    config.max_pulse_us = 3001U;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.max_pulse_us = 2500U;
    config.safe_pulse_us = 2600U;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.safe_pulse_us = 1500U;
    config.duty_resolution = LEDC_TIMER_9_BIT;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
    config.duty_resolution = (ledc_timer_bit_t)15;
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_ARG);
}

static void test_zero_config_uses_defaults(void)
{
    iot_servo_handle_t servo = NULL;
    iot_servo_config_t config = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = SERVO_CHANNEL,
    };
    iot_servo_state_t state;

    fake_gpio_reset();
    fake_ledc_reset();
    CHECK(iot_servo_init(&config, &servo) == ESP_OK);
    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.safe_pulse_us == IOT_SERVO_PULSE_SAFE_US_DEFAULT);
    CHECK(state.duty == 1228U);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_init_enters_safe_pose(void)
{
    iot_servo_handle_t servo = make_servo();
    iot_servo_state_t state;

    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.commanded_pulse_us == 1500U);
    CHECK(state.applied_pulse_us == 1500U);
    CHECK(state.safe_pulse_us == 1500U);
    CHECK(state.duty == 1228U);
    CHECK(state.accepted);
    CHECK(!state.confirmed);
    CHECK(!state.confirmation_supported);
    CHECK(state.move_count == 0U);
    CHECK(fake_ledc_get_duty(SERVO_CHANNEL) == 1228U);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_set_pulse_and_clamp(void)
{
    iot_servo_handle_t servo = make_servo();
    iot_servo_state_t state;

    CHECK(iot_servo_set_pulse_us(servo, 500U) == ESP_OK);
    CHECK(fake_ledc_get_duty(SERVO_CHANNEL) == 409U);
    CHECK(iot_servo_set_pulse_us(servo, 2500U) == ESP_OK);
    CHECK(fake_ledc_get_duty(SERVO_CHANNEL) == 2047U);
    CHECK(iot_servo_set_pulse_us(servo, 100U) == ESP_OK);
    CHECK(fake_ledc_get_duty(SERVO_CHANNEL) == 409U);
    CHECK(iot_servo_set_pulse_us(servo, 3000U) == ESP_OK);
    CHECK(fake_ledc_get_duty(SERVO_CHANNEL) == 2047U);
    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.commanded_pulse_us == 2500U);
    CHECK(state.move_count == 4U);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_idempotent_pulse(void)
{
    iot_servo_handle_t servo = make_servo();
    iot_servo_state_t state;

    CHECK(iot_servo_set_pulse_us(servo, 1500U) == ESP_OK);
    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.move_count == 0U);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_ledc_error_paths(void)
{
    iot_servo_handle_t servo = NULL;
    iot_servo_config_t config = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = SERVO_CHANNEL,
        .freq_hz = 50U,
        .duty_resolution = LEDC_TIMER_14_BIT,
    };
    iot_servo_state_t state;
    iot_actuator_health_t health;

    fake_ledc_reset();
    fake_ledc_set_timer_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_STATE);
    CHECK(servo == NULL);

    fake_ledc_reset();
    fake_ledc_set_channel_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_servo_init(&config, &servo) == ESP_ERR_INVALID_STATE);
    CHECK(servo == NULL);

    servo = make_servo();
    fake_ledc_set_duty_error(ESP_FAIL);
    CHECK(iot_servo_set_pulse_us(servo, 2000U) == ESP_FAIL);
    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.commanded_pulse_us == 2000U);
    CHECK(!state.accepted);
    CHECK(iot_servo_get_health(servo, &health) == ESP_OK);
    CHECK(health.gpio_errors == 1U);
    fake_ledc_set_duty_error(0);
    CHECK(iot_servo_set_pulse_us(servo, 2000U) == ESP_OK);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_init_ignores_stale_duty_readback(void)
{
    iot_servo_handle_t servo = NULL;
    iot_servo_config_t config = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = SERVO_CHANNEL,
        .freq_hz = 50U,
        .duty_resolution = LEDC_TIMER_14_BIT,
    };

    fake_gpio_reset();
    fake_ledc_reset();
    fake_ledc_set_readback(SERVO_CHANNEL, 0U);
    CHECK(iot_servo_init(&config, &servo) == ESP_OK);
    CHECK(servo != NULL);
    fake_ledc_clear_readback(SERVO_CHANNEL);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_init_duty_error_still_fails(void)
{
    iot_servo_handle_t servo = NULL;
    iot_servo_config_t config = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = SERVO_CHANNEL,
        .freq_hz = 50U,
        .duty_resolution = LEDC_TIMER_14_BIT,
    };

    fake_ledc_reset();
    fake_ledc_set_duty_error(ESP_FAIL);
    CHECK(iot_servo_init(&config, &servo) == ESP_FAIL);
    CHECK(servo == NULL);
    CHECK(fake_ledc_stop_count(SERVO_CHANNEL) == 1U);
}

static void test_set_does_not_use_duty_readback_as_confirmation(void)
{
    iot_servo_handle_t servo = make_servo();
    iot_servo_state_t state;

    /*
     * LEDC 占空比要到下一个 PWM 周期才锁存，立即回读不一致是正常的；
     * 不能因此把已经接受的命令判为失败，也不能伪装成物理确认。
     */
    fake_ledc_set_readback(SERVO_CHANNEL, 0U);
    CHECK(iot_servo_set_pulse_us(servo, 2000U) == ESP_OK);
    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.applied_pulse_us == 2000U);
    CHECK(state.accepted);
    CHECK(!state.confirmed);
    fake_ledc_clear_readback(SERVO_CHANNEL);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_deinit_safe_and_retry(void)
{
    iot_servo_handle_t servo = make_servo();

    CHECK(iot_servo_set_pulse_us(servo, 500U) == ESP_OK);
    fake_ledc_set_stop_error(ESP_FAIL);
    CHECK(iot_servo_deinit(servo) == ESP_FAIL);
    CHECK(fake_ledc_get_duty(SERVO_CHANNEL) == 1228U);
    fake_ledc_set_stop_error(0);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
    CHECK(fake_ledc_stop_count(SERVO_CHANNEL) == 1U);
    CHECK(fake_ledc_last_idle_level(SERVO_CHANNEL) == 0U);
}

static void test_deinit_pulse_failure(void)
{
    iot_servo_handle_t servo = make_servo();

    CHECK(iot_servo_set_pulse_us(servo, 500U) == ESP_OK);
    fake_ledc_set_duty_error(ESP_FAIL);
    CHECK(iot_servo_deinit(servo) == ESP_FAIL);
    fake_ledc_set_duty_error(0);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_null_accessors(void)
{
    iot_servo_state_t state;
    iot_actuator_health_t health;

    CHECK(iot_servo_set_pulse_us(NULL, 1500U) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_get_state(NULL, &state) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_get_state(NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_deinit(NULL) == ESP_ERR_INVALID_ARG);

    iot_servo_handle_t servo = make_servo();
    CHECK(iot_servo_get_state(servo, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_get_health(servo, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

static void test_100_moves(void)
{
    iot_servo_handle_t servo = make_servo();
    iot_servo_state_t state;

    for (uint32_t i = 0; i < 100U; ++i) {
        uint16_t pulse = (uint16_t)(500U + (i % 5U) * 500U);
        CHECK(iot_servo_set_pulse_us(servo, pulse) == ESP_OK);
    }
    CHECK(iot_servo_get_state(servo, &state) == ESP_OK);
    CHECK(state.move_count > 0U);
    CHECK(state.sequence == 101U);
    CHECK(iot_servo_deinit(servo) == ESP_OK);
}

int main(void)
{
    test_clamp_and_duty_math();
    test_init_validation();
    test_zero_config_uses_defaults();
    test_init_enters_safe_pose();
    test_set_pulse_and_clamp();
    test_idempotent_pulse();
    test_ledc_error_paths();
    test_init_ignores_stale_duty_readback();
    test_init_duty_error_still_fails();
    test_set_does_not_use_duty_readback_as_confirmation();
    test_deinit_safe_and_retry();
    test_deinit_pulse_failure();
    test_null_accessors();
    test_100_moves();

    if (s_failures != 0) {
        printf("%d servo checks failed\n", s_failures);
        return 1;
    }
    printf("all servo tests passed\n");
    return 0;
}
