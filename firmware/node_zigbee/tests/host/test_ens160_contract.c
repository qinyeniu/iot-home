#include <stdio.h>

#include "ens160.h"
#include "fake_i2c.h"

/*
 * M0 缺陷用例：STATVALID=0 时不得返回 ESP_OK 的有效样本。
 * 当前 ens160_read() 只把状态写进 out->valid，仍返回 ESP_OK。
 */
int main(void)
{
    static const uint8_t data[7] = {0};
    ens160_config_t cfg = {
        .bus = fake_i2c_bus(),
        .addr = ENS160_I2C_ADDR_DEFAULT,
        .scl_speed_hz = ENS160_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    ens160_handle_t handle = NULL;
    ens160_data_t sample = {0};

    fake_i2c_reset();
    fake_i2c_set_profile(FAKE_I2C_PROFILE_ENS160);
    fake_i2c_set_ens160_part_id(ENS160_PART_ID);
    fake_i2c_set_ens160_status(0x00U);
    fake_i2c_set_ens160_data(data);

    esp_err_t err = ens160_init(&cfg, &handle);
    if (err != ESP_OK) {
        printf("ens160 init unexpectedly failed: %s\n", esp_err_to_name(err));
        return 0;
    }

    err = ens160_read(handle, &sample);
    if (err == ESP_OK) {
        printf("KNOWN DEFECT: ens160 returned ESP_OK with STATVALID=0\n");
        ens160_deinit(handle);
        return 1;
    }

    printf("ens160 rejected invalid sample: %s\n", esp_err_to_name(err));
    ens160_deinit(handle);
    return 0;
}
