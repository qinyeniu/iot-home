#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fake_i2c.h"
#include "fake_semphr.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_bmp280.h"

static int s_failures;
static iot_i2c_bus_t s_bus;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static bool near(float actual, float expected, float tolerance)
{
    return fabsf(actual - expected) <= tolerance;
}

static void put_u16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)(value >> 8);
}

static void load_datasheet_calibration(uint8_t raw[IOT_BMP280_CALIBRATION_SIZE])
{
    put_u16(&raw[0], 27504U);
    put_u16(&raw[2], (uint16_t)26435);
    put_u16(&raw[4], (uint16_t)-1000);
    put_u16(&raw[6], 36477U);
    put_u16(&raw[8], (uint16_t)-10685);
    put_u16(&raw[10], 3024U);
    put_u16(&raw[12], 2855U);
    put_u16(&raw[14], 140U);
    put_u16(&raw[16], (uint16_t)-7);
    put_u16(&raw[18], 15500U);
    put_u16(&raw[20], (uint16_t)-14600);
    put_u16(&raw[22], 6000U);
}

static void encode_measurement(int32_t adc_pressure, int32_t adc_temperature,
                               uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE])
{
    raw[0] = (uint8_t)((adc_pressure >> 12) & 0xFF);
    raw[1] = (uint8_t)((adc_pressure >> 4) & 0xFF);
    raw[2] = (uint8_t)((adc_pressure & 0x0F) << 4);
    raw[3] = (uint8_t)((adc_temperature >> 12) & 0xFF);
    raw[4] = (uint8_t)((adc_temperature >> 4) & 0xFF);
    raw[5] = (uint8_t)((adc_temperature & 0x0F) << 4);
}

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

static iot_bmp280_config_t driver_config(void)
{
    iot_bmp280_config_t config = {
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
    uint8_t calibration[IOT_BMP280_CALIBRATION_SIZE];
    uint8_t measurement[IOT_BMP280_MEASUREMENT_SIZE];

    fake_i2c_reset();
    fake_semphr_reset();
    memset(&s_bus, 0, sizeof(s_bus));
    CHECK(iot_i2c_bus_init(&s_bus, &config) == ESP_OK);
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);

    load_datasheet_calibration(calibration);
    fake_i2c_set_bmp280_calibration(calibration);
    encode_measurement(415148, 519888, measurement);
    fake_i2c_set_bmp280_measurement(measurement);
}

static void teardown(iot_bmp280_handle_t handle)
{
    if (handle != NULL) {
        (void)iot_bmp280_deinit(handle);
    }
    (void)iot_i2c_bus_deinit(&s_bus);
}

static void test_init_success(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    CHECK(fake_i2c_add_device_count() == 1U);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(fake_i2c_transmit_receive_count() == 2U);
    CHECK(fake_i2c_transmit_count() == 2U);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    CHECK(health.last_error == IOT_SENSOR_OK);
    teardown(handle);
}

static void test_init_defaults(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(fake_i2c_last_probe_address() == IOT_BMP280_I2C_ADDR_DEFAULT);
    CHECK(fake_i2c_last_probe_timeout_ms() ==
          (int)IOT_BMP280_TIMEOUT_MS_DEFAULT);
    teardown(handle);
}

static void test_init_alternate_address(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    config.address = IOT_BMP280_I2C_ADDR_ALT;
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(fake_i2c_last_probe_address() == IOT_BMP280_I2C_ADDR_ALT);
    teardown(handle);
}

static void test_init_validation(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(iot_bmp280_init(&config, NULL) == ESP_ERR_INVALID_ARG);

    config.bus = NULL;
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.address = 0x80U;
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MAX_SCL_HZ + 1U;
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.timeout_ms = IOT_BMP280_TIMEOUT_MS_MAX + 1U;
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(handle == NULL);
    CHECK(fake_i2c_add_device_count() == 0U);
    teardown(NULL);
}

static void test_init_add_device_failure(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_add_device_error(ESP_ERR_NO_MEM);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_NO_MEM);
    CHECK(handle == NULL);
    CHECK(fake_i2c_transmit_receive_count() == 0U);
    teardown(NULL);
}

