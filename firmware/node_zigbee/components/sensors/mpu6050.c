/*
 * 旧版最小驱动，仅在 MPU6050_USE_DRIVER=0 时作为回退路径编译使用。
 * 生产路径请使用 components/../common/iot_sensor_mpu6050（支持 MPU6050/MPU6500
 * 双型号识别与各自温度换算）。本文件只实现 MPU6050 语义，遇到 MPU6500
 * （WHO_AM_I=0x70）必须拒绝，避免用 6050 公式解出错误的温度。
 */
#include "mpu6050.h"

#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define MPU6050_REG_ACCEL_XOUT_H 0x3B
#define MPU6050_REG_GYRO_XOUT_H  0x43
#define MPU6050_REG_PWR_MGMT_1   0x6B
#define MPU6050_REG_WHO_AM_I     0x75

#define MPU6050_PWR_MGMT_1_WAKE  0x00
#define MPU6050_WAKE_DELAY_MS    100

#define MPU6050_ACCEL_SCALE_2G   16384.0f
#define MPU6050_GYRO_SCALE_250   131.0f
#define MPU6050_TEMP_SENSITIVITY 340.0f
#define MPU6050_TEMP_OFFSET_C    36.53f

#define MPU6050_WHO_AM_I_MPU6050 0x68
#define MPU6050_WHO_AM_I_MPU6500 0x70

#define MPU6050_DATA_LEN 14

static const char *TAG = "mpu6050";

struct mpu6050_device {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint32_t timeout_ms;
};

esp_err_t mpu6050_init(const mpu6050_config_t *cfg, mpu6050_handle_t *out)
{
    if (cfg == NULL || out == NULL || cfg->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t addr = (cfg->addr == 0) ? MPU6050_I2C_ADDR_DEFAULT : cfg->addr;
    uint32_t speed = (cfg->scl_speed_hz == 0) ? MPU6050_I2C_SPEED_DEFAULT : cfg->scl_speed_hz;
    uint32_t timeout_ms = (cfg->timeout_ms == 0) ? 100 : cfg->timeout_ms;

    mpu6050_handle_t h = calloc(1, sizeof(*h));
    if (h == NULL) {
        return ESP_ERR_NO_MEM;
    }
    h->bus = cfg->bus;
    h->timeout_ms = timeout_ms;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = speed,
    };
    esp_err_t err = i2c_master_bus_add_device(cfg->bus, &dev_cfg, &h->dev);
    if (err != ESP_OK) {
        free(h);
        return err;
    }

    /* WHO_AM_I：0x68=MPU6050（bit0 跟随 AD0），0x70=MPU6500，两者不是同一颗芯片 */
    uint8_t reg = MPU6050_REG_WHO_AM_I;
    uint8_t who = 0;
    err = i2c_master_transmit_receive(h->dev, &reg, 1, &who, 1, timeout_ms);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }
    if (who != MPU6050_WHO_AM_I_MPU6050) {
        if (who == MPU6050_WHO_AM_I_MPU6500) {
            ESP_LOGE(TAG, "MPU6500 detected (WHO_AM_I=0x70); legacy driver only supports "
                          "MPU6050, use iot_sensor_mpu6050 instead");
        } else {
            ESP_LOGE(TAG, "unexpected WHO_AM_I 0x%02X", who);
        }
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return ESP_ERR_NOT_FOUND;
    }

    /* 唤醒：清复位位，使用内部时钟 */
    uint8_t pwr[2] = { MPU6050_REG_PWR_MGMT_1, MPU6050_PWR_MGMT_1_WAKE };
    err = i2c_master_transmit(h->dev, pwr, sizeof(pwr), timeout_ms);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(MPU6050_WAKE_DELAY_MS));

    *out = h;
    return ESP_OK;
}

esp_err_t mpu6050_read(const mpu6050_handle_t handle, mpu6050_data_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t reg = MPU6050_REG_ACCEL_XOUT_H;
    uint8_t buf[MPU6050_DATA_LEN];
    esp_err_t err = i2c_master_transmit_receive(handle->dev, &reg, 1, buf, sizeof(buf), handle->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    int16_t ax = (int16_t)((buf[0] << 8) | buf[1]);
    int16_t ay = (int16_t)((buf[2] << 8) | buf[3]);
    int16_t az = (int16_t)((buf[4] << 8) | buf[5]);
    int16_t temp = (int16_t)((buf[6] << 8) | buf[7]);
    int16_t gx = (int16_t)((buf[8] << 8) | buf[9]);
    int16_t gy = (int16_t)((buf[10] << 8) | buf[11]);
    int16_t gz = (int16_t)((buf[12] << 8) | buf[13]);

    out->accel_x_g = (float)ax / MPU6050_ACCEL_SCALE_2G;
    out->accel_y_g = (float)ay / MPU6050_ACCEL_SCALE_2G;
    out->accel_z_g = (float)az / MPU6050_ACCEL_SCALE_2G;
    out->gyro_x_dps = (float)gx / MPU6050_GYRO_SCALE_250;
    out->gyro_y_dps = (float)gy / MPU6050_GYRO_SCALE_250;
    out->gyro_z_dps = (float)gz / MPU6050_GYRO_SCALE_250;
    out->temperature_c = (float)temp / MPU6050_TEMP_SENSITIVITY + MPU6050_TEMP_OFFSET_C;
    return ESP_OK;
}

esp_err_t mpu6050_deinit(mpu6050_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = i2c_master_bus_rm_device(handle->dev);
    if (err == ESP_OK) {
        free(handle);
    }
    return err;
}
