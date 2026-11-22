#include <stdio.h>

#include "fake_i2c.h"
#include "mpu6050.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static mpu6050_config_t make_cfg(void)
{
    mpu6050_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = MPU6050_I2C_ADDR_DEFAULT,
        .scl_speed_hz = MPU6050_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    return cfg;
}

static mpu6050_handle_t init_ok(uint8_t who_am_i)
{
    mpu6050_config_t cfg = make_cfg();
    mpu6050_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_mpu6050_who_am_i(who_am_i);
    CHECK(mpu6050_init(&cfg, &handle) == ESP_OK);
    CHECK(handle != NULL);
    return handle;
}

static void test_invalid_args(void)
{
    mpu6050_config_t cfg = make_cfg();
    mpu6050_handle_t handle = NULL;
    mpu6050_data_t sample = {0};

    CHECK(mpu6050_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(mpu6050_init(&cfg, NULL) == ESP_ERR_INVALID_ARG);
    cfg.bus = NULL;
    CHECK(mpu6050_init(&cfg, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(mpu6050_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(mpu6050_deinit(NULL) == ESP_ERR_INVALID_ARG);
}

static void test_init_errors(void)
{
    mpu6050_config_t cfg = make_cfg();
    mpu6050_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_add_device_error(ESP_ERR_NOT_FOUND);
    CHECK(mpu6050_init(&cfg, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_register_error(0x75U, ESP_ERR_TIMEOUT);
    CHECK(mpu6050_init(&cfg, &handle) == ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_remove_device_count() == 1U);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_mpu6050_who_am_i(0x70U);
    CHECK(mpu6050_init(&cfg, &handle) == ESP_ERR_NOT_FOUND);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_mpu6050_who_am_i(0x68U);
    fake_i2c_set_write_register_error(0x6BU, ESP_ERR_TIMEOUT);
    CHECK(mpu6050_init(&cfg, &handle) == ESP_ERR_TIMEOUT);
}

static void test_read_path(void)
{
    static const uint8_t data[14] = {
        0x40, 0x00, /* ax = +16384 -> 1.0 g */
        0xC0, 0x00, /* ay = -16384 -> -1.0 g */
        0x20, 0x00, /* az = +8192  -> 0.5 g */
        0x00, 0x00, /* temp = 0   -> 36.53 C */
        0x00, 0x83, /* gx = +131  -> 1.0 dps */
        0xFF, 0x7D, /* gy = -131  -> -1.0 dps */
        0x00, 0x00, /* gz = 0 */
    };
    mpu6050_data_t sample = {0};
    mpu6050_handle_t handle = init_ok(0x68U);

    if (handle == NULL) {
        return;
    }
    CHECK(mpu6050_read(handle, NULL) == ESP_ERR_INVALID_ARG);

    fake_i2c_set_register_error(0x3BU, ESP_ERR_TIMEOUT);
    CHECK(mpu6050_read(handle, &sample) == ESP_ERR_TIMEOUT);
    fake_i2c_set_register_error(0xFFU, ESP_ERR_TIMEOUT);

    fake_i2c_set_mpu6050_data(data);
    CHECK(mpu6050_read(handle, &sample) == ESP_OK);
    CHECK(sample.accel_x_g > 0.99f && sample.accel_x_g < 1.01f);
    CHECK(sample.accel_y_g > -1.01f && sample.accel_y_g < -0.99f);
    CHECK(sample.accel_z_g > 0.49f && sample.accel_z_g < 0.51f);
    CHECK(sample.gyro_x_dps > 0.99f && sample.gyro_x_dps < 1.01f);
    CHECK(sample.gyro_y_dps > -1.01f && sample.gyro_y_dps < -0.99f);
    CHECK(sample.temperature_c > 36.4f && sample.temperature_c < 36.6f);

    fake_i2c_set_remove_device_error(ESP_ERR_TIMEOUT);
    CHECK(mpu6050_deinit(handle) == ESP_ERR_TIMEOUT);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(mpu6050_deinit(handle) == ESP_OK);
}

int main(void)
{
    mpu6050_config_t cfg = make_cfg();
    mpu6050_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_mpu6050_who_am_i(0x00U);

    esp_err_t err = mpu6050_init(&cfg, &handle);
    CHECK(err == ESP_ERR_NOT_FOUND);
    if (err == ESP_OK) {
        mpu6050_deinit(handle);
    }

    test_invalid_args();
    test_init_errors();
    test_read_path();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("mpu6050 contract: all checks passed\n");
    return 0;
}
