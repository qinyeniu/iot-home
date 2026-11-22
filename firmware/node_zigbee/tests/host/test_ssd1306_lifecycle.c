#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "fake_i2c.h"
#include "ssd1306.h"

static int s_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            s_failures++;                                                    \
        }                                                                    \
    } while (0)

static ssd1306_handle_t init_ok(void)
{
    static const esp_err_t tx_ok[] = {ESP_OK};
    ssd1306_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = SSD1306_I2C_ADDR_DEFAULT,
        .scl_speed_hz = SSD1306_I2C_SPEED_DEFAULT,
        .timeout_ms = 100U,
    };
    ssd1306_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_transmit_script(tx_ok, 1U);
    CHECK(ssd1306_init(&cfg, &handle) == ESP_OK);
    CHECK(handle != NULL);
    return handle;
}

static void test_invalid_args(void)
{
    ssd1306_handle_t handle = init_ok();
    bool present = true;

    CHECK(ssd1306_probe(NULL, &present) == ESP_ERR_INVALID_ARG);
    CHECK(ssd1306_recover(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(ssd1306_get_health(NULL, NULL) == ESP_ERR_INVALID_ARG);
    if (handle != NULL) {
        CHECK(ssd1306_probe(handle, NULL) == ESP_ERR_INVALID_ARG);
        CHECK(ssd1306_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
        CHECK(ssd1306_deinit(handle) == ESP_OK);
    }
}

static void test_initial_health(void)
{
    ssd1306_handle_t handle = init_ok();
    ssd1306_health_t health;

    if (handle == NULL) {
        return;
    }
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == true);
    CHECK(health.io_count == 1U);
    CHECK(health.io_error_count == 0U);
    CHECK(health.consecutive_io_errors == 0U);
    CHECK(health.last_error == ESP_OK);
    CHECK(ssd1306_deinit(handle) == ESP_OK);
}

static void test_probe_failure_then_success(void)
{
    ssd1306_handle_t handle = init_ok();
    ssd1306_health_t health;
    bool present = true;

    if (handle == NULL) {
        return;
    }

    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(ssd1306_probe(handle, &present) == ESP_ERR_NOT_FOUND);
    CHECK(present == false);
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == false);
    CHECK(health.io_count == 2U);
    CHECK(health.io_error_count == 1U);
    CHECK(health.consecutive_io_errors == 1U);
    CHECK(health.last_error == ESP_ERR_NOT_FOUND);

    fake_i2c_set_probe_error(ESP_OK);
    CHECK(ssd1306_probe(handle, &present) == ESP_OK);
    CHECK(present == true);
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == true);
    CHECK(health.io_count == 3U);
    CHECK(health.io_error_count == 1U);
    CHECK(health.consecutive_io_errors == 0U);
    CHECK(health.last_error == ESP_ERR_NOT_FOUND);
    CHECK(ssd1306_deinit(handle) == ESP_OK);
}

static void test_recover_failure_then_success(void)
{
    static const esp_err_t tx_timeout[] = {ESP_ERR_TIMEOUT};
    static const esp_err_t tx_ok[] = {ESP_OK};
    ssd1306_handle_t handle = init_ok();
    ssd1306_health_t health;

    if (handle == NULL) {
        return;
    }

    fake_i2c_set_transmit_script(tx_timeout, 1U);
    CHECK(ssd1306_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == false);
    CHECK(health.io_count == 2U);
    CHECK(health.io_error_count == 1U);
    CHECK(health.consecutive_io_errors == 1U);
    CHECK(health.last_error == ESP_ERR_TIMEOUT);

    fake_i2c_set_transmit_script(tx_ok, 1U);
    CHECK(ssd1306_recover(handle) == ESP_OK);
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == true);
    CHECK(health.io_count == 3U);
    CHECK(health.io_error_count == 1U);
    CHECK(health.consecutive_io_errors == 0U);
    CHECK(ssd1306_deinit(handle) == ESP_OK);
}

static void test_flush_failure_then_success(void)
{
    static const esp_err_t tx_timeout[] = {ESP_ERR_TIMEOUT};
    static const esp_err_t tx_six_ok[] = {
        ESP_OK, ESP_OK, ESP_OK, ESP_OK, ESP_OK, ESP_OK,
    };
    ssd1306_handle_t handle = init_ok();
    ssd1306_health_t health;

    if (handle == NULL) {
        return;
    }

    fake_i2c_set_transmit_script(tx_timeout, 1U);
    CHECK(ssd1306_flush(handle) == ESP_ERR_TIMEOUT);
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == false);
    CHECK(health.consecutive_io_errors == 1U);

    fake_i2c_set_transmit_script(tx_six_ok, 6U);
    CHECK(ssd1306_flush(handle) == ESP_OK);
    CHECK(ssd1306_get_health(handle, &health) == ESP_OK);
    CHECK(health.online == true);
    CHECK(health.io_count == 8U);
    CHECK(health.io_error_count == 1U);
    CHECK(health.consecutive_io_errors == 0U);
    CHECK(health.last_error == ESP_ERR_TIMEOUT);
    CHECK(ssd1306_deinit(handle) == ESP_OK);
}

int main(void)
{
    test_invalid_args();
    test_initial_health();
    test_probe_failure_then_success();
    test_recover_failure_then_success();
    test_flush_failure_then_success();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("all ssd1306 lifecycle tests passed\n");
    return 0;
}
