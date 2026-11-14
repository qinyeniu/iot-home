#include <stdio.h>

#include "bmp280.h"
#include "fake_i2c.h"

/*
 * M0 缺陷用例：错误芯片 ID 必须被拒绝。
 * 当前 bmp280_init() 只告警并继续，因此本测试退出码为 1；
 * CMake 用 WILL_FAIL 标记为“已复现的已知缺陷”。
 */
int main(void)
{
    bmp280_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = BMP280_I2C_ADDR_DEFAULT,
        .scl_speed_hz = BMP280_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    bmp280_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_BMP280);
    fake_i2c_set_bmp280_chip_id(0x00U);

    esp_err_t err = bmp280_init(&cfg, &handle);
    if (err == ESP_OK) {
        printf("KNOWN DEFECT: bmp280 accepted chip id 0x00\n");
        bmp280_deinit(handle);
        return 1;
    }

    printf("bmp280 rejected wrong chip id: %s\n", esp_err_to_name(err));
    return 0;
}
