#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fake_i2c.h"
#include "fake_semphr.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_mpu6050.h"

#define REG_ACCEL_CONFIG 0x1CU
#define REG_GYRO_CONFIG  0x1BU
#define REG_PWR_MGMT_1   0x6BU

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

static void put_be16(uint8_t *out, int16_t value)
{
    uint16_t raw = (uint16_t)value;

    out[0] = (uint8_t)(raw >> 8);
    out[1] = (uint8_t)(raw & 0xFFU);
}

static void load_frame(int16_t ax, int16_t ay, int16_t az, int16_t temp,
                       int16_t gx, int16_t gy, int16_t gz,
                       uint8_t raw[IOT_MPU6050_FRAME_SIZE])
{
    put_be16(&raw[0], ax);
    put_be16(&raw[2], ay);
    put_be16(&raw[4], az);
    put_be16(&raw[6], temp);
    put_be16(&raw[8], gx);
    put_be16(&raw[10], gy);
    put_be16(&raw[12], gz);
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

static iot_mpu6050_config_t driver_config(void)
{
    iot_mpu6050_config_t config = {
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
    uint8_t frame[IOT_MPU6050_FRAME_SIZE];

    fake_i2c_reset();
    fake_semphr_reset();
    memset(&s_bus, 0, sizeof(s_bus));
    CHECK(iot_i2c_bus_init(&s_bus, &config) == ESP_OK);
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_mpu6050_who_am_i(IOT_MPU6050_CHIP_ID);
    load_frame(0, 0, 0, 0, 0, 0, 0, frame);
    fake_i2c_set_mpu6050_data(frame);
}

static void teardown(iot_mpu6050_handle_t handle)
{
    if (handle != NULL) {
        (void)iot_mpu6050_deinit(handle);
    }
    (void)iot_i2c_bus_deinit(&s_bus);
}

static void test_init_success(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    CHECK(fake_i2c_add_device_count() == 1U);
    CHECK(fake_i2c_probe_count() == 1U);
    CHECK(fake_i2c_transmit_count() == 4U);
    CHECK(fake_i2c_transmit_receive_count() == 4U);
    CHECK(fake_i2c_get_mpu6050_register(REG_PWR_MGMT_1) == 0x01U);
    CHECK(fake_i2c_get_mpu6050_register(REG_GYRO_CONFIG) == 0x00U);
    CHECK(fake_i2c_get_mpu6050_register(REG_ACCEL_CONFIG) == 0x00U);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    CHECK(health.online);
    CHECK(health.last_error == IOT_SENSOR_OK);
    teardown(handle);
}

static void test_init_defaults(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    CHECK(fake_i2c_last_probe_address() == IOT_MPU6050_I2C_ADDR_DEFAULT);
    CHECK(fake_i2c_last_probe_timeout_ms() ==
          (int)IOT_MPU6050_TIMEOUT_MS_DEFAULT);
    teardown(handle);
}

static void test_init_validation(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(iot_mpu6050_init(&config, NULL) == ESP_ERR_INVALID_ARG);

    config.bus = NULL;
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.address = 0x80U;
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MIN_SCL_HZ - 1U;
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.scl_speed_hz = IOT_I2C_BUS_MAX_SCL_HZ + 1U;
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_INVALID_ARG);

    config = driver_config();
    config.timeout_ms = IOT_MPU6050_TIMEOUT_MS_MAX + 1U;
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(handle == NULL);
    teardown(NULL);
}

static void test_init_add_device_failure(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_add_device_error(ESP_FAIL);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    teardown(NULL);
}

static void test_init_accepts_mpu6500_variant(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample;
    uint8_t frame[IOT_MPU6050_FRAME_SIZE];

    setup_bus_and_profile();
    fake_i2c_set_mpu6050_who_am_i(IOT_MPU6500_CHIP_ID);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    CHECK(handle != NULL);
    /* MPU6500 温度换算：1335 / 333.87 + 21 = 25.00 C。 */
    load_frame(0, 0, 0, 1335, 0, 0, 0, frame);
    fake_i2c_set_mpu6050_data(frame);
    CHECK(iot_mpu6050_read(handle, &sample) == ESP_OK);
    CHECK(near(sample.temperature_c, 25.00f, 0.01f));
    teardown(handle);
}

static void test_init_rejects_wrong_chip_id(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_mpu6050_who_am_i(0x71U);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_chip_id_timeout_rolls_back(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_register_error(0x75U, ESP_ERR_TIMEOUT);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_TIMEOUT);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_probe_nack_rolls_back(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);
    CHECK(fake_i2c_transmit_receive_count() == 0U);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_reset_write_failure_rolls_back(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_write_register_error(REG_PWR_MGMT_1, ESP_FAIL);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_gyro_config_write_failure_rolls_back(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_write_register_error(REG_GYRO_CONFIG, ESP_FAIL);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_accel_config_write_failure_rolls_back(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_write_register_error(REG_ACCEL_CONFIG, ESP_FAIL);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_FAIL);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_init_config_readback_mismatch_rolls_back(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;

    setup_bus_and_profile();
    fake_i2c_set_write_register_ignore(REG_PWR_MGMT_1, true);
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_ERR_INVALID_RESPONSE);
    CHECK(handle == NULL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    teardown(NULL);
}

static void test_probe_results(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    CHECK(iot_mpu6050_probe(handle) == ESP_OK);
    fake_i2c_set_mpu6050_who_am_i(0x71U);
    CHECK(iot_mpu6050_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_CHIP_ID);

    fake_i2c_set_mpu6050_who_am_i(IOT_MPU6050_CHIP_ID);
    fake_i2c_set_probe_error(ESP_ERR_NOT_FOUND);
    CHECK(iot_mpu6050_probe(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(iot_mpu6050_probe(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_success_updates_health(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample;
    iot_driver_health_t health;
    uint8_t frame[IOT_MPU6050_FRAME_SIZE];

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    load_frame(16384, -16384, 0, 340, 131, -131, 0, frame);
    fake_i2c_set_mpu6050_data(frame);
    CHECK(iot_mpu6050_read(handle, &sample) == ESP_OK);
    CHECK(near(sample.accel_x_g, 1.0f, 0.0001f));
    CHECK(near(sample.accel_y_g, -1.0f, 0.0001f));
    CHECK(near(sample.temperature_c, 37.53f, 0.0001f));
    CHECK(near(sample.gyro_x_dps, 1.0f, 0.0001f));
    CHECK(near(sample.gyro_y_dps, -1.0f, 0.0001f));
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.read_ok == 1U);
    CHECK(health.read_fail == 0U);
    CHECK(health.online);
    CHECK(health.last_sample_us > 0U);
    teardown(handle);
}

static void test_read_validation(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    CHECK(iot_mpu6050_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(iot_mpu6050_read(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_read_timeout_updates_health(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_mpu6050_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(sample.accel_x_g == 1.0f);
    CHECK(sample.temperature_c == 7.0f);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.read_fail == 1U);
    CHECK(health.consecutive_failures == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_read_out_of_range_is_invalid_response(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f};
    iot_driver_health_t health;
    uint8_t frame[IOT_MPU6050_FRAME_SIZE];

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    load_frame(0, 0, 0, -26100, 0, 0, 0, frame);
    fake_i2c_set_mpu6050_data(frame);
    CHECK(iot_mpu6050_read(handle, &sample) == ESP_ERR_INVALID_RESPONSE);
    CHECK(sample.accel_x_g == 1.0f);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.last_error == IOT_SENSOR_ERR_RANGE);
    teardown(handle);
}

static void test_read_bus_error_updates_health(void)
{
    static const esp_err_t script[] = {ESP_FAIL};
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f};
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 1U);
    CHECK(iot_mpu6050_read(handle, &sample) == ESP_FAIL);
    CHECK(sample.accel_x_g == 1.0f);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    teardown(handle);
}

static void test_recover_success(void)
{
    static const esp_err_t script[] = {
        ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT, ESP_ERR_TIMEOUT,
    };
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_mpu6050_sample_t sample;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_transmit_receive_script(script, 3U);
    CHECK(iot_mpu6050_read(handle, &sample) == ESP_ERR_TIMEOUT);
    fake_i2c_set_transmit_receive_script(NULL, 0U);
    CHECK(iot_mpu6050_recover(handle) == ESP_OK);
    CHECK(fake_i2c_reset_bus_count() == 1U);
    CHECK(fake_i2c_get_mpu6050_register(REG_PWR_MGMT_1) == 0x01U);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 1U);
    CHECK(health.consecutive_failures == 0U);
    CHECK(health.online);
    teardown(handle);
}

static void test_recover_failure(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_FAIL);
    CHECK(iot_mpu6050_recover(handle) == ESP_FAIL);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.bus_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(!health.online);
    CHECK(iot_mpu6050_recover(NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

static void test_recover_timeout(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_reset_bus_error(ESP_ERR_TIMEOUT);
    CHECK(iot_mpu6050_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.timeout_errors == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_TIMEOUT);
    CHECK(!health.online);
    teardown(handle);
}

static void test_recover_rejects_wrong_chip_id(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_mpu6050_who_am_i(0x00U);
    CHECK(iot_mpu6050_recover(handle) == ESP_ERR_NOT_FOUND);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.last_error == IOT_SENSOR_ERR_CHIP_ID);
    CHECK(!health.online);
    teardown(handle);
}

static void test_recover_config_read_failure(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_register_error(REG_GYRO_CONFIG, ESP_ERR_TIMEOUT);
    CHECK(iot_mpu6050_recover(handle) == ESP_ERR_TIMEOUT);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.timeout_errors == 1U);
    CHECK(!health.online);
    teardown(handle);
}

static void test_deinit_retries_after_remove_failure(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    fake_i2c_set_remove_device_error(ESP_FAIL);
    CHECK(iot_mpu6050_deinit(handle) == ESP_FAIL);
    CHECK(fake_i2c_remove_device_count() == 1U);
    CHECK(iot_mpu6050_get_health(handle, &health) == ESP_OK);
    CHECK(health.initialized);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(iot_mpu6050_deinit(handle) == ESP_OK);
    CHECK(iot_mpu6050_deinit(NULL) == ESP_ERR_INVALID_ARG);
    teardown(NULL);
}

static void test_get_health_validation(void)
{
    iot_mpu6050_config_t config = driver_config();
    iot_mpu6050_handle_t handle = NULL;
    iot_driver_health_t health;

    setup_bus_and_profile();
    CHECK(iot_mpu6050_init(&config, &handle) == ESP_OK);
    CHECK(iot_mpu6050_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_mpu6050_get_health(handle, NULL) == ESP_ERR_INVALID_ARG);
    teardown(handle);
}

int main(void)
{
    test_init_success();
    test_init_defaults();
    test_init_validation();
    test_init_add_device_failure();
    test_init_accepts_mpu6500_variant();
    test_init_rejects_wrong_chip_id();
    test_init_chip_id_timeout_rolls_back();
    test_init_probe_nack_rolls_back();
    test_init_reset_write_failure_rolls_back();
    test_init_gyro_config_write_failure_rolls_back();
    test_init_accel_config_write_failure_rolls_back();
    test_init_config_readback_mismatch_rolls_back();
    test_probe_results();
    test_read_success_updates_health();
    test_read_validation();
    test_read_timeout_updates_health();
    test_read_out_of_range_is_invalid_response();
    test_read_bus_error_updates_health();
    test_recover_success();
    test_recover_failure();
    test_recover_timeout();
    test_recover_rejects_wrong_chip_id();
    test_recover_config_read_failure();
    test_deinit_retries_after_remove_failure();
    test_get_health_validation();

    if (s_failures != 0) {
        printf("%d CHECK(s) failed\n", s_failures);
        return 1;
    }
    printf("all iot_sensor_mpu6050 lifecycle checks passed\n");
    return 0;
}
