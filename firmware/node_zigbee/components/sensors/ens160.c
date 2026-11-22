#include "ens160.h"

#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define ENS160_REG_PART_ID_L   0x00
#define ENS160_REG_OP_MODE     0x10
#define ENS160_REG_TEMP_IN_L   0x13
#define ENS160_REG_RH_IN_L     0x15
#define ENS160_REG_DEV_STATUS  0x20
#define ENS160_REG_DATA_AQI    0x21
#define ENS160_REG_DATA_ECO2_L 0x24
#define ENS160_REG_DATA_TVOC_L 0x26

#define ENS160_OP_MODE_IDLE    0x00
#define ENS160_OP_MODE_STD     0x02

#define ENS160_STATUS_NEWDAT         0x01
#define ENS160_STATUS_VALIDITY_MASK  0x0C
#define ENS160_STATUS_STATER         0x40
#define ENS160_STATUS_STATAS         0x80

#define ENS160_VALIDITY_INVALID      0x00
#define ENS160_VALIDITY_WARMUP       0x04
#define ENS160_VALIDITY_STARTUP      0x08

#define ENS160_OP_MODE_DELAY_MS 20

static const char *TAG = "ens160";

struct ens160_device {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint32_t timeout_ms;
};

esp_err_t ens160_init(const ens160_config_t *cfg, ens160_handle_t *out)
{
    if (cfg == NULL || out == NULL || cfg->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    uint8_t addr = (cfg->addr == 0) ? ENS160_I2C_ADDR_DEFAULT : cfg->addr;
    uint32_t speed = (cfg->scl_speed_hz == 0) ? ENS160_I2C_SPEED_DEFAULT : cfg->scl_speed_hz;
    uint32_t timeout_ms = (cfg->timeout_ms == 0) ? 100 : cfg->timeout_ms;

    ens160_handle_t h = calloc(1, sizeof(*h));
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

    /* 校验 PART_ID */
    uint8_t reg = ENS160_REG_PART_ID_L;
    uint8_t pid[2] = {0};
    err = i2c_master_transmit_receive(h->dev, &reg, 1, pid, sizeof(pid), timeout_ms);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }
    uint16_t part_id = (uint16_t)(pid[0] | (pid[1] << 8));
    if (part_id != ENS160_PART_ID) {
        ESP_LOGW(TAG, "unexpected part id 0x%04X (expect 0x%04X); rejecting",
                 part_id, ENS160_PART_ID);
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return ESP_ERR_NOT_FOUND;
    }

    /* 标准工作模式 */
    uint8_t opmode[2] = { ENS160_REG_OP_MODE, ENS160_OP_MODE_STD };
    err = i2c_master_transmit(h->dev, opmode, sizeof(opmode), timeout_ms);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(ENS160_OP_MODE_DELAY_MS));

    *out = h;
    return ESP_OK;
}

esp_err_t ens160_read(const ens160_handle_t handle, ens160_data_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    uint8_t reg = ENS160_REG_DEV_STATUS;
    uint8_t status = 0;
    esp_err_t err = i2c_master_transmit_receive(handle->dev, &reg, 1, &status, 1, handle->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t validity = status & ENS160_STATUS_VALIDITY_MASK;
    if ((status & ENS160_STATUS_STATER) != 0) {
        out->data_error = true;
        return ESP_ERR_INVALID_RESPONSE;
    }
    if ((status & ENS160_STATUS_STATAS) == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (validity == ENS160_VALIDITY_INVALID) {
        out->data_error = true;
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (validity == ENS160_VALIDITY_WARMUP ||
        validity == ENS160_VALIDITY_STARTUP) {
        return ESP_ERR_INVALID_STATE;
    }
    if ((status & ENS160_STATUS_NEWDAT) == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    out->valid = true;

    /* AQI(1) + TVOC(2) + eCO2(2)，一次读 5 字节。 */
    uint8_t buf[5] = {0};
    reg = ENS160_REG_DATA_AQI;
    err = i2c_master_transmit_receive(handle->dev, &reg, 1, buf, sizeof(buf), handle->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    out->aqi = (uint8_t)(buf[0] & 0x07U);
    out->tvoc_ppb = (uint16_t)(buf[1] | (buf[2] << 8));
    out->eco2_ppm = (uint16_t)(buf[3] | (buf[4] << 8));
    return ESP_OK;
}

esp_err_t ens160_set_temp_humidity(ens160_handle_t handle, float temp_c, float humidity_pct)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint16_t temp_code = (uint16_t)((temp_c + 273.15f) * 64.0f);
    uint16_t hum_code = (uint16_t)(humidity_pct * 64.0f);
    uint8_t buf[5] = {
        ENS160_REG_TEMP_IN_L,
        (uint8_t)(temp_code & 0xFF),
        (uint8_t)(temp_code >> 8),
        (uint8_t)(hum_code & 0xFF),
        (uint8_t)(hum_code >> 8),
    };
    return i2c_master_transmit(handle->dev, buf, sizeof(buf), handle->timeout_ms);
}

esp_err_t ens160_deinit(ens160_handle_t handle)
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
