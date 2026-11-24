#include <stdio.h>
#include <string.h>

#include "fake_gpio.h"
#include "fake_hal.h"
#include "iot_sensor_ld2410c.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static const uint8_t k_basic_frame[23] = {
    0xF4, 0xF3, 0xF2, 0xF1,
    0x0D, 0x00,
    0x02, 0xAA,
    0x03,
    0x96, 0x00,
    0x3C,
    0x50, 0x00,
    0x2D,
    0x96, 0x00,
    0x55, 0x00,
    0xF8, 0xF7, 0xF6, 0xF5,
};

static iot_ld2410c_config_t uart_config(void)
{
    iot_ld2410c_config_t config = {
        .transport = IOT_LD2410C_TRANSPORT_UART,
        .tx_pin = 20,
        .rx_pin = 14,
        .out_gpio = 5,
        .active_high = true,
        .baud_rate = IOT_LD2410C_BAUD_DEFAULT,
        .timeout_ms = 50,
        .allow_gpio_fallback = true,
    };
    return config;
}

static iot_ld2410c_config_t gpio_test_config(void)
{
    iot_ld2410c_config_t config = {
        .transport = IOT_LD2410C_TRANSPORT_GPIO,
        .tx_pin = -1,
        .rx_pin = -1,
        .out_gpio = 5,
        .active_high = true,
        .baud_rate = IOT_LD2410C_BAUD_DEFAULT,
        .timeout_ms = 50,
        .allow_gpio_fallback = false,
    };
    return config;
}

static void reset_fakes(void)
{
    fake_hal_reset_ticks();
    fake_uart_reset();
    fake_gpio_reset();
}

static void test_invalid_config(void)
{
    iot_ld2410c_handle_t handle = (iot_ld2410c_handle_t)1;
    iot_ld2410c_config_t config = uart_config();

    CHECK(iot_ld2410c_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(handle == NULL);
    CHECK(iot_ld2410c_init(&config, NULL) == ESP_ERR_INVALID_ARG);

    config.transport = (iot_ld2410c_transport_t)9;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = uart_config();
    config.tx_pin = config.rx_pin;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = uart_config();
    config.tx_pin = -1;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = uart_config();
    config.rx_pin = -1;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = uart_config();
    config.baud_rate = 100;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = uart_config();
    config.timeout_ms = IOT_LD2410C_TIMEOUT_MS_MAX + 1U;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = gpio_test_config();
    config.out_gpio = GPIO_NUM_NC;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = uart_config();
    config.out_gpio = GPIO_NUM_NC;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);
}

static void test_gpio_path(void)
{
    iot_ld2410c_config_t config = gpio_test_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;
    iot_driver_health_t health;

    reset_fakes();
    fake_gpio_set_level(5, 1);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    CHECK(iot_ld2410c_probe(handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 10) == ESP_OK);
    CHECK(sample.present);
    CHECK(sample.target_state == 1);
    CHECK(sample.gpio_fallback);

    fake_gpio_set_level(5, 0);
    CHECK(iot_ld2410c_read(handle, &sample, 10) == ESP_OK);
    CHECK(sample.present);
    CHECK(sample.target_state == 0);

    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    CHECK(health.read_ok == 2);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_active_low_gpio_path(void)
{
    iot_ld2410c_config_t config = gpio_test_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    config.active_high = false;
    fake_gpio_set_level(5, 0);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 5) == ESP_OK);
    CHECK(sample.present);
    fake_gpio_set_level(5, 1);
    CHECK(iot_ld2410c_read(handle, &sample, 5) == ESP_OK);
    CHECK(sample.present);
    CHECK(sample.target_state == 0);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_gpio_config_failure(void)
{
    iot_ld2410c_config_t config = gpio_test_config();
    iot_ld2410c_handle_t handle = NULL;

    reset_fakes();
    fake_gpio_set_config_error(-1);
    CHECK(iot_ld2410c_init(&config, &handle) == (esp_err_t)-1);
    CHECK(handle == NULL);
}

