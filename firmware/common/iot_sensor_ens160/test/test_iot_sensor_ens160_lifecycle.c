#include <stdio.h>
#include <string.h>

#include "fake_i2c.h"
#include "fake_semphr.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_ens160.h"

static int s_failures;
static iot_i2c_bus_t s_bus;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static iot_i2c_bus_config_t bus_config(void)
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

static iot_ens160_config_t driver_config(void)
{
    iot_ens160_config_t config = {
        .bus = &s_bus,
        .address = 0U,
        .scl_speed_hz = 0U,
        .timeout_ms = 0U,
    };

    return config;
}

static void setup_bus_and_profile(void)
{
    iot_i2c_bus_config_t config = bus_config();

    fake_i2c_reset();
    fake_semphr_reset();
    memset(&s_bus, 0, sizeof(s_bus));
    CHECK(iot_i2c_bus_init(&s_bus, &config) == ESP_OK);
    fake_i2c_set_profile(FAKE_I2C_PROFILE_ENS160);
    fake_i2c_set_ens160_part_id(IOT_ENS160_PART_ID);
    fake_i2c_set_ens160_status(0x81U);
    fake_i2c_set_ens160_measurement(3U, 456U, 789U);
}

static void teardown(iot_ens160_handle_t handle)
{
    if (handle != NULL) {
        (void)iot_ens160_deinit(handle);
    }
    (void)iot_i2c_bus_deinit(&s_bus);
}

static void test_init_success(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    CHECK(fake_i2c_add_device_count() == 1U);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(fake_i2c_transmit_count() == 1U);
    CHECK(fake_i2c_transmit_receive_count() == 2U);
    CHECK(fake_i2c_get_ens160_op_mode() == 0x02U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    CHECK(health.last_error == IOT_SENSOR_OK);
    teardown(handle);
}

static void test_init_defaults(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(fake_i2c_last_probe_address() == IOT_ENS160_I2C_ADDR_DEFAULT);
    CHECK(fake_i2c_last_probe_timeout_ms() ==
          (int)IOT_ENS160_TIMEOUT_MS_DEFAULT);
    teardown(handle);
}

static void test_init_validation(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ens160_init(&config, NULL) == ESP_ERR_INVALID_ARG);

    config.bus = NULL;
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.address = 0x80U;
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MAX_SCL_HZ + 1U;
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.timeout_ms = IOT_ENS160_TIMEOUT_MS_MAX + 1U;
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(handle == NULL);
    teardown(NULL);
}

