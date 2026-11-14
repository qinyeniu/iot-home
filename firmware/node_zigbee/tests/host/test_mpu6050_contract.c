#include <stdio.h>

#include "fake_i2c.h"
#include "mpu6050.h"

/*
 * M0 缺陷用例：错误 WHO_AM_I 必须被拒绝。
 * 当前 mpu6050_init() 只告警并继续。
 */
int main(void)
{
    mpu6050_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = MPU6050_I2C_ADDR_DEFAULT,
        .scl_speed_hz = MPU6050_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    mpu6050_handle_t handle = NULL;

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_MPU6050);
    fake_i2c_set_mpu6050_who_am_i(0x00U);

    esp_err_t err = mpu6050_init(&cfg, &handle);
    if (err == ESP_OK) {
        printf("KNOWN DEFECT: mpu6050 accepted WHO_AM_I=0x00\n");
        mpu6050_deinit(handle);
        return 1;
    }

    printf("mpu6050 rejected wrong WHO_AM_I: %s\n", esp_err_to_name(err));
    return 0;
}
