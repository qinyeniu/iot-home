#include "iot_i2c_bus.h"

#include <stdio.h>
#include <string.h>

#include "fake_i2c.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static iot_i2c_bus_config_t valid_config(void)
{
    iot_i2c_bus_config_t config = {
        .port = 0,
        .sda_gpio = 2,
        .scl_gpio = 3,
        .scl_speed_hz = 100000U,
        .enable_internal_pullup = true,
    };

    return config;
}

static void reset_bus(iot_i2c_bus_t *bus)
{
    fake_i2c_reset();
    memset(bus, 0, sizeof(*bus));
}

static void test_init_validation(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(NULL, &config) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_init(&bus, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(fake_i2c_new_bus_count() == 0U);

    config = valid_config();
    config.sda_gpio = config.scl_gpio;
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_ARG);

    config = valid_config();
    config.sda_gpio = -1;
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_ARG);

    config = valid_config();
    config.scl_gpio = -1;
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_ARG);

    config = valid_config();
    config.port = -2;
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_ARG);

    config = valid_config();
    config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_ARG);

    config = valid_config();
    config.scl_speed_hz = IOT_I2C_BUS_MAX_SCL_HZ + 1U;
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_ARG);
    CHECK(fake_i2c_new_bus_count() == 0U);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
}

static void test_init_success_and_reinit_rejected(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_t bus_without_pullup;
    iot_i2c_bus_config_t config = valid_config();
    iot_i2c_bus_config_t config_without_pullup = valid_config();
    const i2c_master_bus_config_t *hal_config;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(bus.initialized);
    CHECK(bus.handle == fake_i2c_bus());
    CHECK(bus.last_error == ESP_OK);
    CHECK(bus.stats.init_ok == 1U);
    CHECK(fake_i2c_new_bus_count() == 1U);

    hal_config = fake_i2c_last_bus_config();
    CHECK(hal_config != NULL);
    CHECK(hal_config->i2c_port == 0);
    CHECK(hal_config->sda_io_num == 2);
    CHECK(hal_config->scl_io_num == 3);
    CHECK(hal_config->glitch_ignore_cnt == IOT_I2C_BUS_GLITCH_IGNORE_CNT);
    CHECK(hal_config->flags.enable_internal_pullup == 1U);

    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_INVALID_STATE);
    CHECK(fake_i2c_new_bus_count() == 1U);
    CHECK(bus.initialized);

    memset(&bus_without_pullup, 0, sizeof(bus_without_pullup));
    config_without_pullup.enable_internal_pullup = false;
    CHECK(iot_i2c_bus_init(&bus_without_pullup,
                           &config_without_pullup) == ESP_OK);
    hal_config = fake_i2c_last_bus_config();
    CHECK(hal_config->flags.enable_internal_pullup == 0U);
    CHECK(iot_i2c_bus_deinit(&bus_without_pullup) == ESP_OK);
}

static void test_init_failure_is_not_published(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    fake_i2c_set_new_bus_error(ESP_ERR_NO_MEM);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_NO_MEM);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.last_error == ESP_ERR_NO_MEM);
    CHECK(bus.stats.init_fail == 1U);
}

static void test_init_success_without_handle_is_rejected(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    fake_i2c_set_new_bus_null_handle(true);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_FAIL);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.last_error == ESP_FAIL);
    CHECK(bus.stats.init_fail == 1U);
}

static void test_probe_results_and_stats(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);

    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 0) == ESP_OK);
    CHECK(bus.stats.probe_count == 1U);
    CHECK(bus.stats.probe_ok == 1U);
    CHECK(bus.last_error == ESP_OK);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(fake_i2c_last_probe_address() == 0x76U);
    CHECK(fake_i2c_last_probe_timeout_ms() ==
          IOT_I2C_BUS_DEFAULT_TIMEOUT_MS);

    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_i2c_bus_probe(&bus, 0x77U, 50) == ESP_ERR_NOT_FOUND);
    CHECK(bus.stats.probe_count == 2U);
    CHECK(bus.stats.probe_nack == 1U);
    CHECK(bus.last_error == ESP_ERR_NOT_FOUND);
    CHECK(fake_i2c_last_probe_timeout_ms() == 50);

    fake_i2c_set_probe_error(ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_ERR_TIMEOUT);
    CHECK(bus.stats.probe_count == 3U);
    CHECK(bus.stats.probe_timeout == 1U);
    CHECK(bus.last_error == ESP_ERR_TIMEOUT);

    fake_i2c_set_probe_error(ESP_FAIL);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_FAIL);
    CHECK(bus.stats.probe_count == 4U);
    CHECK(bus.stats.probe_error == 1U);
    CHECK(bus.last_error == ESP_FAIL);
}

static void test_probe_argument_validation(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_ERR_INVALID_STATE);
    CHECK(fake_i2c_probe_count() == 0U);

    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_probe(NULL, 0x76U, 100) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_probe(&bus, 0x80U, 100) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, -1) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U,
                            IOT_I2C_BUS_MAX_TIMEOUT_MS + 1) ==
          ESP_ERR_INVALID_ARG);
    CHECK(fake_i2c_probe_count() == 0U);
}

static void test_deinit_retries_after_failure(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_deinit(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(fake_i2c_del_bus_count() == 0U);

    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_del_bus_error(ESP_FAIL);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_FAIL);
    CHECK(bus.initialized);
    CHECK(bus.handle == fake_i2c_bus());
    CHECK(bus.stats.deinit_fail == 1U);
    CHECK(bus.last_error == ESP_FAIL);

    fake_i2c_set_del_bus_error(ESP_OK);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.stats.deinit_ok == 1U);
    CHECK(fake_i2c_del_bus_count() == 2U);

    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(fake_i2c_del_bus_count() == 2U);
}

static void test_deinit_recovers_missing_handle(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    iot_i2c_bus_health_t health;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    bus.handle = NULL;
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_OK);
    CHECK(!health.bus_ready);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(!bus.initialized);
    CHECK(fake_i2c_del_bus_count() == 0U);
}

static void test_health_snapshot(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    iot_i2c_bus_health_t health;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_get_health(&bus, NULL) == ESP_ERR_INVALID_ARG);

    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_OK);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.bus_ready);
    CHECK(health.last_error == ESP_OK);
    CHECK(health.stats.probe_count == 1U);
    CHECK(health.stats.probe_ok == 1U);
}

int main(void)
{
    test_init_validation();
    test_init_success_and_reinit_rejected();
    test_init_failure_is_not_published();
    test_init_success_without_handle_is_rejected();
    test_probe_results_and_stats();
    test_probe_argument_validation();
    test_deinit_retries_after_failure();
    test_deinit_recovers_missing_handle();
    test_health_snapshot();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }

    printf("all iot_i2c_bus tests passed\n");
    return 0;
}
