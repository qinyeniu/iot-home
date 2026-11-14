#include "iot_i2c_bus.h"

#include <stdio.h>
#include <string.h>

#include "fake_i2c.h"
#include "fake_semphr.h"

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
        .max_retries = 2U,
        .enable_internal_pullup = true,
    };

    return config;
}

static void reset_bus(iot_i2c_bus_t *bus)
{
    fake_i2c_reset();
    fake_semphr_reset();
    memset(bus, 0, sizeof(*bus));
}

static i2c_master_dev_handle_t add_fake_device(iot_i2c_bus_t *bus)
{
    i2c_device_config_t dev_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x76U,
        .scl_speed_hz = 100000U,
    };
    i2c_master_dev_handle_t dev = NULL;

    CHECK(i2c_master_bus_add_device(bus->handle, &dev_config, &dev) == ESP_OK);
    return dev;
}

static i2c_device_config_t device_config(uint8_t address)
{
    i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = 100000U,
    };

    return config;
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

    config = valid_config();
    config.max_retries = IOT_I2C_BUS_MAX_RETRIES + 1U;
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
    CHECK(bus.lock != NULL);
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
    CHECK(bus.lock == NULL);
}

static void test_init_lock_failure_is_not_published(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    fake_semphr_set_create_null(true);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_ERR_NO_MEM);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.lock == NULL);
    CHECK(bus.stats.init_fail == 1U);
    CHECK(fake_i2c_new_bus_count() == 0U);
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
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_get_health(&bus, NULL) == ESP_ERR_INVALID_ARG);

    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.bus_ready);
    CHECK(health.device_count == 1U);
    CHECK(health.last_error == ESP_OK);
    CHECK(health.stats.probe_count == 1U);
    CHECK(health.stats.probe_ok == 1U);
}

static void test_lock_unlock_recursive(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_lock(&bus, 100) == ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_unlock(&bus) == ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_lock(NULL, 100) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_lock(&bus, -1) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_lock(&bus,
                           IOT_I2C_BUS_MAX_TIMEOUT_MS + 1) ==
          ESP_ERR_INVALID_ARG);
    CHECK(fake_semphr_take_count() == 0U);

    CHECK(iot_i2c_bus_lock(&bus, 0) == ESP_OK);
    CHECK(iot_i2c_bus_lock(&bus, 100) == ESP_OK);
    CHECK(fake_semphr_take_count() == 2U);
    CHECK(iot_i2c_bus_unlock(&bus) == ESP_OK);
    CHECK(fake_semphr_give_count() == 1U);
    CHECK(iot_i2c_bus_unlock(&bus) == ESP_OK);
    CHECK(fake_semphr_give_count() == 2U);
    CHECK(iot_i2c_bus_unlock(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_unlock(&bus) == ESP_ERR_INVALID_STATE);
}

static void test_lock_timeout_is_bounded(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_semphr_set_take_ok(false);

    CHECK(iot_i2c_bus_lock(&bus, 100) == ESP_ERR_TIMEOUT);
    CHECK(bus.stats.lock_timeouts == 1U);
    CHECK(bus.last_error == ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_probe_count() == 0U);

    fake_semphr_set_take_ok(true);
    CHECK(iot_i2c_bus_lock(&bus, 100) == ESP_OK);
    CHECK(iot_i2c_bus_unlock(&bus) == ESP_OK);
}

static void test_internal_operations_use_lock(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;
    iot_i2c_bus_health_t health;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(fake_semphr_take_count() == 0U);

    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_OK);
    CHECK(fake_semphr_take_count() == 1U);
    CHECK(fake_semphr_give_count() == 1U);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_OK);
    CHECK(fake_semphr_take_count() == 2U);
    CHECK(fake_semphr_give_count() == 2U);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);
    CHECK(fake_semphr_take_count() == 3U);
    CHECK(fake_semphr_give_count() == 3U);
    CHECK(iot_i2c_bus_reset(&bus) == ESP_OK);
    CHECK(fake_semphr_take_count() == 4U);
    CHECK(fake_semphr_give_count() == 4U);
    CHECK(iot_i2c_bus_remove_device(&bus, dev) == ESP_OK);
    CHECK(fake_semphr_take_count() == 5U);
    CHECK(fake_semphr_give_count() == 5U);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_OK);
    CHECK(fake_semphr_take_count() == 6U);
    CHECK(fake_semphr_give_count() == 6U);
}

