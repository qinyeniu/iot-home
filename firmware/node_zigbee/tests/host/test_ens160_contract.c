#include <stdio.h>

#include "ens160.h"
#include "fake_i2c.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static esp_err_t init_device(uint16_t part_id, ens160_handle_t *out)
{
    ens160_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = ENS160_I2C_ADDR_DEFAULT,
        .scl_speed_hz = ENS160_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_ENS160);
    fake_i2c_set_ens160_part_id(part_id);
    return ens160_init(&cfg, out);
}

static esp_err_t read_with_status(uint8_t status, const uint8_t data[7],
                                  ens160_data_t *sample)
{
    ens160_handle_t handle = NULL;
    esp_err_t err = init_device(ENS160_PART_ID, &handle);

    if (err != ESP_OK) {
        return err;
    }
    fake_i2c_set_ens160_status(status);
    fake_i2c_set_ens160_data(data);
    err = ens160_read(handle, sample);
    ens160_deinit(handle);
    return err;
}

static ens160_handle_t init_ok(void)
{
    ens160_handle_t handle = NULL;

    CHECK(init_device(ENS160_PART_ID, &handle) == ESP_OK);
    CHECK(handle != NULL);
    return handle;
}

static void test_invalid_args(void)
{
    ens160_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = ENS160_I2C_ADDR_DEFAULT,
        .scl_speed_hz = ENS160_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    ens160_handle_t handle = NULL;
    ens160_data_t sample = {0};

    CHECK(ens160_init(NULL, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(ens160_init(&cfg, NULL) == ESP_ERR_INVALID_ARG);
    cfg.bus = NULL;
    CHECK(ens160_init(&cfg, &handle) == ESP_ERR_INVALID_ARG);
    CHECK(ens160_read(NULL, &sample) == ESP_ERR_INVALID_ARG);
    CHECK(ens160_set_temp_humidity(NULL, 25.0f, 50.0f) ==
          ESP_ERR_INVALID_ARG);
    CHECK(ens160_deinit(NULL) == ESP_ERR_INVALID_ARG);
}

static void test_init_errors(void)
{
    ens160_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = ENS160_I2C_ADDR_DEFAULT,
        .scl_speed_hz = ENS160_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    ens160_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_ENS160);
    fake_i2c_set_add_device_error(ESP_ERR_NOT_FOUND);
    CHECK(ens160_init(&cfg, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_ENS160);
    fake_i2c_set_register_error(0x00U, ESP_ERR_TIMEOUT);
    CHECK(ens160_init(&cfg, &handle) == ESP_ERR_TIMEOUT);
    CHECK(fake_i2c_remove_device_count() == 1U);

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_ENS160);
    fake_i2c_set_write_register_error(0x10U, ESP_ERR_TIMEOUT);
    CHECK(ens160_init(&cfg, &handle) == ESP_ERR_TIMEOUT);
}

static void test_read_errors(void)
{
    static const uint8_t zeros[7] = {0};
    ens160_data_t sample = {0};
    ens160_handle_t handle = init_ok();

    CHECK(ens160_read(handle, NULL) == ESP_ERR_INVALID_ARG);

    fake_i2c_set_register_error(0x20U, ESP_ERR_TIMEOUT);
    CHECK(ens160_read(handle, &sample) == ESP_ERR_TIMEOUT);
    fake_i2c_set_register_error(0xFFU, ESP_ERR_TIMEOUT);

    fake_i2c_set_ens160_status(0x80U);
    fake_i2c_set_ens160_data(zeros);
    CHECK(ens160_read(handle, &sample) == ESP_ERR_INVALID_RESPONSE);
    CHECK(sample.data_error);
    CHECK(!sample.valid);

    fake_i2c_set_ens160_status(0x84U);
    CHECK(ens160_read(handle, &sample) == ESP_ERR_INVALID_STATE);
    fake_i2c_set_ens160_status(0x88U);
    CHECK(ens160_read(handle, &sample) == ESP_ERR_INVALID_STATE);
    fake_i2c_set_ens160_status(0x8CU);
    CHECK(ens160_read(handle, &sample) == ESP_ERR_INVALID_STATE);

    fake_i2c_set_ens160_status(0x8DU);
    fake_i2c_set_register_error(0x21U, ESP_ERR_TIMEOUT);
    CHECK(ens160_read(handle, &sample) == ESP_ERR_TIMEOUT);
    CHECK(sample.valid);

    CHECK(ens160_deinit(handle) == ESP_OK);
}

static void test_compensation(void)
{
    uint8_t compensation[4] = {0};
    ens160_handle_t handle = init_ok();

    CHECK(ens160_set_temp_humidity(handle, 25.0f, 50.0f) == ESP_OK);
    fake_i2c_get_ens160_compensation(compensation);
    CHECK(compensation[0] == 0x89U);
    CHECK(compensation[1] == 0x4AU);
    CHECK(compensation[2] == 0x80U);
    CHECK(compensation[3] == 0x0CU);

    fake_i2c_set_write_register_error(0x13U, ESP_ERR_TIMEOUT);
    CHECK(ens160_set_temp_humidity(handle, 20.0f, 40.0f) == ESP_ERR_TIMEOUT);
    CHECK(ens160_deinit(handle) == ESP_OK);
}

static void test_deinit_error(void)
{
    ens160_handle_t handle = init_ok();

    fake_i2c_set_remove_device_error(ESP_ERR_TIMEOUT);
    CHECK(ens160_deinit(handle) == ESP_ERR_TIMEOUT);
    fake_i2c_set_remove_device_error(ESP_OK);
    CHECK(ens160_deinit(handle) == ESP_OK);
}

int main(void)
{
    static const uint8_t zeros[7] = {0};
    static const uint8_t valid_data[7] = {
        0x05, 0x64, 0x00, 0x58, 0x02, 0x00, 0x00,
    };
    ens160_handle_t handle = NULL;
    ens160_data_t sample = {0};

    /* 错误 PART_ID 必须拒绝初始化。 */
    CHECK(init_device(0x0000U, &handle) == ESP_ERR_NOT_FOUND);
    CHECK(handle == NULL);

    /* STATAS=0（无有效数据）必须拒绝。 */
    CHECK(read_with_status(0x00U, zeros, &sample) == ESP_ERR_INVALID_STATE);
    CHECK(!sample.valid);

    /* STATER=1（数据错误）必须拒绝。 */
    CHECK(read_with_status(0xC5U, zeros, &sample) == ESP_ERR_INVALID_RESPONSE);
    CHECK(sample.data_error);
    CHECK(!sample.valid);

    /* STATAS=1、validity=normal、NEWDAT=1：接受并解析。 */
    CHECK(read_with_status(0x8DU, valid_data, &sample) == ESP_OK);
    CHECK(sample.valid);
    CHECK(!sample.data_error);
    CHECK(sample.aqi == 5U);
    CHECK(sample.eco2_ppm == 600U);
    CHECK(sample.tvoc_ppb == 100U);

    test_invalid_args();
    test_init_errors();
    test_read_errors();
    test_compensation();
    test_deinit_error();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("ens160 contract: all checks passed\n");
    return 0;
}