static void test_uart_path(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    fake_uart_inject(k_basic_frame, sizeof(k_basic_frame));
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_probe(handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 50) == ESP_OK);
    CHECK(sample.present);
    CHECK(sample.target_state == 3);
    CHECK(sample.moving_dist_cm == 150);
    CHECK(!sample.gpio_fallback);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_uart_timeout_falls_back_to_gpio(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;
    iot_driver_health_t health;

    reset_fakes();
    fake_gpio_set_level(5, 1);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);

    CHECK(iot_ld2410c_read(handle, &sample, 1) == ESP_ERR_TIMEOUT);
    CHECK(iot_ld2410c_read(handle, &sample, 1) == ESP_ERR_TIMEOUT);
    CHECK(iot_ld2410c_read(handle, &sample, 1) == ESP_OK);
    CHECK(sample.gpio_fallback);
    CHECK(sample.present);

    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors >= 3);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_uart_read_error_and_recover(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;
    iot_driver_health_t health;

    reset_fakes();
    fake_uart_set_read_error(-1);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 5) == (esp_err_t)-1);
    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1);

    fake_uart_set_read_error(0);
    CHECK(iot_ld2410c_recover(handle) == ESP_OK);
    fake_uart_inject(k_basic_frame, sizeof(k_basic_frame));
    CHECK(iot_ld2410c_read(handle, &sample, 50) == ESP_OK);
    CHECK(sample.present);
    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1);
    CHECK(health.recover_ok == 1);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_recover_after_gpio_fallback_prefers_uart(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    fake_gpio_set_level(5, 0);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 1) == ESP_ERR_TIMEOUT);
    CHECK(iot_ld2410c_read(handle, &sample, 1) == ESP_ERR_TIMEOUT);
    CHECK(iot_ld2410c_read(handle, &sample, 1) == ESP_OK);
    CHECK(sample.gpio_fallback);

    CHECK(iot_ld2410c_recover(handle) == ESP_OK);
    fake_uart_inject(k_basic_frame, sizeof(k_basic_frame));
    CHECK(iot_ld2410c_read(handle, &sample, 50) == ESP_OK);
    CHECK(!sample.gpio_fallback);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_uart_single_owner(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t first = NULL;
    iot_ld2410c_handle_t second = NULL;

    reset_fakes();
    config.allow_gpio_fallback = false;
    CHECK(iot_ld2410c_init(&config, &first) == ESP_OK);
    CHECK(iot_ld2410c_init(&config, &second) == ESP_ERR_INVALID_STATE);
    CHECK(second == NULL);
    CHECK(iot_ld2410c_deinit(first) == ESP_OK);
}

static void test_defaults_and_argument_bounds(void)
{
    iot_ld2410c_config_t config = gpio_test_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    config.baud_rate = 0;
    config.timeout_ms = 0;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 0) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample,
                           IOT_LD2410C_TIMEOUT_MS_MAX + 1U) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);

    config = gpio_test_config();
    config.baud_rate = 4000001U;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_ERR_INVALID_ARG);
}

static void test_uart_install_failure_falls_back_to_gpio(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    fake_gpio_set_level(5, 1);
    fake_uart_set_install_error(-1);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 5) == ESP_OK);
    CHECK(sample.gpio_fallback);
    CHECK(sample.present);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_uart_install_failure_without_fallback(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;

    reset_fakes();
    config.allow_gpio_fallback = false;
    fake_uart_set_install_error(-1);
    CHECK(iot_ld2410c_init(&config, &handle) == (esp_err_t)-1);
    CHECK(handle == NULL);
}

static void test_uart_param_and_pin_failures(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;

    reset_fakes();
    config.allow_gpio_fallback = false;
    fake_uart_set_param_error(-1);
    CHECK(iot_ld2410c_init(&config, &handle) == (esp_err_t)-1);
    CHECK(handle == NULL);

    reset_fakes();
    fake_uart_set_pin_error(-1);
    CHECK(iot_ld2410c_init(&config, &handle) == (esp_err_t)-1);
    CHECK(handle == NULL);
}

