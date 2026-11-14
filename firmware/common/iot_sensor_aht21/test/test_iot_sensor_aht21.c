#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "fake_i2c.h"
#include "fake_semphr.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_aht21.h"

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

static void sample_poison(iot_aht21_sample_t *sample)
{
    sample->temperature_c = 123.0f;
    sample->humidity_pct = 456.0f;
}

static bool sample_poisoned(const iot_aht21_sample_t *sample)
{
    return sample->temperature_c == 123.0f &&
           sample->humidity_pct == 456.0f;
}

static void test_crc_known_vector(void)
{
    static const uint8_t frame[] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U,
    };

    CHECK(iot_aht21_crc8(frame, sizeof(frame)) == 0x23U);
    CHECK(iot_aht21_crc8(frame, 0U) == 0xFFU);
    CHECK(iot_aht21_crc8(NULL, 0U) == 0xFFU);
    CHECK(iot_aht21_crc8(NULL, 6U) == 0x00U);
}

static void test_frame_crc_validation(void)
{
    static const uint8_t good[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };
    uint8_t bad[IOT_AHT21_FRAME_SIZE];

    CHECK(iot_aht21_frame_crc_valid(good));
    CHECK(!iot_aht21_frame_crc_valid(NULL));

    memcpy(bad, good, sizeof(bad));
    bad[IOT_AHT21_FRAME_SIZE - 1U] ^= 0x01U;
    CHECK(!iot_aht21_frame_crc_valid(bad));

    memcpy(bad, good, sizeof(bad));
    bad[2] ^= 0x80U;
    CHECK(!iot_aht21_frame_crc_valid(bad));
}

static void test_decode_25c_50rh(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 25.0f));
    CHECK(near(sample.humidity_pct, 50.0f));
}

static void test_decode_negative_temperature(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x33U, 0x33U, 0x33U, 0x33U, 0x33U, 0x3FU,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, -10.0f));
    CHECK(near(sample.humidity_pct, 20.0f));
}

static void test_decode_rejects_busy(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x98U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0xCFU,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_uncalibrated(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x10U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0xF9U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_bad_crc(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x24U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_ERR_CRC);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_out_of_range(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x35U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_ERR_RANGE);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_null(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };
    iot_aht21_sample_t sample;

    CHECK(iot_aht21_decode_frame(NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_aht21_decode_frame(frame, NULL) ==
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

static iot_aht21_config_t driver_config(void)
{
    iot_aht21_config_t config = {
        .bus = &s_bus,
        .address = 0U,
        .scl_speed_hz = 0U,
        .timeout_ms = 0U,
    };

    return config;
}

static void set_frame(const uint8_t frame[IOT_AHT21_FRAME_SIZE])
{
    fake_i2c_set_aht21_data(frame, IOT_AHT21_FRAME_SIZE);
}

static void set_good_frame(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };

    set_frame(frame);
}

static void setup_bus_and_profile(void)
{
    iot_i2c_bus_config_t config = bus_config();

    fake_i2c_reset();
    fake_semphr_reset();
    fake_esp_timer_reset();
    memset(&s_bus, 0, sizeof(s_bus));
    CHECK(iot_i2c_bus_init(&s_bus, &config) == ESP_OK);
    fake_i2c_set_profile(FAKE_I2C_PROFILE_AHT21);
    set_good_frame();
}

static void teardown(iot_aht21_handle_t handle)
{
    if (handle != NULL) {
        (void)iot_aht21_deinit(handle);
    }
    (void)iot_i2c_bus_deinit(&s_bus);
}

static void test_init_success(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    CHECK(fake_i2c_add_device_count() == 1U);
    CHECK(fake_i2c_transmit_count() == 1U);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    teardown(handle);
}

static void test_init_validation(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(iot_aht21_init(&config, NULL) == ESP_ERR_INVALID_ARG);

    config.bus = NULL;
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.address = 0x80U;
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.timeout_ms = IOT_AHT21_TIMEOUT_MS_MAX + 1U;
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(handle == NULL);
    CHECK(fake_i2c_add_device_count() == 0U);
    teardown(NULL);
}

static void test_init_add_device_failure(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_add_device_error(ESP_ERR_NO_MEM);
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_NO_MEM);
    CHECK(handle == NULL);
    CHECK(fake_i2c_transmit_count() == 0U);
    teardown(NULL);
}

static void test_init_command_failure_rolls_back(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    static const esp_err_t script[] = {ESP_ERR_TIMEOUT};

    setup_bus_and_profile();
    fake_i2c_set_transmit_script(script, 1U);
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_TIMEOUT);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_probe_failure_rolls_back(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_aht21_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_probe_results(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    CHECK(iot_aht21_probe(handle) == ESP_OK);
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_aht21_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_aht21_probe(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_success_updates_health(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    CHECK(iot_aht21_read(handle, &sample) == ESP_OK);
    CHECK(near(sample.temperature_c, 25.0f));
    CHECK(near(sample.humidity_pct, 50.0f));
    CHECK(fake_i2c_transmit_count() == 2U);
    CHECK(fake_i2c_receive_count() == 1U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_ok == 1U);
    CHECK(health.read_fail == 0U);
    CHECK(health.online);
    CHECK(health.last_sample_us > 0U);
    teardown(handle);
}

static void test_read_validation(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;

    setup_bus_and_profile();
    CHECK(iot_aht21_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    CHECK(iot_aht21_read(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_rejects_bad_crc(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x24U,
    };
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    set_frame(frame);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_INVALID_CRC);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.crc_errors == 1U);
    CHECK(health.read_fail == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_read_rejects_uncalibrated(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x10U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0xF9U,
    };
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    set_frame(frame);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_INVALID_STATE);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_NOT_READY);
    teardown(handle);
}

static void test_read_rejects_out_of_range(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x35U,
    };
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    set_frame(frame);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_INVALID_RESPONSE);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_RANGE);
    teardown(handle);
}

static void test_read_busy_timeout_is_bounded(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x98U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0xCFU,
    };
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    set_frame(frame);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_receive_count() == 10U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.read_fail == 1U);
    teardown(handle);
}

