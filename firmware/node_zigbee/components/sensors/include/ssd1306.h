#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSD1306_I2C_ADDR_DEFAULT   0x3C
#define SSD1306_I2C_SPEED_DEFAULT   100000
#define SSD1306_WIDTH               128
#define SSD1306_HEIGHT              64
#define SSD1306_FB_SIZE             ((SSD1306_WIDTH * SSD1306_HEIGHT) / 8)

typedef struct {
    i2c_master_bus_handle_t bus;
    uint8_t addr;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} ssd1306_config_t;

typedef struct {
    bool online;
    uint32_t io_count;
    uint32_t io_error_count;
    uint32_t consecutive_io_errors;
    esp_err_t last_error;
} ssd1306_health_t;

typedef struct ssd1306_device *ssd1306_handle_t;

esp_err_t ssd1306_init(const ssd1306_config_t *cfg, ssd1306_handle_t *out);
esp_err_t ssd1306_probe(ssd1306_handle_t h, bool *present);
esp_err_t ssd1306_recover(ssd1306_handle_t h);
esp_err_t ssd1306_get_health(ssd1306_handle_t h, ssd1306_health_t *out);
esp_err_t ssd1306_deinit(ssd1306_handle_t handle);
esp_err_t ssd1306_clear(ssd1306_handle_t h);
esp_err_t ssd1306_draw_text(ssd1306_handle_t h, int x, int y, const char *text);
esp_err_t ssd1306_draw_text_inv(ssd1306_handle_t h, int x, int y, const char *text);
esp_err_t ssd1306_draw_hline(ssd1306_handle_t h, int x, int y, int w, bool on);
esp_err_t ssd1306_fill_rect(ssd1306_handle_t h, int x, int y, int w, int ht, bool on);
esp_err_t ssd1306_flush(ssd1306_handle_t h);

#ifdef __cplusplus
}
#endif