static void test_operations_propagate_lock_timeout(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;
    i2c_master_dev_handle_t added = NULL;
    iot_i2c_bus_health_t health;
    uint8_t data[1] = {0x00U};

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_semphr_set_take_ok(false);

    CHECK(iot_i2c_bus_write(&bus, dev, data, sizeof(data), 100) ==
          ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_read(&bus, dev, data, sizeof(data), 100) ==
          ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_write_read(&bus, dev, data, sizeof(data),
                                 data, sizeof(data), 100) ==
          ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &added) ==
          ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_remove_device(&bus, dev) == ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_reset(&bus) == ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_ERR_TIMEOUT);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_ERR_TIMEOUT);
    CHECK(bus.stats.lock_timeouts == 9U);

    fake_semphr_set_take_ok(true);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
}

static void test_deinit_deletes_lock(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(fake_semphr_create_count() == 1U);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(bus.lock == NULL);
    CHECK(fake_semphr_delete_count() == 1U);
}

static void test_rebuild_keeps_lock(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    SemaphoreHandle_t lock;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    lock = bus.lock;
    CHECK(lock != NULL);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_OK);
    CHECK(bus.lock == lock);
    CHECK(fake_semphr_create_count() == 1U);
    CHECK(fake_semphr_delete_count() == 0U);
}

static void test_deinit_after_rebuild_failure_deletes_lock(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_new_bus_error(ESP_ERR_NO_MEM);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_ERR_NO_MEM);
    CHECK(bus.lock != NULL);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(bus.lock == NULL);
    CHECK(fake_semphr_delete_count() == 1U);
}

static void test_write_is_single_attempt(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    static const uint8_t data[2] = {0xACU, 0x33U};
    static const esp_err_t script[] = {ESP_ERR_TIMEOUT, ESP_OK};
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_i2c_set_transmit_script(script, 2U);

    CHECK(iot_i2c_bus_write(&bus, dev, data, sizeof(data), 0) ==
          ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_transmit_count() == 1U);
    CHECK(bus.stats.write_count == 1U);
    CHECK(bus.stats.write_fail == 1U);
    CHECK(bus.stats.retries == 0U);
    CHECK(bus.stats.timeouts == 1U);

    CHECK(iot_i2c_bus_write(&bus, dev, data, sizeof(data), 100) == ESP_OK);
    CHECK(fake_i2c_transmit_count() == 2U);
    CHECK(bus.stats.write_count == 2U);
    CHECK(bus.stats.write_ok == 1U);
    CHECK(bus.last_error == ESP_OK);
}

static void test_read_retries_timeout_then_succeeds(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_OK,
    };
    uint8_t data[2] = {0};
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_i2c_set_receive_script(script, 3U);

    CHECK(iot_i2c_bus_read(&bus, dev, data, sizeof(data), 100) == ESP_OK);
    CHECK(fake_i2c_receive_count() == 3U);
    CHECK(bus.stats.read_count == 1U);
    CHECK(bus.stats.read_ok == 1U);
    CHECK(bus.stats.read_retries == 2U);
    CHECK(bus.stats.retries == 2U);
    CHECK(bus.stats.timeouts == 2U);
    CHECK(bus.last_error == ESP_OK);
}

static void test_read_retry_bound_and_nack_not_retried(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    static const esp_err_t timeout_script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
        ESP_ERR_TIMEOUT,
    };
    static const esp_err_t nack_script[] = {ESP_ERR_NOT_FOUND, ESP_OK};
    uint8_t data[1] = {0};
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_i2c_set_receive_script(timeout_script, 4U);

    CHECK(iot_i2c_bus_read(&bus, dev, data, sizeof(data), 100) ==
          ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_receive_count() == 3U);
    CHECK(bus.stats.read_count == 1U);
    CHECK(bus.stats.read_fail == 1U);
    CHECK(bus.stats.read_retries == 2U);
    CHECK(bus.stats.retries == 2U);
    CHECK(bus.stats.timeouts == 3U);

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_i2c_set_receive_script(nack_script, 2U);

    CHECK(iot_i2c_bus_read(&bus, dev, data, sizeof(data), 100) ==
          ESP_ERR_NOT_FOUND);
    CHECK(fake_i2c_receive_count() == 1U);
    CHECK(bus.stats.read_retries == 0U);
    CHECK(bus.stats.read_fail == 1U);
    CHECK(bus.stats.timeouts == 0U);
}

