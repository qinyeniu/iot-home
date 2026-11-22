#include "ssd1306.h"
#include "ssd1306_internal.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iot_log_throttle.h"

#define SSD1306_TIMEOUT_MS   1000
#define SSD1306_TX_ATTEMPTS 3

/* Control byte: Co=0, D/C#=0 -> command stream; Co=0, D/C#=1 -> data stream */
#define SSD1306_CTRL_CMD     0x00
#define SSD1306_CTRL_DATA     0x40

static const char *TAG = "ssd1306";
static iot_log_throttle_t s_init_fail_log;

bool ssd1306_init_failure_should_log(uint32_t now_ms)
{
    return iot_log_throttle_should_log(&s_init_fail_log, now_ms,
                                       SSD1306_INIT_FAIL_LOG_INTERVAL_MS);
}

uint32_t ssd1306_init_failure_take_suppressed(void)
{
    return iot_log_throttle_take_suppressed(&s_init_fail_log);
}

void ssd1306_note_init_success(void)
{
    iot_log_throttle_reset(&s_init_fail_log);
}

static void ssd1306_log_init_failure(const char *what, esp_err_t err)
{
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (!ssd1306_init_failure_should_log(now_ms)) {
        return;
    }

    uint32_t suppressed = ssd1306_init_failure_take_suppressed();
    if (suppressed > 0U) {
        ESP_LOGE(TAG, "%s failed: %s (%lu retries suppressed)", what,
                 esp_err_to_name(err), (unsigned long)suppressed);
    } else {
        ESP_LOGE(TAG, "%s failed: %s", what, esp_err_to_name(err));
    }
}

struct ssd1306_device {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    uint32_t timeout_ms;
    uint8_t width;
    uint8_t height;
    uint8_t framebuffer[SSD1306_FB_SIZE];
    uint8_t scratch[SSD1306_FB_SIZE];
    bool online;
    uint32_t io_count;
    uint32_t io_error_count;
    uint32_t consecutive_io_errors;
    esp_err_t last_error;
};

static void ssd1306_note_io(ssd1306_handle_t h, esp_err_t err)
{
    h->io_count++;
    if (err == ESP_OK) {
        h->online = true;
        h->consecutive_io_errors = 0U;
    } else {
        h->io_error_count++;
        h->consecutive_io_errors++;
        h->last_error = err;
        h->online = false;
    }
}

static esp_err_t ssd1306_transmit(ssd1306_handle_t h, const uint8_t *buf,
                                  size_t len)
{
    esp_err_t err = i2c_master_transmit(h->dev, buf, len, h->timeout_ms);

    ssd1306_note_io(h, err);
    return err;
}

static esp_err_t ssd1306_write_cmd(ssd1306_handle_t h, const uint8_t *cmds, size_t len)
{
    uint8_t buf[64];
    if (len > sizeof(buf) - 1) {
        return ESP_ERR_INVALID_SIZE;
    }
    buf[0] = SSD1306_CTRL_CMD;
    memcpy(buf + 1, cmds, len);
    return ssd1306_transmit(h, buf, len + 1);
}

static esp_err_t ssd1306_write_data(ssd1306_handle_t h, const uint8_t *data, size_t len)
{
    /* The panel takes one control byte followed by up to 255 data bytes in a
       single I2C transaction. Our largest transfer is one frame (1024 bytes),
       so split it into chunks. */
    uint8_t ctrl = SSD1306_CTRL_DATA;
    size_t off = 0;
    const size_t chunk = 255;
    while (off < len) {
        size_t n = (len - off > chunk) ? chunk : (len - off);
        /* Build a small buffer: control byte + chunk. */
        uint8_t *buf = malloc(n + 1);
        if (buf == NULL) {
            return ESP_ERR_NO_MEM;
        }
        buf[0] = ctrl;
        memcpy(buf + 1, data + off, n);
        esp_err_t err = ssd1306_transmit(h, buf, n + 1);
        free(buf);
        if (err != ESP_OK) {
            return err;
        }
        off += n;
    }
    return ESP_OK;
}

static const uint8_t INIT_CMDS_128X64[] = {
    0xAE,             /* display off */
    0xD5, 0x80,       /* clock divide / oscillator */
    0xA8, 0x3F,       /* multiplex ratio 1/64 */
    0xD3, 0x00,       /* display offset 0 */
    0x40,             /* display start line 0 */
    0xA1,             /* segment remap */
    0xC8,             /* COM scan direction */
    0xDA, 0x12,       /* COM pins: 128x64 alternative mapping */
    0x81, 0xCF,       /* contrast */
    0xD9, 0xF1,       /* pre-charge period */
    0xDB, 0x40,       /* VCOMH deselect level */
    0x8D, 0x14,       /* enable charge pump */
    0xA4,             /* output follows GDDRAM */
    0xA6,             /* normal display */
    0x20, 0x01,       /* vertical addressing mode */
    0x21, 0x00, 0x7F, /* column window 0..127 */
    0x22, 0x00, 0x07, /* page window 0..7 */
    0xAF,             /* display on */
};