static void test_init_rejects_wrong_chip_id(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_bmp280_chip_id(0x00U);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_chip_id_timeout_rolls_back(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_TIMEOUT);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_calibration_failure_rolls_back(void)
{
    uint8_t calibration[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    load_datasheet_calibration(calibration);
    put_u16(&calibration[6], 0U);
    fake_i2c_set_bmp280_calibration(calibration);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_INVALID_RESPONSE);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_calibration_timeout_rolls_back(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_register_error(0x88U, ESP_ERR_TIMEOUT);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_TIMEOUT);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_probe_nack_rolls_back(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_config_write_failure_rolls_back(void)
{
    static const esp_err_t script[] = {ESP_FAIL};
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_transmit_script(script, 1U);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_second_config_write_failure_rolls_back(void)
{
    static const esp_err_t script[] = {ESP_OK, ESP_FAIL};
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_transmit_script(script, 2U);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_probe_results(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(iot_bmp280_probe(handle) == ESP_OK);

    fake_i2c_set_bmp280_chip_id(0x60U);
    CHECK(iot_bmp280_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_CHIP_ID);
    CHECK(!health.online);
    CHECK(iot_bmp280_probe(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_probe_nack_is_bus_error(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_probe_chip_id_timeout(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_bmp280_probe(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_TIMEOUT);
    teardown(handle);
}

static void test_read_success_updates_health(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(iot_bmp280_read(handle, &sample) == ESP_OK);
    CHECK(near(sample.temperature_c, 25.08f, 0.005f));
    CHECK(near(sample.pressure_pa, 100653.25f, 0.5f));
    CHECK(fake_i2c_transmit_receive_count() == 3U);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_ok == 1U);
    CHECK(health.read_fail == 0U);
    CHECK(health.online);
    CHECK(health.last_sample_us > 0U);
    teardown(handle);
}

static void test_read_validation(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(iot_bmp280_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(iot_bmp280_read(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_timeout_updates_health(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample = {123.0f, 456.0f};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_bmp280_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.read_fail == 1U);
    CHECK(health.consecutive_failures == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_read_sentinel_is_not_ready(void)
{
    uint8_t measurement[IOT_BMP280_MEASUREMENT_SIZE];
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample = {123.0f, 456.0f};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    encode_measurement(0xFFFFF, 519888, measurement);
    fake_i2c_set_bmp280_measurement(measurement);
    CHECK(iot_bmp280_read(handle, &sample) == ESP_ERR_INVALID_STATE);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_NOT_READY);
    teardown(handle);
}

static void test_read_out_of_range_is_invalid_response(void)
{
    uint8_t measurement[IOT_BMP280_MEASUREMENT_SIZE];
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample = {123.0f, 456.0f};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    encode_measurement(0, 519888, measurement);
    fake_i2c_set_bmp280_measurement(measurement);
    CHECK(iot_bmp280_read(handle, &sample) == ESP_ERR_INVALID_RESPONSE);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_RANGE);
    teardown(handle);
}

static void test_read_bus_error_updates_health(void)
{
    static const esp_err_t script[] = {ESP_FAIL};
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample = {123.0f, 456.0f};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 1U);
    CHECK(iot_bmp280_read(handle, &sample) == ESP_FAIL);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_recover_success(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_bmp280_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_bmp280_read(handle, &sample) == ESP_ERR_TIMEOUT);
    fake_i2c_set_transmit_receive_script(NULL, 0U);
    CHECK(iot_bmp280_recover(handle) == ESP_OK);
    CHECK(fake_i2c_reset_bus_count() == 1U);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 1U);
    CHECK(health.consecutive_failures == 0U);
    CHECK(health.online);
    teardown(handle);
}

static void test_recover_failure(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_FAIL);
    CHECK(iot_bmp280_recover(handle) == ESP_FAIL);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(!health.online);
    CHECK(iot_bmp280_recover(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_recover_timeout(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_ERR_TIMEOUT);
    CHECK(iot_bmp280_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_recover_rejects_wrong_chip_id(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_bmp280_chip_id(0x00U);
    CHECK(iot_bmp280_recover(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.last_error == IOT_SENSOR_ERR_CHIP_ID);
    CHECK(!health.online);
    teardown(handle);
}

static void test_recover_rejects_invalid_calibration(void)
{
    uint8_t calibration[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    load_datasheet_calibration(calibration);
    put_u16(&calibration[6], 0U);
    fake_i2c_set_bmp280_calibration(calibration);
    CHECK(iot_bmp280_recover(handle) == ESP_ERR_INVALID_RESPONSE);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.protocol_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_PROTOCOL);
    teardown(handle);
}

static void test_recover_probe_nack_is_bus_error(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_recover(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_recover_config_write_failure(void)
{
    static const esp_err_t script[] = {ESP_FAIL};
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_script(script, 1U);
    CHECK(iot_bmp280_recover(handle) == ESP_FAIL);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_deinit_retries_after_remove_failure(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);
    CHECK(iot_bmp280_deinit(handle) == ESP_FAIL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    CHECK(iot_bmp280_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_bmp280_deinit(handle) == ESP_OK);
    CHECK(iot_bmp280_deinit(NULL) == ESP_ERR_INVALID_ARG);
    teardown(NULL);
}

static void test_get_health_validation(void)
{
    iot_bmp280_config_t config = driver_config();
    iot_bmp280_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_bmp280_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_bmp280_init(&config, &handle) == ESP_OK);
    CHECK(iot_bmp280_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_kernel_defensive_paths(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    uint8_t frame[IOT_BMP280_MEASUREMENT_SIZE] = {0};
    iot_bmp280_calibration_t calibration;
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    load_datasheet_calibration(raw);
    CHECK(iot_bmp280_decode_calibration(raw, &calibration) == IOT_SENSOR_OK);

    CHECK(iot_bmp280_compensate(NULL, 415148, 519888, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_compensate(&calibration, 415148, 519888, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_compensate(&calibration, 0xFFFFF, 519888, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(iot_bmp280_compensate(&calibration, 415148, 0x80000, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(iot_bmp280_compensate(&calibration, -1, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_bmp280_compensate(&calibration, 415148, -1, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_bmp280_compensate(&calibration, 0x100000, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_bmp280_compensate(&calibration, 415148, 0x100000, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);

    calibration.dig_t1 = 0U;
    CHECK(iot_bmp280_compensate(&calibration, 415148, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);

    CHECK(iot_bmp280_decode_frame(NULL, &calibration, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_frame(frame, NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_frame(frame, &calibration, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

int main(void)
{
    test_init_success();
    test_init_defaults();
    test_init_alternate_address();
    test_init_validation();
    test_init_add_device_failure();
    test_init_rejects_wrong_chip_id();
    test_init_chip_id_timeout_rolls_back();
    test_init_calibration_failure_rolls_back();
    test_init_calibration_timeout_rolls_back();
    test_init_probe_nack_rolls_back();
    test_init_config_write_failure_rolls_back();
    test_init_second_config_write_failure_rolls_back();
    test_probe_results();
    test_probe_nack_is_bus_error();
    test_probe_chip_id_timeout();
    test_read_success_updates_health();
    test_read_validation();
    test_read_timeout_updates_health();
    test_read_sentinel_is_not_ready();
    test_read_out_of_range_is_invalid_response();
    test_read_bus_error_updates_health();
    test_recover_success();
    test_recover_failure();
    test_recover_timeout();
    test_recover_rejects_wrong_chip_id();
    test_recover_rejects_invalid_calibration();
    test_recover_probe_nack_is_bus_error();
    test_recover_config_write_failure();
    test_deinit_retries_after_remove_failure();
    test_get_health_validation();
    test_kernel_defensive_paths();

    if (s_failures != 0) {
        printf("%d BMP280 lifecycle checks failed\n", s_failures);
        return 1;
    }
    printf("all BMP280 lifecycle checks passed\n");
    return 0;
}