static void test_init_add_device_failure(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_add_device_error(ESP_FAIL);
    CHECK(iot_ens160_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    teardown(NULL);
}

static void test_init_rejects_wrong_part_id(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_ens160_part_id(0x0000U);
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_part_id_timeout_rolls_back(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_register_error(0x00U, ESP_ERR_TIMEOUT);
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_TIMEOUT);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_probe_nack_rolls_back(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_transmit_receive_count() == 0U);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_op_mode_write_failure_rolls_back(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_write_register_error(0x10U, ESP_FAIL);
    CHECK(iot_ens160_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_op_mode_readback_mismatch_rolls_back(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_write_register_ignore(0x10U, true);
    CHECK(iot_ens160_init(&config, &handle) == ESP_ERR_INVALID_RESPONSE);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_probe_results(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_probe(handle) == ESP_OK);

    fake_i2c_set_ens160_part_id(0x0000U);
    CHECK(iot_ens160_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_CHIP_ID);

    fake_i2c_set_ens160_part_id(IOT_ENS160_PART_ID);
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_ens160_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(iot_ens160_probe(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_success_updates_health(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_read(handle, &sample) == ESP_OK);
    CHECK(sample.valid);
    CHECK(!sample.data_error);
    CHECK(sample.aqi == 3U);
    CHECK(sample.tvoc_ppb == 456U);
    CHECK(sample.eco2_ppm == 789U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_ok == 1U);
    CHECK(health.read_fail == 0U);
    CHECK(health.online);
    CHECK(health.last_sample_us > 0U);
    teardown(handle);
}

static void test_read_validation(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ens160_read(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_not_ready_preserves_output(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample = {111U, 222U, 3U, true, false};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_ens160_status(0x80U);
    CHECK(iot_ens160_read(handle, &sample) == ESP_ERR_INVALID_STATE);
    CHECK(sample.eco2_ppm == 111U);
    CHECK(sample.tvoc_ppb == 222U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_NOT_READY);
    CHECK(health.read_fail == 1U);
    teardown(handle);
}

static void test_read_stater_is_invalid_response(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_ens160_status(0xC1U);
    CHECK(iot_ens160_read(handle, &sample) == ESP_ERR_INVALID_RESPONSE);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_PROTOCOL);
    teardown(handle);
}

static void test_read_reserved_aqi_is_invalid_response(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_ens160_measurement(6U, 0U, 0U);
    CHECK(iot_ens160_read(handle, &sample) == ESP_ERR_INVALID_RESPONSE);
    teardown(handle);
}

static void test_read_timeout_updates_health(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample = {111U, 222U, 3U, true, false};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_ens160_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(sample.eco2_ppm == 111U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.read_fail == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_read_bus_error_updates_health(void)
{
    static const esp_err_t script[] = {ESP_FAIL};
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_ens160_sample_t sample = {111U, 222U, 3U, true, false};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 1U);
    CHECK(iot_ens160_read(handle, &sample) == ESP_FAIL);
    CHECK(sample.eco2_ppm == 111U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_set_temp_humidity_encoding(void)
{
    static const uint8_t expected[4] = {0x8AU, 0x4AU, 0x00U, 0x64U};
    uint8_t actual[4];
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_set_temp_humidity(handle, 25.0f, 50.0f) == ESP_OK);
    fake_i2c_get_ens160_compensation(actual);
    CHECK(memcmp(actual, expected, sizeof(actual)) == 0);
    teardown(handle);
}

static void test_set_temp_humidity_validation(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_set_temp_humidity(NULL, 25.0f, 50.0f) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_ens160_set_temp_humidity(handle, -40.1f, 50.0f) ==
          ESP_ERR_INVALID_ARG);
    CHECK(iot_ens160_set_temp_humidity(handle, 25.0f, 100.1f) ==
          ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_set_temp_humidity_write_failure(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_write_register_error(0x13U, ESP_FAIL);
    CHECK(iot_ens160_set_temp_humidity(handle, 25.0f, 50.0f) == ESP_FAIL);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_recover_success(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_recover(handle) == ESP_OK);
    CHECK(fake_i2c_reset_bus_count() == 1U);
    CHECK(fake_i2c_get_ens160_op_mode() == 0x02U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 1U);
    CHECK(health.online);
    teardown(handle);
}

static void test_recover_failure(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_FAIL);
    CHECK(iot_ens160_recover(handle) == ESP_FAIL);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(!health.online);
    CHECK(iot_ens160_recover(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_recover_rejects_wrong_part_id(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_ens160_part_id(0x0000U);
    CHECK(iot_ens160_recover(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_CHIP_ID);
    CHECK(!health.online);
    teardown(handle);
}

static void test_recover_op_mode_read_failure(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_register_error(0x10U, ESP_ERR_TIMEOUT);
    CHECK(iot_ens160_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_deinit_retries_after_remove_failure(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);
    CHECK(iot_ens160_deinit(handle) == ESP_FAIL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    CHECK(iot_ens160_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_ens160_deinit(handle) == ESP_OK);
    CHECK(iot_ens160_deinit(NULL) == ESP_ERR_INVALID_ARG);
    teardown(NULL);
}

static void test_get_health_validation(void)
{
    iot_ens160_config_t config = driver_config();
    iot_ens160_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_ens160_init(&config, &handle) == ESP_OK);
    CHECK(iot_ens160_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ens160_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

int main(void)
{
    test_init_success();
    test_init_defaults();
    test_init_validation();
    test_init_add_device_failure();
    test_init_rejects_wrong_part_id();
    test_init_part_id_timeout_rolls_back();
    test_init_probe_nack_rolls_back();
    test_init_op_mode_write_failure_rolls_back();
    test_init_op_mode_readback_mismatch_rolls_back();
    test_probe_results();
    test_read_success_updates_health();
    test_read_validation();
    test_read_not_ready_preserves_output();
    test_read_stater_is_invalid_response();
    test_read_reserved_aqi_is_invalid_response();
    test_read_timeout_updates_health();
    test_read_bus_error_updates_health();
    test_set_temp_humidity_encoding();
    test_set_temp_humidity_validation();
    test_set_temp_humidity_write_failure();
    test_recover_success();
    test_recover_failure();
    test_recover_rejects_wrong_part_id();
    test_recover_op_mode_read_failure();
    test_deinit_retries_after_remove_failure();
    test_get_health_validation();

    if (s_failures != 0) {
        printf("%d CHECK(s) failed\n", s_failures);
        return 1;
    }
    printf("all iot_sensor_ens160 lifecycle checks passed\n");
    return 0;
}