static void test_write_read_retries_then_succeeds(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    static const uint8_t reg = 0xD0U;
    static const esp_err_t script[] = {ESP_ERR_TIMEOUT, ESP_OK};
    uint8_t data[1] = {0};
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_i2c_set_transmit_receive_script(script, 2U);

    CHECK(iot_i2c_bus_write_read(&bus, dev, &reg, sizeof(reg),
                                 data, sizeof(data), 100) == ESP_OK);
    CHECK(fake_i2c_transmit_receive_count() == 2U);
    CHECK(bus.stats.write_read_count == 1U);
    CHECK(bus.stats.write_read_ok == 1U);
    CHECK(bus.stats.write_read_retries == 1U);
    CHECK(bus.stats.retries == 1U);
    CHECK(bus.stats.timeouts == 1U);
}

static void test_write_read_retry_bound(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    static const uint8_t reg = 0xD0U;
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
        ESP_ERR_TIMEOUT,
    };
    uint8_t data[1] = {0};
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);
    fake_i2c_set_transmit_receive_script(script, 4U);

    CHECK(iot_i2c_bus_write_read(&bus, dev, &reg, sizeof(reg),
                                 data, sizeof(data), 100) ==
          ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_transmit_receive_count() == 3U);
    CHECK(bus.stats.write_read_count == 1U);
    CHECK(bus.stats.write_read_fail == 1U);
    CHECK(bus.stats.write_read_retries == 2U);
    CHECK(bus.stats.retries == 2U);
    CHECK(bus.stats.timeouts == 3U);
}

