#include <stdio.h>
#include <string.h>

#include "aht21.h"
#include "fake_i2c.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static uint8_t crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFFU;

    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80U) != 0
                      ? (uint8_t)((crc << 1) ^ 0x31U)
                      : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static esp_err_t read_frame(const uint8_t frame[7], aht21_data_t *sample)
{
    aht21_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = AHT21_I2C_ADDR_DEFAULT,
        .scl_speed_hz = AHT21_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    aht21_handle_t handle = NULL;
    esp_err_t err;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_AHT21);
    fake_i2c_set_aht21_data(frame, 7);

    err = aht21_init(&cfg, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = aht21_read(handle, sample);
    aht21_deinit(handle);
    return err;
}

int main(void)
{
    aht21_data_t sample;

    /* 未校准：必须拒绝，不能返回有效温湿度。 */
    static const uint8_t uncalibrated[7] = {0x00, 0, 0, 0, 0, 0, 0};
    memset(&sample, 0, sizeof(sample));
    CHECK(read_frame(uncalibrated, &sample) == ESP_ERR_INVALID_STATE);

    /* 已校准但 CRC 错误：必须拒绝。 */
    static const uint8_t bad_crc[7] = {
        0x08, 0x80, 0x00, 0x06, 0x00, 0x00, 0x00,
    };
    memset(&sample, 0, sizeof(sample));
    CHECK(read_frame(bad_crc, &sample) == ESP_ERR_INVALID_CRC);

    /* 已校准且 CRC 正确：50% RH、25 ℃。 */
    uint8_t good[7] = {0x08, 0x80, 0x00, 0x06, 0x00, 0x00, 0x00};
    good[6] = crc8(good, 6);
    memset(&sample, 0, sizeof(sample));
    CHECK(read_frame(good, &sample) == ESP_OK);
    CHECK(sample.humidity_pct > 49.0f && sample.humidity_pct < 51.0f);
    CHECK(sample.temperature_c > 24.0f && sample.temperature_c < 26.0f);

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("aht21 contract: all checks passed\n");
    return 0;
}
