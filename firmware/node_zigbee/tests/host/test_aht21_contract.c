#include <stdio.h>

#include "aht21.h"
#include "fake_i2c.h"

/*
 * M0 缺陷用例：未校准/CRC 错误的 AHT21 数据必须被拒绝。
 * 当前 aht21_read() 只检查忙位，不检查校准位和 CRC，仍返回 ESP_OK。
 */
int main(void)
{
    static const uint8_t data[7] = {
        0x00, /* busy=0, calibrated=0 */
        0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, /* 故意错误的 CRC */
    };
    aht21_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = AHT21_I2C_ADDR_DEFAULT,
        .scl_speed_hz = AHT21_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    aht21_handle_t handle = NULL;
    aht21_data_t sample = {0};

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_AHT21);
    fake_i2c_set_aht21_data(data, sizeof(data));

    esp_err_t err = aht21_init(&cfg, &handle);
    if (err != ESP_OK) {
        printf("aht21 init unexpectedly failed: %s\n", esp_err_to_name(err));
        return 0;
    }

    err = aht21_read(handle, &sample);
    if (err == ESP_OK) {
        printf("KNOWN DEFECT: aht21 accepted uncalibrated/CRC-bad data\n");
        aht21_deinit(handle);
        return 1;
    }

    printf("aht21 rejected uncalibrated/CRC-bad data: %s\n",
           esp_err_to_name(err));
    aht21_deinit(handle);
    return 0;
}