static void test_io_argument_validation(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_t empty_bus;
    iot_i2c_bus_config_t config = valid_config();
    static const uint8_t data[1] = {0};
    uint8_t read_data[1] = {0};
    static const esp_err_t ok_script[] = {ESP_OK};
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    memset(&empty_bus, 0, sizeof(empty_bus));
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    dev = add_fake_device(&bus);

    CHECK(iot_i2c_bus_write(NULL, dev, data, sizeof(data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write(&bus, NULL, data, sizeof(data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write(&bus, dev, NULL, sizeof(data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write(&bus, dev, data, 0U, 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write(&bus, dev, data, sizeof(data), -1) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write(&bus, dev, data, sizeof(data),
                            IOT_I2C_BUS_MAX_TIMEOUT_MS + 1) ==
          ESP_ERR_INVALID_ARG);

    CHECK(iot_i2c_bus_read(NULL, dev, read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_read(&bus, NULL, read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_read(&bus, dev, NULL, sizeof(data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_read(&bus, dev, read_data, 0U, 100) ==
          ESP_ERR_INVALID_ARG);

    CHECK(iot_i2c_bus_write_read(NULL, dev, data, sizeof(data),
                                 read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write_read(&bus, NULL, data, sizeof(data),
                                 read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write_read(&bus, dev, NULL, sizeof(data),
                                 read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write_read(&bus, dev, data, 0U,
                                 read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write_read(&bus, dev, data, sizeof(data),
                                 NULL, sizeof(data), 100) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_write_read(&bus, dev, data, sizeof(data),
                                 read_data, 0U, 100) ==
          ESP_ERR_INVALID_ARG);

    CHECK(iot_i2c_bus_write(&empty_bus, dev, data, sizeof(data), 100) ==
          ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_read(&empty_bus, dev, read_data,
                           sizeof(read_data), 100) ==
          ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_write_read(&empty_bus, dev, data, sizeof(data),
                                 read_data, sizeof(read_data), 100) ==
          ESP_ERR_INVALID_STATE);
    CHECK(fake_i2c_transmit_count() == 0U);
    CHECK(fake_i2c_receive_count() == 0U);
    CHECK(fake_i2c_transmit_receive_count() == 0U);

    fake_i2c_set_transmit_script(ok_script, 1U);
    CHECK(iot_i2c_bus_write(&bus, dev, data, sizeof(data), 0) == ESP_OK);
    CHECK(fake_i2c_transmit_count() == 1U);
}

static void test_device_registry_add_remove(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    iot_i2c_bus_health_t health;
    i2c_master_dev_handle_t dev1 = NULL;
    i2c_master_dev_handle_t dev2 = NULL;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);

    CHECK(iot_i2c_bus_add_device(NULL, &dev_config, &dev1) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_add_device(&bus, NULL, &dev1) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, NULL) ==
          ESP_ERR_INVALID_ARG);

    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev1) == ESP_OK);
    CHECK(dev1 != NULL);
    CHECK(bus.device_count == 1U);
    CHECK(bus.stats.device_add_ok == 1U);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_OK);
    CHECK(health.device_count == 1U);

    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev2) == ESP_OK);
    CHECK(bus.device_count == 2U);
    CHECK(bus.stats.device_add_ok == 2U);

    CHECK(iot_i2c_bus_remove_device(NULL, dev1) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_remove_device(&bus, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_remove_device(&bus, dev1) == ESP_OK);
    CHECK(bus.device_count == 1U);
    CHECK(bus.stats.device_remove_ok == 1U);

    CHECK(iot_i2c_bus_remove_device(&bus, dev1) == ESP_ERR_NOT_FOUND);
    CHECK(bus.stats.device_remove_fail == 1U);
    CHECK(iot_i2c_bus_remove_device(&bus, dev2) == ESP_OK);
    CHECK(bus.device_count == 0U);
}

static void test_device_registry_validation_and_capacity(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;
    uint8_t i;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);

    dev_config.device_address = 0x80U;
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) ==
          ESP_ERR_INVALID_ARG);
    dev_config = device_config(0x76U);
    dev_config.dev_addr_length = (i2c_addr_bit_len_t)1;
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) ==
          ESP_ERR_INVALID_ARG);
    dev_config = device_config(0x76U);
    dev_config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) ==
          ESP_ERR_INVALID_ARG);
    dev_config.scl_speed_hz = IOT_I2C_BUS_MAX_SCL_HZ + 1U;
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) ==
          ESP_ERR_INVALID_ARG);
    CHECK(bus.stats.device_add_fail == 4U);
    CHECK(fake_i2c_add_device_count() == 0U);

    dev_config = device_config(0x76U);
    for (i = 0U; i < IOT_I2C_BUS_MAX_DEVICES; ++i) {
        CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);
    }
    CHECK(bus.device_count == IOT_I2C_BUS_MAX_DEVICES);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) ==
          ESP_ERR_NO_MEM);
    CHECK(bus.stats.device_add_fail == 5U);
}

static void test_device_add_failure_is_not_registered(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev = NULL;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_add_device_error(ESP_ERR_NO_MEM);

    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) ==
          ESP_ERR_NO_MEM);
    CHECK(dev == NULL);
    CHECK(bus.device_count == 0U);
    CHECK(bus.stats.device_add_fail == 1U);
    CHECK(bus.last_error == ESP_ERR_NO_MEM);
}

static void test_device_add_null_handle_is_rejected(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev = NULL;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_add_device_null_handle(true);

    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_FAIL);
    CHECK(dev == NULL);
    CHECK(bus.device_count == 0U);
    CHECK(bus.stats.device_add_fail == 1U);
}

static void test_remove_device_hal_failure_keeps_registration(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);

    CHECK(iot_i2c_bus_remove_device(&bus, dev) == ESP_FAIL);
    CHECK(bus.device_count == 1U);
    CHECK(bus.stats.device_remove_fail == 1U);
    CHECK(bus.last_error == ESP_FAIL);
}

static void test_lifecycle_calls_require_ready_bus(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_t empty_bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;
    i2c_master_dev_handle_t unused_dev = NULL;

    reset_bus(&bus);
    memset(&empty_bus, 0, sizeof(empty_bus));
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);

    CHECK(iot_i2c_bus_add_device(&empty_bus, &dev_config, &unused_dev) ==
          ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_remove_device(&empty_bus, dev) ==
          ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_reset(&empty_bus) == ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_rebuild(&empty_bus) == ESP_ERR_INVALID_STATE);
}