esp_err_t ssd1306_init(const ssd1306_config_t *cfg, ssd1306_handle_t *out)
{
    if (cfg == NULL || out == NULL || cfg->bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ssd1306_handle_t h = calloc(1, sizeof(struct ssd1306_device));
    if (h == NULL) {
        return ESP_ERR_NO_MEM;
    }

    h->bus = cfg->bus;
    h->addr = cfg->addr;
    h->timeout_ms = cfg->timeout_ms > 0 ? cfg->timeout_ms : SSD1306_TIMEOUT_MS;
    h->width = SSD1306_WIDTH;
    h->height = SSD1306_HEIGHT;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = cfg->addr,
        .scl_speed_hz = cfg->scl_speed_hz > 0 ? cfg->scl_speed_hz : SSD1306_I2C_SPEED_DEFAULT,
    };
    esp_err_t err = i2c_master_bus_add_device(h->bus, &dev_cfg, &h->dev);
    if (err != ESP_OK) {
        char what[32];
        snprintf(what, sizeof(what), "add device 0x%02x", cfg->addr);
        ssd1306_log_init_failure(what, err);
        free(h);
        return err;
    }

    err = ssd1306_write_cmd(h, INIT_CMDS_128X64, sizeof(INIT_CMDS_128X64));
    if (err != ESP_OK) {
        ssd1306_log_init_failure("init command", err);
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return err;
    }

    memset(h->framebuffer, 0, sizeof(h->framebuffer));
    *out = h;
    ssd1306_note_init_success();
    ESP_LOGI(TAG, "SSD1306 128x64 at 0x%02x initialized", cfg->addr);
    return ESP_OK;
}