static void test_read_receive_timeout(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    fake_i2c_set_receive_script(script, 3U);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_receive_count() == 3U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    teardown(handle);
}

static void test_read_trigger_failure(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;
    static const esp_err_t script[] = {ESP_ERR_NOT_FOUND};

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_script(script, 1U);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_NOT_FOUND);
    CHECK(fake_i2c_receive_count() == 0U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    teardown(handle);
}

static void test_recover_success(void)
{
    static const uint8_t bad[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x24U,
    };
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_aht21_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    set_frame(bad);
    CHECK(iot_aht21_read(handle, &sample) == ESP_ERR_INVALID_CRC);
    set_good_frame();
    CHECK(iot_aht21_recover(handle) == ESP_OK);
    CHECK(fake_i2c_reset_bus_count() == 1U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 1U);
    CHECK(health.online);
    teardown(handle);
}

static void test_recover_failure(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_FAIL);
    CHECK(iot_aht21_recover(handle) == ESP_FAIL);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(!health.online);
    CHECK(iot_aht21_recover(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_recover_timeout(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_ERR_TIMEOUT);
    CHECK(iot_aht21_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_deinit_retries_after_remove_failure(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);
    CHECK(iot_aht21_deinit(handle) == ESP_FAIL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    CHECK(iot_aht21_get_health(handle, &health) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_aht21_deinit(handle) == ESP_OK);
    CHECK(iot_aht21_deinit(NULL) == ESP_ERR_INVALID_ARG);
    teardown(NULL);
}

static void test_get_health_validation(void)
{
    iot_aht21_config_t config = driver_config();
    iot_aht21_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_aht21_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_aht21_init(&config, &handle) == ESP_OK);
    CHECK(iot_aht21_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

int main(void)
{
    test_crc_known_vector();
    test_frame_crc_validation();
    test_decode_25c_50rh();
    test_decode_negative_temperature();
    test_decode_rejects_busy();
    test_decode_rejects_uncalibrated();
    test_decode_rejects_bad_crc();
    test_decode_rejects_out_of_range();
    test_decode_rejects_null();
    test_init_success();
    test_init_validation();
    test_init_add_device_failure();
    test_init_command_failure_rolls_back();
    test_init_probe_failure_rolls_back();
    test_probe_results();
    test_read_success_updates_health();
    test_read_validation();
    test_read_rejects_bad_crc();
    test_read_rejects_uncalibrated();
    test_read_rejects_out_of_range();
    test_read_busy_timeout_is_bounded();
    test_read_receive_timeout();
    test_read_trigger_failure();
    test_recover_success();
    test_recover_failure();
    test_recover_timeout();
    test_deinit_retries_after_remove_failure();
    test_get_health_validation();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }

    printf("all iot_sensor_aht21 tests passed\n");
    return 0;
}