static void test_rebuild_null_and_null_handle(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    CHECK(iot_i2c_bus_rebuild(NULL) == ESP_ERR_INVALID_ARG);

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_new_bus_null_handle(true);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_FAIL);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.stats.rebuild_fail == 1U);
}

static void test_deinit_removes_devices_and_retries(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev1;
    i2c_master_dev_handle_t dev2;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev1) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev2) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);

    CHECK(iot_i2c_bus_deinit(&bus) == ESP_FAIL);
    CHECK(bus.initialized);
    CHECK(bus.device_count == 2U);
    CHECK(bus.stats.deinit_fail == 1U);

    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.device_count == 0U);
    CHECK(bus.stats.deinit_ok == 1U);
    CHECK(fake_i2c_remove_device_count() == 3U);
}

static void test_reset_success_and_failure(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_t empty_bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    memset(&empty_bus, 0, sizeof(empty_bus));
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);

    CHECK(iot_i2c_bus_reset(NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_reset(&empty_bus) == ESP_ERR_INVALID_STATE);
    CHECK(fake_i2c_reset_bus_count() == 0U);

    CHECK(iot_i2c_bus_reset(&bus) == ESP_OK);
    CHECK(bus.stats.reset_ok == 1U);
    CHECK(bus.device_count == 1U);
    CHECK(fake_i2c_reset_bus_count() == 1U);

    fake_i2c_set_reset_bus_error(ESP_FAIL);
    CHECK(iot_i2c_bus_reset(&bus) == ESP_FAIL);
    CHECK(bus.stats.reset_fail == 1U);
    CHECK(bus.last_error == ESP_FAIL);
}

static void test_rebuild_requires_no_devices(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);

    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_ERR_INVALID_STATE);
    CHECK(bus.initialized);
    CHECK(bus.device_count == 1U);
    CHECK(bus.stats.rebuild_fail == 1U);
    CHECK(fake_i2c_del_bus_count() == 0U);
    CHECK(fake_i2c_new_bus_count() == 1U);
}

static void test_rebuild_success(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_OK);
    CHECK(bus.initialized);
    CHECK(bus.handle != NULL);
    CHECK(bus.device_count == 0U);
    CHECK(bus.stats.rebuild_ok == 1U);
    CHECK(bus.config.sda_gpio == 2);
    CHECK(fake_i2c_del_bus_count() == 1U);
    CHECK(fake_i2c_new_bus_count() == 2U);
}

static void test_rebuild_delete_failure_keeps_state(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_del_bus_error(ESP_FAIL);

    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_FAIL);
    CHECK(bus.initialized);
    CHECK(bus.handle != NULL);
    CHECK(bus.stats.rebuild_fail == 1U);
    CHECK(fake_i2c_del_bus_count() == 1U);
    CHECK(fake_i2c_new_bus_count() == 1U);
}

static void test_rebuild_create_failure_can_reinit(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    fake_i2c_set_new_bus_error(ESP_ERR_NO_MEM);

    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_ERR_NO_MEM);
    CHECK(!bus.initialized);
    CHECK(bus.handle == NULL);
    CHECK(bus.stats.rebuild_fail == 1U);
    CHECK(bus.last_error == ESP_ERR_NO_MEM);
    CHECK(fake_i2c_del_bus_count() == 1U);
    CHECK(fake_i2c_new_bus_count() == 2U);

    fake_i2c_set_new_bus_error(ESP_OK);
    CHECK(iot_i2c_bus_init(&bus, &config) == ESP_OK);
    CHECK(bus.initialized);
    CHECK(fake_i2c_new_bus_count() == 3U);
}

static void test_attach_wraps_existing_bus(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev = NULL;
    iot_i2c_bus_health_t health;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), &config) == ESP_OK);
    CHECK(bus.initialized);
    CHECK(bus.handle == fake_i2c_bus());
    CHECK(bus.lock != NULL);
    CHECK(!bus.owns_handle);
    CHECK(fake_i2c_new_bus_count() == 0U);
    CHECK(iot_i2c_bus_get_health(&bus, &health) == ESP_OK);
    CHECK(health.bus_ready);
    CHECK(iot_i2c_bus_probe(&bus, 0x76U, 100) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(bus.lock == NULL);
    CHECK(!bus.initialized);
    CHECK(fake_i2c_del_bus_count() == 0U);
    CHECK(fake_i2c_remove_device_count() == 1U);
}

