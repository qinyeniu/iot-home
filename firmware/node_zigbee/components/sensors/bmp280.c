#include "bmp280.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#define BMP280_REG_DIG_T1       0x88
#define BMP280_REG_DIG_P9       0x9E
#define BMP280_REG_CHIP_ID      0xD0
#define BMP280_REG_CTRL_MEAS    0xF4
#define BMP280_REG_CONFIG       0xF5
#define BMP280_REG_PRESS_MSB    0xF7

#define BMP280_CTRL_MEAS_NORMAL 0x27  /* osrs_t=x1, osrs_p=x1, normal mode */
#define BMP280_CONFIG_DEFAULT   0x00

#define BMP280_CALIB_DATA_LEN   24
#define BMP280_MEAS_DATA_LEN    6

static const char *TAG = "bmp280";

struct bmp280_device {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint32_t timeout_ms;

    uint16_t dig_t1;
    int16_t  dig_t2;
    int16_t  dig_t3;
    uint16_t dig_p1;
    int16_t  dig_p2;
    int16_t  dig_p3;
    int16_t  dig_p4;
    int16_t  dig_p5;
    int16_t  dig_p6;
    int16_t  dig_p7;
    int16_t  dig_p8;
    int16_t  dig_p9;
};

static esp_err_t bmp280_read_calibration(bmp280_handle_t h)
{
    uint8_t reg = BMP280_REG_DIG_T1;
    uint8_t buf[BMP280_CALIB_DATA_LEN];

    esp_err_t err = i2c_master_transmit_receive(h->dev, &reg, 1, buf, sizeof(buf), h->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    h->dig_t1 = (uint16_t)(buf[0] | (buf[1] << 8));
    h->dig_t2 = (int16_t)(uint16_t)(buf[2] | (buf[3] << 8));
    h->dig_t3 = (int16_t)(uint16_t)(buf[4] | (buf[5] << 8));
    h->dig_p1 = (uint16_t)(buf[6] | (buf[7] << 8));
    h->dig_p2 = (int16_t)(uint16_t)(buf[8] | (buf[9] << 8));
    h->dig_p3 = (int16_t)(uint16_t)(buf[10] | (buf[11] << 8));
    h->dig_p4 = (int16_t)(uint16_t)(buf[12] | (buf[13] << 8));
    h->dig_p5 = (int16_t)(uint16_t)(buf[14] | (buf[15] << 8));
    h->dig_p6 = (int16_t)(uint16_t)(buf[16] | (buf[17] << 8));
    h->dig_p7 = (int16_t)(uint16_t)(buf[18] | (buf[19] << 8));
    h->dig_p8 = (int16_t)(uint16_t)(buf[20] | (buf[21] << 8));
    h->dig_p9 = (int16_t)(uint16_t)(buf[22] | (buf[23] << 8));

    return ESP_OK;
}

static esp_err_t bmp280_read_raw(bmp280_handle_t h, int32_t *adc_temp, int32_t *adc_press)
{
    uint8_t reg = BMP280_REG_PRESS_MSB;
    uint8_t buf[BMP280_MEAS_DATA_LEN];

    esp_err_t err = i2c_master_transmit_receive(h->dev, &reg, 1, buf, sizeof(buf), h->timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    *adc_press = ((int32_t)buf[0] << 12) | ((int32_t)buf[1] << 4) | ((int32_t)buf[2] >> 4);
    *adc_temp  = ((int32_t)buf[3] << 12) | ((int32_t)buf[4] << 4) | ((int32_t)buf[5] >> 4);
    return ESP_OK;
}

static void bmp280_compensate(bmp280_handle_t h, int32_t adc_temp, int32_t adc_press, bmp280_data_t *out)
{
    double var1;
    double var2;
    double t_fine;

    var1 = (((double)adc_temp) / 16384.0 - ((double)h->dig_t1) / 1024.0) * ((double)h->dig_t2);
    var2 = ((((double)adc_temp) / 131072.0 - ((double)h->dig_t1) / 8192.0) *
            (((double)adc_temp) / 131072.0 - ((double)h->dig_t1) / 8192.0)) *
           ((double)h->dig_t3);
    t_fine = var1 + var2;
    out->temperature_c = (float)(t_fine / 5120.0);

    var1 = (t_fine / 2.0) - 64000.0;
    var2 = var1 * var1 * ((double)h->dig_p6) / 32768.0;
    var2 = var2 + var1 * ((double)h->dig_p5) * 2.0;
    var2 = (var2 / 4.0) + (((double)h->dig_p4) * 65536.0);
    var1 = (((double)h->dig_p3) * var1 * var1 / 524288.0 + ((double)h->dig_p2) * var1) / 524288.0;
    var1 = (1.0 + var1 / 32768.0) * ((double)h->dig_p1);

    if (var1 == 0.0) {
        out->pressure_hpa = 0.0f;
        return;
    }

    double pressure = 1048576.0 - (double)adc_press;
    pressure = (pressure - (var2 / 4096.0)) * 6250.0 / var1;
    var1 = ((double)h->dig_p9) * pressure * pressure / 2147483648.0;
    var2 = pressure * ((double)h->dig_p8) / 32768.0;
    pressure = pressure + (var1 + var2 + ((double)h->dig_p7)) / 16.0;
    out->pressure_hpa = (float)(pressure / 100.0);
}

esp_err_t bmp280_init(const bmp280_config_t *cfg, bmp280_handle_t *out)
{
    if (cfg == NULL || out == NULL || cfg->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    uint8_t addr = (cfg->addr == 0) ? BMP280_I2C_ADDR_DEFAULT : cfg->addr;
    uint32_t speed = (cfg->scl_speed_hz == 0) ? BMP280_I2C_SPEED_DEFAULT : cfg->scl_speed_hz;
    uint32_t timeout_ms = (cfg->timeout_ms == 0) ? 100 : cfg->timeout_ms;

    bmp280_handle_t h = calloc(1, sizeof(*h));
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

    /* 错误芯片 ID 默认拒绝，避免把其他 I2C 设备当成 BMP280。 */
    uint8_t reg = BMP280_REG_CHIP_ID;
    uint8_t chip_id = 0;
    err = i2c_master_transmit_receive(h->dev, &reg, 1, &chip_id, 1, timeout_ms);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }
    if (chip_id != BMP280_CHIP_ID) {
        ESP_LOGW(TAG, "unexpected chip id 0x%02X (expect 0x%02X); rejecting",
                 chip_id, BMP280_CHIP_ID);
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return ESP_ERR_NOT_FOUND;
    }

    /* 配置测量寄存器 */
    uint8_t ctrl[2] = { BMP280_REG_CTRL_MEAS, BMP280_CTRL_MEAS_NORMAL };
    err = i2c_master_transmit(h->dev, ctrl, sizeof(ctrl), timeout_ms);
    if (err == ESP_OK) {
        uint8_t conf[2] = { BMP280_REG_CONFIG, BMP280_CONFIG_DEFAULT };
        err = i2c_master_transmit(h->dev, conf, sizeof(conf), timeout_ms);
    }
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }

    err = bmp280_read_calibration(h);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }

    *out = h;
    return ESP_OK;
}

esp_err_t bmp280_read(const bmp280_handle_t handle, bmp280_data_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    int32_t adc_temp = 0;
    int32_t adc_press = 0;
    esp_err_t err = bmp280_read_raw(handle, &adc_temp, &adc_press);
    if (err != ESP_OK) {
        return err;
    }

    bmp280_compensate(handle, adc_temp, adc_press, out);
    return ESP_OK;
}

esp_err_t bmp280_deinit(bmp280_handle_t handle)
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
