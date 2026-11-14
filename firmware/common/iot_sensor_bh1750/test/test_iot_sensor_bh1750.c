#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "fake_i2c.h"
#include "fake_semphr.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_bh1750.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static bool near(float actual, float expected)
{
    return fabsf(actual - expected) < 0.01f;
}

static void test_decode_raw_zero(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(0U, &sample) == IOT_SENSOR_OK);
    CHECK(sample.lux == 0.0f);
    CHECK(!sample.saturated);
}

static void test_decode_raw_one_count(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(1U, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 0.8333f));
    CHECK(!sample.saturated);
}

static void test_decode_raw_typical(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(1234U, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 1028.3333f));
    CHECK(!sample.saturated);
}

static void test_decode_raw_saturated(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(IOT_BH1750_RAW_SATURATED, &sample) ==
          IOT_SENSOR_OK);
    CHECK(near(sample.lux, IOT_BH1750_LUX_MAX));
    CHECK(sample.saturated);
}

static void test_decode_raw_below_saturation(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(0xFFFEU, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 54611.6667f));
    CHECK(!sample.saturated);
}

static void test_decode_raw_rejects_null(void)
{
    CHECK(iot_bh1750_decode_raw(1234U, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_decode_frame_byte_order(void)
{
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0x04U, 0xD2U};
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 1028.3333f));
    CHECK(!sample.saturated);
}

static void test_decode_frame_zero(void)
{
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0x00U, 0x00U};
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(sample.lux == 0.0f);
    CHECK(!sample.saturated);
}

static void test_decode_frame_saturated(void)
{
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0xFFU, 0xFFU};
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, IOT_BH1750_LUX_MAX));
    CHECK(sample.saturated);
}

