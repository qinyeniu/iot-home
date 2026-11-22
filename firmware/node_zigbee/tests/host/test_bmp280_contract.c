#include <stdio.h>

#include "bmp280.h"
#include "fake_i2c.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static esp_err_t init_with_id(uint8_t chip_id, bmp280_handle_t *out)
{
    bmp280_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = BMP280_I2C_ADDR_DEFAULT,
        .scl_speed_hz = BMP280_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_bmp280_chip_id(chip_id);
    return bmp280_init(&cfg, out);
}

static bmp280_config_t make_cfg(void)
{
    bmp280_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = BMP280_I2C_ADDR_DEFAULT,
        .scl_speed_hz = BMP280_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    return cfg;
}

static bmp280_handle_t init_ok(void)
{
    bmp280_config_t cfg = make_cfg();
    bmp280_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_bmp280_chip_id(BMP280_CHIP_ID);
    CHECK(bmp280_init(&cfg, &handle) == ESP_OK);
    CHECK(handle != NULL);
    return handle;
}

static void test_invalid_args(void)
{
    bmp280_config_t cfg = make_cfg();
    bmp280_handle_t handle = NULL;

    CHECK(bmp280_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(bmp280_init(&cfg, NULL) == ESP_ERR_INVALID_ARG);
    cfg.bus = NULL;
    CHECK(bmp280_init(&cfg, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(bmp280_deinit(NULL) == ESP_ERR_INVALID_ARG);
}

static void test_init_errors(void)
{
    bmp280_config_t cfg = make_cfg();
    bmp280_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_add_device_error(ESP_ERR_NOT_FOUND);
    CHECK(bmp280_init(&cfg, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_register_error(0xD0U, ESP_ERR_TIMEOUT);
    CHECK(bmp280_init(&cfg, &handle) == ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_remove_device_count() == 1U);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_write_register_error(0xF4U, ESP_ERR_TIMEOUT);
    CHECK(bmp280_init(&cfg, &handle) == ESP_ERR_TIMEOUT);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_write_register_error(0xF5U, ESP_ERR_TIMEOUT);
    CHECK(bmp280_init(&cfg, &handle) == ESP_ERR_TIMEOUT);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_register_error(0x88U, ESP_ERR_TIMEOUT);
    CHECK(bmp280_init(&cfg, &handle) == ESP_ERR_TIMEOUT);
}

static void test_read_errors(void)
{
    bmp280_data_t sample = {0};
    bmp280_handle_t handle = init_ok();

    CHECK(bmp280_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(bmp280_read(handle, NULL) == ESP_ERR_INVALID_ARG);

    fake_i2c_set_register_error(0xF7U, ESP_ERR_TIMEOUT);
    CHECK(bmp280_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(bmp280_deinit(handle) == ESP_OK);
}

static void test_zero_pressure_branch(void)
{
    static const uint8_t zero_calibration[24] = {0};
    static const uint8_t zero_measurement[6] = {0};
    bmp280_config_t cfg = make_cfg();
    bmp280_handle_t handle = NULL;
    bmp280_data_t sample = {0};

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_bmp280_calibration(zero_calibration);
    fake_i2c_set_bmp280_measurement(zero_measurement);
    CHECK(bmp280_init(&cfg, &handle) == ESP_OK);
    CHECK(bmp280_read(handle, &sample) == ESP_OK);
    CHECK(sample.pressure_hpa == 0.0f);
    CHECK(bmp280_deinit(handle) == ESP_OK);
}

static void test_deinit_error(void)
{
    bmp280_handle_t handle = init_ok();

    fake_i2c_set_remove_device_error(ESP_ERR_TIMEOUT);
    CHECK(bmp280_deinit(handle) == ESP_ERR_TIMEOUT);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(bmp280_deinit(handle) == ESP_OK);
}

int main(void)
{
    bmp280_handle_t handle = NULL;
    bmp280_data_t sample = {0};

    /* 错误芯片 ID 必须拒绝，且不能留下可用句柄。 */
    CHECK(init_with_id(0x00U, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);

    /* 正确 ID 必须能初始化并读出样本。 */
    CHECK(init_with_id(BMP280_CHIP_ID, &handle) == ESP_OK);
    CHECK(handle != NULL);
    if (handle != NULL) {
        CHECK(bmp280_read(handle, &sample) == ESP_OK);
        CHECK(sample.temperature_c > -50.0f && sample.temperature_c < 100.0f);
        CHECK(sample.pressure_hpa > 0.0f);
        CHECK(bmp280_deinit(handle) == ESP_OK);
    }

    test_invalid_args();
    test_init_errors();
    test_read_errors();
    test_zero_pressure_branch();
    test_deinit_error();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("bmp280 contract: all checks passed\n");
    return 0;
}
