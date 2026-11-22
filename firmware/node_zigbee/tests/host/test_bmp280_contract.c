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

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("bmp280 contract: all checks passed\n");
    return 0;
}