static void test_decode_frame_rejects_null(void)
{
    iot_bh1750_sample_t sample;
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0x00U, 0x00U};

    CHECK(iot_bh1750_decode_frame(NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bh1750_decode_frame(frame, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static iot_i2c_bus_t s_bus;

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

static iot_bh1750_config_t driver_config(void)
{
    iot_bh1750_config_t config = {
        .bus = &s_bus,
        .address = 0U,
        .scl_speed_hz = 0U,
        .timeout_ms = 0U,
        .mode = IOT_BH1750_MODE_CONTINUOUS_H,
    };

    return config;
}

static void set_raw_data(uint16_t raw)
{
    uint8_t data[IOT_BH1750_FRAME_SIZE] = {
        (uint8_t)(raw >> 8),
        (uint8_t)(raw & 0xFFU),
    };

    fake_i2c_set_bh1750_data(data);
}

static void setup_bus_and_profile(void)
{
    iot_i2c_bus_config_t config = bus_config();

    fake_i2c_reset();
    fake_semphr_reset();
    fake_esp_timer_reset();
    memset(&s_bus, 0, sizeof(s_bus));
    CHECK(iot_i2c_bus_init(&s_bus, &config) == ESP_OK);
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BH1750);
    set_raw_data(0U);
}

static void teardown(iot_bh1750_handle_t handle)
{
    if (handle != NULL) {
        (void)iot_bh1750_deinit(handle);
    }
    (void)iot_i2c_bus_deinit(&s_bus);
}

static void sample_poison(iot_bh1750_sample_t *sample)
{
    sample->lux = 123.0f;
    sample->saturated = true;
}

static bool sample_poisoned(const iot_bh1750_sample_t *sample)
{
    return sample->lux == 123.0f && sample->saturated;
}

static void test_lifecycle_init_success(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    CHECK(fake_i2c_add_device_count() == 1U);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(fake_i2c_transmit_count() == 0U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    teardown(handle);
}

static void test_lifecycle_init_validation(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(iot_bh1750_init(&config, NULL) == ESP_ERR_INVALID_ARG);

    config.bus = NULL;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.address = 0x80U;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MAX_SCL_HZ + 1U;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.timeout_ms = IOT_BH1750_TIMEOUT_MS_MAX + 1U;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.mode = (iot_bh1750_mode_t)2;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    CHECK(handle == NULL);
    CHECK(fake_i2c_add_device_count() == 0U);
    teardown(NULL);
}

static void test_lifecycle_init_add_device_failure(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_add_device_error(ESP_ERR_NO_MEM);
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_NO_MEM);
    CHECK(handle == NULL);
    CHECK(fake_i2c_probe_count() == 0U);
    teardown(NULL);
}

static void test_lifecycle_init_probe_failure_rolls_back(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_bh1750_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_lifecycle_probe_results(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    CHECK(iot_bh1750_probe(handle) == ESP_OK);

    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_bh1750_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(!health.online);

    fake_i2c_set_probe_error(ESP_ERR_TIMEOUT);
    CHECK(iot_bh1750_probe(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(iot_bh1750_probe(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_lifecycle_read_continuous_success(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    set_raw_data(0x04D2U);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_OK);
    CHECK(near(sample.lux, 1028.3333f));
    CHECK(!sample.saturated);
    CHECK(fake_i2c_transmit_count() == 1U);
    CHECK(fake_i2c_last_transmit_byte() == IOT_BH1750_CMD_CONT_H);
    CHECK(fake_i2c_last_transmit_size() == 1U);
    CHECK(fake_i2c_receive_count() == 1U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_ok == 1U);
    CHECK(health.read_fail == 0U);
    CHECK(health.online);
    CHECK(health.last_sample_us > 0U);
    teardown(handle);
}

static void test_lifecycle_read_one_shot(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;

    setup_bus_and_profile();
    config.mode = IOT_BH1750_MODE_ONE_SHOT_H;
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    set_raw_data(0U);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_OK);
    CHECK(sample.lux == 0.0f);
    CHECK(!sample.saturated);
    CHECK(fake_i2c_last_transmit_byte() == IOT_BH1750_CMD_ONE_H);
    teardown(handle);
}

static void test_lifecycle_read_saturated_is_valid(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    set_raw_data(IOT_BH1750_RAW_SATURATED);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_OK);
    CHECK(near(sample.lux, IOT_BH1750_LUX_MAX));
    CHECK(sample.saturated);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_ok == 1U);
    CHECK(health.last_sample_us > 0U);
    teardown(handle);
}

static void test_lifecycle_read_validation(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;

    setup_bus_and_profile();
    CHECK(iot_bh1750_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    CHECK(iot_bh1750_read(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_lifecycle_read_trigger_timeout(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;
    iot_driver_health_t health;
    static const esp_err_t script[] = {ESP_ERR_TIMEOUT};

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    sample_poison(&sample);
    fake_i2c_set_transmit_script(script, 1U);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(sample_poisoned(&sample));
    CHECK(fake_i2c_receive_count() == 0U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.read_fail == 1U);
    teardown(handle);
}

static void test_lifecycle_read_receive_timeout_is_bounded(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;
    iot_driver_health_t health;
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    sample_poison(&sample);
    fake_i2c_set_receive_script(script, 3U);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(sample_poisoned(&sample));
    CHECK(fake_i2c_receive_count() == 3U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    teardown(handle);
}

static void test_lifecycle_read_receive_bus_error(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;
    iot_driver_health_t health;
    static const esp_err_t script[] = {ESP_FAIL};

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    fake_i2c_set_receive_script(script, 1U);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_FAIL);
    CHECK(fake_i2c_receive_count() == 1U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    teardown(handle);
}

static void test_lifecycle_recover_success(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_bh1750_sample_t sample;
    iot_driver_health_t health;
    static const esp_err_t script[] = {ESP_FAIL};

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    fake_i2c_set_receive_script(script, 1U);
    CHECK(iot_bh1750_read(handle, &sample) == ESP_FAIL);
    CHECK(iot_bh1750_recover(handle) == ESP_OK);
    CHECK(fake_i2c_reset_bus_count() == 1U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 1U);
    CHECK(health.online);
    CHECK(health.last_error == IOT_SENSOR_OK);
    CHECK(health.consecutive_failures == 0U);
    teardown(handle);
}

static void test_lifecycle_recover_reset_bus_error(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_FAIL);
    CHECK(iot_bh1750_recover(handle) == ESP_FAIL);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(!health.online);
    CHECK(health.bus_errors == 1U);
    CHECK(iot_bh1750_recover(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_lifecycle_recover_reset_timeout(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_ERR_TIMEOUT);
    CHECK(iot_bh1750_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_lifecycle_recover_probe_error(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_bh1750_recover(handle) == ESP_ERR_NOT_FOUND);
    CHECK(fake_i2c_reset_bus_count() == 1U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.bus_errors == 1U);
    teardown(handle);
}

static void test_lifecycle_deinit_retries_after_remove_failure(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);
    CHECK(iot_bh1750_deinit(handle) == ESP_FAIL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    CHECK(iot_bh1750_get_health(handle, &health) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_bh1750_deinit(handle) == ESP_OK);
    CHECK(iot_bh1750_deinit(NULL) == ESP_ERR_INVALID_ARG);
    teardown(NULL);
}

static void test_lifecycle_get_health_validation(void)
{
    iot_bh1750_config_t config = driver_config();
    iot_bh1750_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bh1750_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_bh1750_init(&config, &handle) == ESP_OK);
    CHECK(iot_bh1750_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

int main(void)
{
    test_decode_raw_zero();
    test_decode_raw_one_count();
    test_decode_raw_typical();
    test_decode_raw_saturated();
    test_decode_raw_below_saturation();
    test_decode_raw_rejects_null();
    test_decode_frame_byte_order();
    test_decode_frame_zero();
    test_decode_frame_saturated();
    test_decode_frame_rejects_null();
    test_lifecycle_init_success();
    test_lifecycle_init_validation();
    test_lifecycle_init_add_device_failure();
    test_lifecycle_init_probe_failure_rolls_back();
    test_lifecycle_probe_results();
    test_lifecycle_read_continuous_success();
    test_lifecycle_read_one_shot();
    test_lifecycle_read_saturated_is_valid();
    test_lifecycle_read_validation();
    test_lifecycle_read_trigger_timeout();
    test_lifecycle_read_receive_timeout_is_bounded();
    test_lifecycle_read_receive_bus_error();
    test_lifecycle_recover_success();
    test_lifecycle_recover_reset_bus_error();
    test_lifecycle_recover_reset_timeout();
    test_lifecycle_recover_probe_error();
    test_lifecycle_deinit_retries_after_remove_failure();
    test_lifecycle_get_health_validation();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }

    printf("all iot_sensor_bh1750 tests passed\n");
    return 0;
}