static void test_uart_bad_frame_then_good(void)
{
    uint8_t bad[sizeof(k_basic_frame)];
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;
    iot_driver_health_t health;

    reset_fakes();
    memcpy(bad, k_basic_frame, sizeof(bad));
    bad[6] = 0x03;
    fake_uart_inject(bad, sizeof(bad));
    fake_uart_inject(k_basic_frame, sizeof(k_basic_frame));
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 50) == ESP_OK);
    CHECK(sample.present);
    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_fail >= 1);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_recover_gpio_path(void)
{
    iot_ld2410c_config_t config = gpio_test_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    fake_gpio_set_level(5, 1);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_recover(handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 5) == ESP_OK);
    CHECK(sample.present);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_recover_uart_failure_falls_back_to_gpio(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_ld2410c_sample_t sample;

    reset_fakes();
    fake_gpio_set_level(5, 1);
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    fake_uart_set_install_error(-1);
    CHECK(iot_ld2410c_recover(handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, &sample, 5) == ESP_OK);
    CHECK(sample.gpio_fallback);
    CHECK(sample.present);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_recover_uart_failure_without_fallback(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_driver_health_t health;

    reset_fakes();
    config.allow_gpio_fallback = false;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    fake_uart_set_install_error(-1);
    CHECK(iot_ld2410c_recover(handle) == (esp_err_t)-1);
    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1);
    CHECK(health.recover_ok == 0);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(health.consecutive_failures == 1);
    CHECK(health.bus_errors == 1);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_recover_uart_and_gpio_failure(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_driver_health_t health;

    reset_fakes();
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    fake_uart_set_install_error(-1);
    fake_gpio_set_config_error(-1);
    CHECK(iot_ld2410c_recover(handle) == (esp_err_t)-1);
    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1);
    CHECK(health.recover_ok == 0);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(health.consecutive_failures == 1);
    CHECK(health.bus_errors == 1);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_recover_timeout_updates_health(void)
{
    iot_ld2410c_config_t config = uart_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_driver_health_t health;

    reset_fakes();
    config.allow_gpio_fallback = false;
    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    fake_uart_set_install_error(ESP_ERR_TIMEOUT);
    CHECK(iot_ld2410c_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_ld2410c_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1);
    CHECK(health.recover_ok == 0);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_SENSOR_ERR_TIMEOUT);
    CHECK(health.consecutive_failures == 1);
    CHECK(health.timeout_errors == 1);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

static void test_null_and_health_guards(void)
{
    iot_ld2410c_config_t config = gpio_test_config();
    iot_ld2410c_handle_t handle = NULL;
    iot_driver_health_t health;

    reset_fakes();
    CHECK(iot_ld2410c_probe(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_read(NULL, NULL, 1) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_recover(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_deinit(NULL) == ESP_ERR_INVALID_ARG);

    CHECK(iot_ld2410c_init(&config, &handle) == ESP_OK);
    CHECK(iot_ld2410c_read(handle, NULL, 1) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_deinit(handle) == ESP_OK);
}

int main(void)
{
    test_invalid_config();
    test_gpio_path();
    test_active_low_gpio_path();
    test_gpio_config_failure();
    test_uart_path();
    test_uart_timeout_falls_back_to_gpio();
    test_uart_read_error_and_recover();
    test_recover_after_gpio_fallback_prefers_uart();
    test_uart_single_owner();
    test_defaults_and_argument_bounds();
    test_uart_install_failure_falls_back_to_gpio();
    test_uart_install_failure_without_fallback();
    test_uart_param_and_pin_failures();
    test_uart_bad_frame_then_good();
    test_recover_gpio_path();
    test_recover_uart_failure_falls_back_to_gpio();
    test_recover_uart_failure_without_fallback();
    test_recover_uart_and_gpio_failure();
    test_recover_timeout_updates_health();
    test_null_and_health_guards();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("iot_sensor_ld2410c_lifecycle: all checks passed\n");
    return 0;
}
