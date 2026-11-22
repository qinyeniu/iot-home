#include "aht21.h"

#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define AHT21_CMD_INIT        0xBE
#define AHT21_CMD_INIT_PARAM1 0x08
#define AHT21_CMD_INIT_PARAM2 0x00
#define AHT21_CMD_MEAS        0xAC
#define AHT21_CMD_MEAS_PARAM1 0x33
#define AHT21_CMD_MEAS_PARAM2 0x00

#define AHT21_STATUS_BUSY     0x80
#define AHT21_STATUS_CALIB    0x08

#define AHT21_INIT_DELAY_MS   10
#define AHT21_MEAS_DELAY_MS   80
#define AHT21_RETRY_COUNT     10
#define AHT21_RETRY_DELAY_MS  50
#define AHT21_DATA_LEN        7

#define AHT21_CRC_INIT        0xFFU
#define AHT21_CRC_POLY        0x31U

static const char *TAG = "aht21";

struct aht21_device {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint32_t timeout_ms;
};

static uint8_t aht21_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = AHT21_CRC_INIT;

    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80U) != 0
                      ? (uint8_t)((crc << 1) ^ AHT21_CRC_POLY)
                      : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

esp_err_t aht21_init(const aht21_config_t *cfg, aht21_handle_t *out)
{
    if (cfg == NULL || out == NULL || cfg->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    uint8_t addr = (cfg->addr == 0) ? AHT21_I2C_ADDR_DEFAULT : cfg->addr;
    uint32_t speed = (cfg->scl_speed_hz == 0) ? AHT21_I2C_SPEED_DEFAULT : cfg->scl_speed_hz;
    uint32_t timeout_ms = (cfg->timeout_ms == 0) ? 100 : cfg->timeout_ms;

    aht21_handle_t h = calloc(1, sizeof(*h));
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

    /* 初始化命令（软校准） */
    uint8_t init_cmd[3] = { AHT21_CMD_INIT, AHT21_CMD_INIT_PARAM1, AHT21_CMD_INIT_PARAM2 };
    err = i2c_master_transmit(h->dev, init_cmd, sizeof(init_cmd), timeout_ms);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(AHT21_INIT_DELAY_MS));

    *out = h;
    return ESP_OK;
}

esp_err_t aht21_read(const aht21_handle_t handle, aht21_data_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t meas_cmd[3] = { AHT21_CMD_MEAS, AHT21_CMD_MEAS_PARAM1, AHT21_CMD_MEAS_PARAM2 };
    esp_err_t err = i2c_master_transmit(handle->dev, meas_cmd, sizeof(meas_cmd), handle->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(AHT21_MEAS_DELAY_MS));

    uint8_t buf[AHT21_DATA_LEN];
    for (int i = 0; i < AHT21_RETRY_COUNT; i++) {
        err = i2c_master_receive(handle->dev, buf, sizeof(buf), handle->timeout_ms);
        if (err != ESP_OK) {
            return err;
        }
        if (!(buf[0] & AHT21_STATUS_BUSY)) {
            if ((buf[0] & AHT21_STATUS_CALIB) == 0) {
                ESP_LOGW(TAG, "not calibrated, status=0x%02X", buf[0]);
                return ESP_ERR_INVALID_STATE;
            }
            if (aht21_crc8(buf, AHT21_DATA_LEN - 1) != buf[AHT21_DATA_LEN - 1]) {
                ESP_LOGW(TAG, "bad measurement CRC");
                return ESP_ERR_INVALID_CRC;
            }
            uint32_t hum_raw = ((uint32_t)buf[1] << 12) | ((uint32_t)buf[2] << 4) | ((uint32_t)buf[3] >> 4);
            uint32_t temp_raw = ((uint32_t)(buf[3] & 0x0F) << 16) | ((uint32_t)buf[4] << 8) | (uint32_t)buf[5];
            out->humidity_pct = (float)hum_raw / 1048576.0f * 100.0f;
            out->temperature_c = (float)temp_raw / 1048576.0f * 200.0f - 50.0f;
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(AHT21_RETRY_DELAY_MS));
    }

    ESP_LOGW(TAG, "still busy after %d retries", AHT21_RETRY_COUNT);
    return ESP_ERR_TIMEOUT;
}

esp_err_t aht21_deinit(aht21_handle_t handle)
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
