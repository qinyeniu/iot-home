/**
 * test_sensors_main — 临时测试入口（节点 A / C6-2）
 *
 * 只做：创建 I2C 总线(IO2/IO3) -> 初始化 5 个传感器 -> 循环读取打印。
 * 不初始化 Zigbee / WiFi / MQTT，不涉及生产 main.c。
 * 验证通过后删除本工程，恢复生产固件。
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "driver/i2c_master.h"

#include "bmp280.h"
#include "ens160.h"
#include "aht21.h"
#include "mpu6050.h"
#include "ld2410c.h"

#define I2C_SDA_PIN         2
#define I2C_SCL_PIN         3
#define I2C_FREQ_HZ         100000
#define I2C_TIMEOUT_MS      100
#define TEST_LOOP_DELAY_MS  2000

static const char *TAG = "sensor_test";

void app_main(void)
{
    ESP_LOGI(TAG, "=== node A sensor test start ===");

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = I2C_SDA_PIN,
        .scl_io_num = I2C_SCL_PIN,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));
    ESP_LOGI(TAG, "I2C bus created (SDA=IO%d SCL=IO%d)", I2C_SDA_PIN, I2C_SCL_PIN);

    bmp280_config_t bmp_cfg = {
        .bus = bus,
        .addr = 0x76,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
    bmp280_handle_t bmp = NULL;
    ESP_ERROR_CHECK(bmp280_init(&bmp_cfg, &bmp));
    ESP_LOGI(TAG, "BMP280 init OK");

    ens160_config_t ens_cfg = {
        .bus = bus,
        .addr = 0x53,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
    ens160_handle_t ens = NULL;
    ESP_ERROR_CHECK(ens160_init(&ens_cfg, &ens));
    ESP_LOGI(TAG, "ENS160 init OK");

    aht21_config_t aht_cfg = {
        .bus = bus,
        .addr = 0x38,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
    aht21_handle_t aht = NULL;
    ESP_ERROR_CHECK(aht21_init(&aht_cfg, &aht));
    ESP_LOGI(TAG, "AHT21 init OK");

    mpu6050_config_t mpu_cfg = {
        .bus = bus,
        .addr = 0x68,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
    mpu6050_handle_t mpu = NULL;
    ESP_ERROR_CHECK(mpu6050_init(&mpu_cfg, &mpu));
    ESP_LOGI(TAG, "MPU6050 init OK");

    ld2410c_config_t ld_cfg = {
        .out_gpio = GPIO_NUM_0,
        .active_high = true,
    };
    ld2410c_handle_t ld = NULL;
    ESP_ERROR_CHECK(ld2410c_init(&ld_cfg, &ld));
    ESP_LOGI(TAG, "LD2410C init OK");

    ESP_LOGI(TAG, "all sensors initialized, entering loop");

    int round = 0;
    while (1) {
        round++;

        bmp280_data_t bd = {0};
        if (bmp280_read(bmp, &bd) == ESP_OK) {
            ESP_LOGI(TAG, "ROUND %d BMP280: %.2f C, %.2f hPa", round, bd.temperature_c, bd.pressure_hpa);
        } else {
            ESP_LOGE(TAG, "ROUND %d BMP280: FAIL", round);
        }

        aht21_data_t ad = {0};
        if (aht21_read(aht, &ad) == ESP_OK) {
            ESP_LOGI(TAG, "ROUND %d AHT21: %.2f C, %.2f %%", round, ad.temperature_c, ad.humidity_pct);
        } else {
            ESP_LOGE(TAG, "ROUND %d AHT21: FAIL", round);
        }

        ens160_data_t ed = {0};
        if (ens160_read(ens, &ed) == ESP_OK) {
            ESP_LOGI(TAG, "ROUND %d ENS160: valid=%d err=%d AQI=%u eCO2=%u ppm TVOC=%u ppb",
                     round, ed.valid, ed.data_error, ed.aqi, ed.eco2_ppm, ed.tvoc_ppb);
        } else {
            ESP_LOGE(TAG, "ROUND %d ENS160: FAIL", round);
        }

        mpu6050_data_t md = {0};
        if (mpu6050_read(mpu, &md) == ESP_OK) {
            ESP_LOGI(TAG, "ROUND %d MPU6050: a=(%.2f,%.2f,%.2f)g g=(%.1f,%.1f,%.1f)dps t=%.2fC",
                     round, md.accel_x_g, md.accel_y_g, md.accel_z_g,
                     md.gyro_x_dps, md.gyro_y_dps, md.gyro_z_dps, md.temperature_c);
        } else {
            ESP_LOGE(TAG, "ROUND %d MPU6050: FAIL", round);
        }

        ld2410c_data_t ldd = {0};
        if (ld2410c_read(ld, &ldd) == ESP_OK) {
            ESP_LOGI(TAG, "ROUND %d LD2410C: level=%d presence=%d", round, ldd.level, ldd.presence);
        } else {
            ESP_LOGE(TAG, "ROUND %d LD2410C: FAIL", round);
        }

        vTaskDelay(pdMS_TO_TICKS(TEST_LOOP_DELAY_MS));
    }
}