static void test_attach_validation(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    iot_i2c_bus_config_t bad_config = valid_config();

    reset_bus(&bus);
    CHECK(iot_i2c_bus_attach(NULL, fake_i2c_bus(), &config) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_attach(&bus, NULL, &config) == ESP_ERR_INVALID_ARG);
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), NULL) ==
          ESP_ERR_INVALID_ARG);

    bad_config.sda_gpio = bad_config.scl_gpio;
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), &bad_config) ==
          ESP_ERR_INVALID_ARG);
    CHECK(!bus.initialized);
    CHECK(bus.lock == NULL);
    CHECK(fake_semphr_create_count() == 0U);

    fake_semphr_set_create_null(true);
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), &config) ==
          ESP_ERR_NO_MEM);
    CHECK(!bus.initialized);
    CHECK(bus.lock == NULL);

    fake_semphr_set_create_null(false);
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), &config) == ESP_OK);
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), &config) ==
          ESP_ERR_INVALID_STATE);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
}

static void test_attach_rebuild_rejected(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_master_bus_handle_t handle;

    reset_bus(&bus);
    handle = fake_i2c_bus();
    CHECK(iot_i2c_bus_attach(&bus, handle, &config) == ESP_OK);
    CHECK(iot_i2c_bus_rebuild(&bus) == ESP_ERR_NOT_SUPPORTED);
    CHECK(bus.stats.rebuild_fail == 1U);
    CHECK(bus.initialized);
    CHECK(bus.handle == handle);
    CHECK(fake_i2c_del_bus_count() == 0U);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
}

static void test_attach_deinit_retries_device_removal(void)
{
    iot_i2c_bus_t bus;
    iot_i2c_bus_config_t config = valid_config();
    i2c_device_config_t dev_config = device_config(0x76U);
    i2c_master_dev_handle_t dev = NULL;

    reset_bus(&bus);
    CHECK(iot_i2c_bus_attach(&bus, fake_i2c_bus(), &config) == ESP_OK);
    CHECK(iot_i2c_bus_add_device(&bus, &dev_config, &dev) == ESP_OK);

    fake_i2c_set_remove_device_error(ESP_FAIL);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_FAIL);
    CHECK(bus.initialized);
    CHECK(bus.device_count == 1U);

    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_i2c_bus_deinit(&bus) == ESP_OK);
    CHECK(!bus.initialized);
    CHECK(fake_i2c_del_bus_count() == 0U);
}

int main(void)
{
    test_init_validation();
    test_init_success_and_reinit_rejected();
    test_init_failure_is_not_published();
    test_init_lock_failure_is_not_published();
    test_init_success_without_handle_is_rejected();
    test_probe_results_and_stats();
    test_probe_argument_validation();
    test_deinit_retries_after_failure();
    test_deinit_recovers_missing_handle();
    test_health_snapshot();
    test_lock_unlock_recursive();
    test_lock_timeout_is_bounded();
    test_internal_operations_use_lock();
    test_operations_propagate_lock_timeout();
    test_deinit_deletes_lock();
    test_rebuild_keeps_lock();
    test_deinit_after_rebuild_failure_deletes_lock();
    test_write_is_single_attempt();
    test_read_retries_timeout_then_succeeds();
    test_read_retry_bound_and_nack_not_retried();
    test_write_read_retries_then_succeeds();
    test_write_read_retry_bound();
    test_io_argument_validation();
    test_device_registry_add_remove();
    test_device_registry_validation_and_capacity();
    test_device_add_failure_is_not_registered();
    test_device_add_null_handle_is_rejected();
    test_remove_device_hal_failure_keeps_registration();
    test_lifecycle_calls_require_ready_bus();
    test_rebuild_null_and_null_handle();
    test_deinit_removes_devices_and_retries();
    test_reset_success_and_failure();
    test_rebuild_requires_no_devices();
    test_rebuild_success();
    test_rebuild_delete_failure_keeps_state();
    test_rebuild_create_failure_can_reinit();
    test_attach_wraps_existing_bus();
    test_attach_validation();
    test_attach_rebuild_rejected();
    test_attach_deinit_retries_device_removal();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }

    printf("all iot_i2c_bus tests passed\n");
    return 0;
}