esp_err_t ssd1306_probe(ssd1306_handle_t h, bool *present)
{
    if (h == NULL || present == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    *present = false;
    esp_err_t err = i2c_master_probe(h->bus, h->addr, (int)h->timeout_ms);

    ssd1306_note_io(h, err);
    if (err == ESP_OK) {
        *present = true;
    }
    return err;
}

esp_err_t ssd1306_recover(ssd1306_handle_t h)
{
    if (h == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = ssd1306_write_cmd(h, INIT_CMDS_128X64,
                                      sizeof(INIT_CMDS_128X64));
    if (err == ESP_OK) {
        memset(h->framebuffer, 0, sizeof(h->framebuffer));
        memset(h->scratch, 0, sizeof(h->scratch));
    }
    return err;
}

esp_err_t ssd1306_get_health(ssd1306_handle_t h, ssd1306_health_t *out)
{
    if (h == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    out->online = h->online;
    out->io_count = h->io_count;
    out->io_error_count = h->io_error_count;
    out->consecutive_io_errors = h->consecutive_io_errors;
    out->last_error = h->last_error;
    return ESP_OK;
}

esp_err_t ssd1306_deinit(ssd1306_handle_t h)
{
    if (h == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = i2c_master_bus_rm_device(h->dev);
    if (err == ESP_OK) {
        free(h);
    }
    return err;
}

esp_err_t ssd1306_clear(ssd1306_handle_t h)
{
    if (h == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(h->framebuffer, 0, sizeof(h->framebuffer));
    return ESP_OK;
}

/* Compact 5x7 ASCII font, space (0x20) through Z (0x5A). */
static const uint8_t FONT_5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x00,0x00,0x5F,0x00,0x00}, /* ! */
    {0x00,0x07,0x00,0x07,0x00}, /* " */
    {0x14,0x7F,0x14,0x7F,0x14}, /* # */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* $ */
    {0x23,0x13,0x08,0x64,0x62}, /* % */
    {0x36,0x49,0x55,0x22,0x50}, /* & */
    {0x00,0x05,0x03,0x00,0x00}, /* ' */
    {0x00,0x1C,0x22,0x41,0x00}, /* ( */
    {0x00,0x41,0x22,0x1C,0x00}, /* ) */
    {0x08,0x2A,0x1C,0x2A,0x08}, /* * */
    {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x50,0x30,0x00,0x00}, /* , */
    {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x60,0x60,0x00,0x00}, /* . */
    {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */
    {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
    {0x42,0x61,0x51,0x49,0x46}, /* 2 */
    {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
    {0x18,0x14,0x12,0x7F,0x10}, /* 4 */
    {0x27,0x45,0x45,0x45,0x39}, /* 5 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */
    {0x01,0x71,0x09,0x05,0x03}, /* 7 */
    {0x36,0x49,0x49,0x49,0x36}, /* 8 */
    {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
    {0x00,0x36,0x36,0x00,0x00}, /* : */
    {0x00,0x56,0x36,0x00,0x00}, /* ; */
    {0x00,0x08,0x14,0x22,0x41}, /* < */
    {0x14,0x14,0x14,0x14,0x14}, /* = */
    {0x41,0x22,0x14,0x08,0x00}, /* > */
    {0x02,0x01,0x51,0x09,0x06}, /* ? */
    {0x32,0x49,0x79,0x41,0x3E}, /* @ */
    {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */
    {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */
    {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x01,0x01}, /* F */
    {0x3E,0x41,0x41,0x51,0x32}, /* G */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */
    {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */
    {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */
    {0x7F,0x02,0x04,0x02,0x7F}, /* M */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */
    {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */
    {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */
    {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */
    {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */
    {0x7F,0x20,0x18,0x20,0x7F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */
    {0x03,0x04,0x78,0x04,0x03}, /* Y */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */
};

static void ssd1306_draw_char(ssd1306_handle_t h, int x, int y, char ch)
{
    if (ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 'A');
    }
    if (ch == '_') {
        ch = '-';
    }
    if (ch < ' ' || ch > 'Z') {
        return;
    }
    int idx = ch - ' ';
    for (int col = 0; col < 5; col++) {
        uint8_t line = FONT_5x7[idx][col];
        for (int row = 0; row < 7; row++) {
            int px = x + col;
            int py = y + row;
            if ((line & (1 << row)) &&
                px >= 0 && px < h->width &&
                py >= 0 && py < h->height) {
                h->framebuffer[(py / 8) * h->width + px] |=
                    (uint8_t)(1u << (py % 8));
            }
        }
    }
}

esp_err_t ssd1306_draw_text(ssd1306_handle_t h, int x, int y, const char *text)
{
    if (h == NULL || text == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    while (*text != '\0') {
        ssd1306_draw_char(h, x, y, *text);
        x += 6;
        text++;
    }
    return ESP_OK;
}

esp_err_t ssd1306_draw_text_inv(ssd1306_handle_t h, int x, int y, const char *text)
{
    if (h == NULL || text == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    while (*text != '\0') {
        ssd1306_draw_char(h, x, y, *text);
        /* 5x7 glyph: clear a 5x7 block around it for inverted text. */
        for (int col = 0; col < 5; col++) {
            for (int row = 0; row < 7; row++) {
                int px = x + col;
                int py = y + row;
                if (px >= 0 && px < h->width && py >= 0 && py < h->height) {
                    h->framebuffer[(py / 8) * h->width + px] ^=
                        (uint8_t)(1u << (py % 8));
                }
            }
        }
        x += 6;
        text++;
    }
    return ESP_OK;
}

esp_err_t ssd1306_draw_hline(ssd1306_handle_t h, int x, int y, int w, bool on)
{
    if (h == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    for (int i = 0; i < w; i++) {
        int px = x + i;
        int py = y;
        if (px >= 0 && px < h->width && py >= 0 && py < h->height) {
            if (on) {
                h->framebuffer[(py / 8) * h->width + px] |= (uint8_t)(1u << (py % 8));
            } else {
                h->framebuffer[(py / 8) * h->width + px] &= (uint8_t)~(1u << (py % 8));
            }
        }
    }
    return ESP_OK;
}

esp_err_t ssd1306_fill_rect(ssd1306_handle_t h, int x, int y, int w, int ht, bool on)
{
    if (h == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    for (int row = 0; row < ht; row++) {
        ssd1306_draw_hline(h, x, y + row, w, on);
    }
    return ESP_OK;
}

esp_err_t ssd1306_flush(ssd1306_handle_t h)
{
    if (h == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const int pages = h->height / 8;
    uint8_t window_cmds[] = {
        0x20, 0x01,                        /* vertical addressing mode */
        0x21, 0x00, (uint8_t)(h->width - 1U),
        0x22, 0x00, (uint8_t)(pages - 1),
    };
    /* Convert page-major framebuffer to column-major GRAM order. */
    for (int x = 0; x < h->width; x++) {
        for (int page = 0; page < pages; page++) {
            h->scratch[x * pages + page] = h->framebuffer[page * h->width + x];
        }
    }
    esp_err_t err = ssd1306_write_cmd(h, window_cmds, sizeof(window_cmds));
    if (err != ESP_OK) {
        return err;
    }
    return ssd1306_write_data(h, h->scratch, sizeof(h->scratch));
}
