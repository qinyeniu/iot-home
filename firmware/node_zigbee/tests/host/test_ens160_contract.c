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

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("ens160 contract: all checks passed\n");
    return 0;
}
