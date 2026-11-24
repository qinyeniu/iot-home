#include "iot_sensor_ld2410c.h"

#include <stdlib.h>
#include <string.h>

#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define LD2410C_UART_PORT UART_NUM_0
#define LD2410C_UART_RX_BUF_SIZE 1024
#define LD2410C_BAUD_MIN 9600U
#define LD2410C_BAUD_MAX 4000000U

static const char *TAG = "ld2410c";

typedef enum {
    LD2410C_STATE_HEAD0 = 0,
    LD2410C_STATE_HEAD1,
    LD2410C_STATE_HEAD2,
    LD2410C_STATE_HEAD3,
    LD2410C_STATE_LEN0,
    LD2410C_STATE_LEN1,
    LD2410C_STATE_BODY,
    LD2410C_STATE_TAIL0,
    LD2410C_STATE_TAIL1,
    LD2410C_STATE_TAIL2,
    LD2410C_STATE_TAIL3,
} ld2410c_parser_state_t;

struct iot_ld2410c_device {
    iot_ld2410c_config_t config;
    iot_ld2410c_transport_t transport;
    iot_ld2410c_parser_t parser;
    iot_driver_health_t health;
    bool uart_installed;
    bool gpio_ready;
    uint32_t uart_timeouts;
};

static iot_ld2410c_handle_t s_uart_owner;

static void parser_restart(iot_ld2410c_parser_t *parser)
{
    parser->len = 0U;
    parser->body_len = 0U;
    parser->state = LD2410C_STATE_HEAD0;
}

static void parser_restart_at_head(iot_ld2410c_parser_t *parser, uint8_t byte)
{
    parser->len = 1U;
    parser->body_len = 0U;
    parser->buf[0] = byte;
    parser->state = LD2410C_STATE_HEAD1;
}

static void parser_discard(iot_ld2410c_parser_t *parser, uint8_t byte)
{
    parser->frames_discarded++;
    parser_restart(parser);
    if (byte == 0xF4U) {
        parser_restart_at_head(parser, byte);
    }
}

void iot_ld2410c_parser_reset(iot_ld2410c_parser_t *parser)
{
    if (parser == NULL) {
        return;
    }
    memset(parser, 0, sizeof(*parser));
    parser->state = LD2410C_STATE_HEAD0;
}

bool iot_ld2410c_parser_feed(iot_ld2410c_parser_t *parser, uint8_t byte)
{
    if (parser == NULL) {
        return false;
    }

    switch (parser->state) {
    case LD2410C_STATE_HEAD0:
        if (byte == 0xF4U) {
            parser_restart_at_head(parser, byte);
        }
        break;
    case LD2410C_STATE_HEAD1:
        if (byte == 0xF3U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_HEAD2;
        } else {
            parser_discard(parser, byte);
        }
        break;
    case LD2410C_STATE_HEAD2:
        if (byte == 0xF2U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_HEAD3;
        } else {
            parser_discard(parser, byte);
        }
        break;
    case LD2410C_STATE_HEAD3:
        if (byte == 0xF1U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_LEN0;
        } else {
            parser_discard(parser, byte);
        }
        break;
    case LD2410C_STATE_LEN0:
        parser->buf[parser->len++] = byte;
        parser->state = LD2410C_STATE_LEN1;
        break;
    case LD2410C_STATE_LEN1: {
        uint16_t body_len;

        if (parser->len >= sizeof(parser->buf)) {
            parser_discard(parser, byte);
            break;
        }
        parser->buf[parser->len++] = byte;
        body_len = (uint16_t)parser->buf[4] |
                   ((uint16_t)parser->buf[5] << 8);
        if (body_len < IOT_LD2410C_BODY_LEN_BASIC ||
            body_len > IOT_LD2410C_MAX_BODY_LEN) {
            parser_discard(parser, byte);
            break;
        }
        parser->body_len = body_len;
        parser->state = LD2410C_STATE_BODY;
        break;
    }
    case LD2410C_STATE_BODY:
        if (parser->len >= sizeof(parser->buf)) {
            parser_discard(parser, byte);
            break;
        }
        parser->buf[parser->len++] = byte;
        if (parser->len >= (uint16_t)(6U + parser->body_len)) {
            parser->state = LD2410C_STATE_TAIL0;
        }
        break;
    case LD2410C_STATE_TAIL0:
        if (byte == 0xF8U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_TAIL1;
        } else {
            parser_discard(parser, byte);
        }
        break;
    case LD2410C_STATE_TAIL1:
        if (byte == 0xF7U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_TAIL2;
        } else {
            parser_discard(parser, byte);
        }
        break;
    case LD2410C_STATE_TAIL2:
        if (byte == 0xF6U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_TAIL3;
        } else {
            parser_discard(parser, byte);
        }
        break;
    case LD2410C_STATE_TAIL3:
        if (byte == 0xF5U) {
            parser->buf[parser->len++] = byte;
            parser->state = LD2410C_STATE_HEAD0;
            parser->frames_ok++;
            return true;
        }
        parser_discard(parser, byte);
        break;
    default:
        parser_restart(parser);
        break;
    }
    return false;
}

iot_sensor_error_t iot_ld2410c_decode_frame(const uint8_t *frame,
                                            size_t frame_len,
                                            iot_ld2410c_sample_t *out)
{
    iot_ld2410c_sample_t sample;
    uint16_t body_len;
    uint8_t type;
    size_t tail_index;

    if (frame == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    if (frame_len < 10U + IOT_LD2410C_BODY_LEN_BASIC) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }
    if (frame[0] != 0xF4U || frame[1] != 0xF3U || frame[2] != 0xF2U ||
        frame[3] != 0xF1U) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    body_len = (uint16_t)frame[4] | ((uint16_t)frame[5] << 8);
    if (body_len < IOT_LD2410C_BODY_LEN_BASIC ||
        body_len > IOT_LD2410C_MAX_BODY_LEN ||
        frame_len != (size_t)(10U + body_len)) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    type = frame[6];
    if (type != IOT_LD2410C_TYPE_BASIC &&
        type != IOT_LD2410C_TYPE_ENGINEERING) {
        return IOT_SENSOR_ERR_UNSUPPORTED;
    }
    if (frame[7] != 0xAAU) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    tail_index = 6U + body_len - 2U;
    if (frame[tail_index] != 0x55U || frame[tail_index + 1U] != 0x00U) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }
    if (frame[frame_len - 4U] != 0xF8U ||
        frame[frame_len - 3U] != 0xF7U ||
        frame[frame_len - 2U] != 0xF6U ||
        frame[frame_len - 1U] != 0xF5U) {
        return IOT_SENSOR_ERR_PROTOCOL;
    }

    memset(&sample, 0, sizeof(sample));
    sample.target_state = frame[8];
    if (sample.target_state > 3U) {
        return IOT_SENSOR_ERR_RANGE;
    }
    sample.present = true;
    sample.moving_dist_cm = (uint16_t)frame[9] |
                            ((uint16_t)frame[10] << 8);
    sample.moving_energy = frame[11];
    sample.static_dist_cm = (uint16_t)frame[12] |
                            ((uint16_t)frame[13] << 8);
    sample.static_energy = frame[14];
    sample.detect_dist_cm = (uint16_t)frame[15] |
                            ((uint16_t)frame[16] << 8);
    *out = sample;
    return IOT_SENSOR_OK;
}

static esp_err_t ld2410c_uart_start(iot_ld2410c_handle_t handle)
{
    uart_config_t uart_cfg = {
        .baud_rate = (int)handle->config.baud_rate,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err;

    if (handle->uart_installed) {
        return ESP_OK;
    }
    if (s_uart_owner != NULL && s_uart_owner != handle) {
        return ESP_ERR_INVALID_STATE;
    }

    err = uart_driver_install(LD2410C_UART_PORT,
                              LD2410C_UART_RX_BUF_SIZE * 2, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }
    err = uart_param_config(LD2410C_UART_PORT, &uart_cfg);
    if (err == ESP_OK) {
        err = uart_set_pin(LD2410C_UART_PORT, handle->config.tx_pin,
                           handle->config.rx_pin, UART_PIN_NO_CHANGE,
                           UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        uart_driver_delete(LD2410C_UART_PORT);
        return err;
    }

    iot_ld2410c_parser_reset(&handle->parser);
    handle->uart_installed = true;
    handle->uart_timeouts = 0U;
    s_uart_owner = handle;
    return ESP_OK;
}

static void ld2410c_uart_stop(iot_ld2410c_handle_t handle)
{
    if (!handle->uart_installed) {
        return;
    }
    uart_driver_delete(LD2410C_UART_PORT);
    handle->uart_installed = false;
    if (s_uart_owner == handle) {
        s_uart_owner = NULL;
    }
}

static esp_err_t ld2410c_gpio_start(iot_ld2410c_handle_t handle)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << handle->config.out_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err;

    if (!GPIO_IS_VALID_GPIO(handle->config.out_gpio)) {
        return ESP_ERR_INVALID_ARG;
    }
    err = gpio_config(&io);
    if (err == ESP_OK) {
        handle->gpio_ready = true;
    }
    return err;
}

static void ld2410c_gpio_stop(iot_ld2410c_handle_t handle)
{
    if (!handle->gpio_ready) {
        return;
    }
    (void)gpio_reset_pin(handle->config.out_gpio);
    handle->gpio_ready = false;
}

static esp_err_t ld2410c_read_gpio(iot_ld2410c_handle_t handle,
                                   iot_ld2410c_sample_t *out)
{
    int level;
    bool occupied;

    if (!handle->gpio_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    level = gpio_get_level(handle->config.out_gpio);
    occupied = handle->config.active_high ? (level != 0) : (level == 0);

    memset(out, 0, sizeof(*out));
    out->present = true;
    out->target_state = occupied ? 1U : 0U;
    out->gpio_fallback = true;
    return ESP_OK;
}

esp_err_t iot_ld2410c_init(const iot_ld2410c_config_t *config,
                           iot_ld2410c_handle_t *out)
{
    iot_ld2410c_handle_t handle;
    esp_err_t err;

    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (config->transport != IOT_LD2410C_TRANSPORT_UART &&
        config->transport != IOT_LD2410C_TRANSPORT_GPIO) {
        return ESP_ERR_INVALID_ARG;
    }

    handle = calloc(1U, sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }
    handle->config = *config;
    if (handle->config.baud_rate == 0U) {
        handle->config.baud_rate = IOT_LD2410C_BAUD_DEFAULT;
    }
    if (handle->config.timeout_ms == 0U) {
        handle->config.timeout_ms = IOT_LD2410C_TIMEOUT_MS_DEFAULT;
    }
    if (handle->config.baud_rate < LD2410C_BAUD_MIN ||
        handle->config.baud_rate > LD2410C_BAUD_MAX ||
        handle->config.timeout_ms > IOT_LD2410C_TIMEOUT_MS_MAX) {
        free(handle);
        return ESP_ERR_INVALID_ARG;
    }
    if (handle->config.transport == IOT_LD2410C_TRANSPORT_UART) {
        if (handle->config.tx_pin < 0 || handle->config.rx_pin < 0 ||
            handle->config.tx_pin == handle->config.rx_pin) {
            free(handle);
            return ESP_ERR_INVALID_ARG;
        }
    }
    if ((handle->config.transport == IOT_LD2410C_TRANSPORT_GPIO ||
         handle->config.allow_gpio_fallback) &&
        !GPIO_IS_VALID_GPIO(handle->config.out_gpio)) {
        free(handle);
        return ESP_ERR_INVALID_ARG;
    }

    handle->transport = handle->config.transport;
    iot_sensor_health_reset(&handle->health);
    iot_sensor_health_mark_initialized(&handle->health);
    iot_ld2410c_parser_reset(&handle->parser);

    if (handle->transport == IOT_LD2410C_TRANSPORT_UART) {
        err = ld2410c_uart_start(handle);
        if (handle->config.allow_gpio_fallback) {
            esp_err_t gpio_err = ld2410c_gpio_start(handle);
            if (err != ESP_OK && gpio_err == ESP_OK) {
                handle->transport = IOT_LD2410C_TRANSPORT_GPIO;
                err = ESP_OK;
            }
        }
    } else {
        err = ld2410c_gpio_start(handle);
    }
    if (err != ESP_OK) {
        iot_sensor_health_mark_deinitialized(&handle->health);
        free(handle);
        return err;
    }

    *out = handle;
    return ESP_OK;
}

esp_err_t iot_ld2410c_probe(iot_ld2410c_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (handle->transport == IOT_LD2410C_TRANSPORT_UART) {
        if (!handle->uart_installed || s_uart_owner != handle) {
            return ESP_ERR_INVALID_STATE;
        }
    } else if (!handle->gpio_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

static esp_err_t ld2410c_read_uart(iot_ld2410c_handle_t handle,
                                   iot_ld2410c_sample_t *out,
                                   uint32_t timeout_ms)
{
    TickType_t deadline = xTaskGetTickCount() +
                          pdMS_TO_TICKS(timeout_ms);

    while ((int32_t)(deadline - xTaskGetTickCount()) > 0) {
        uint8_t tmp[64];
        int remaining = (int32_t)(deadline - xTaskGetTickCount());
        int count;

        if (remaining <= 0) {
            break;
        }
        count = uart_read_bytes(LD2410C_UART_PORT, tmp, sizeof(tmp),
                                pdMS_TO_TICKS((uint32_t)remaining));
        if (count < 0) {
            iot_sensor_health_on_failure(&handle->health,
                                         IOT_SENSOR_ERR_BUS,
                                         esp_timer_get_time());
            return (esp_err_t)count;
        }
        for (int i = 0; i < count; ++i) {
            iot_sensor_error_t decode_error;
            iot_ld2410c_sample_t sample;

            if (!iot_ld2410c_parser_feed(&handle->parser, tmp[i])) {
                continue;
            }
            decode_error = iot_ld2410c_decode_frame(
                handle->parser.buf, handle->parser.len, &sample);
            if (decode_error == IOT_SENSOR_OK) {
                handle->uart_timeouts = 0U;
                iot_sensor_health_on_success(&handle->health,
                                             esp_timer_get_time(), true);
                *out = sample;
                return ESP_OK;
            }
            iot_sensor_health_on_failure(&handle->health, decode_error,
                                         esp_timer_get_time());
        }
    }

    iot_sensor_health_on_failure(&handle->health, IOT_SENSOR_ERR_TIMEOUT,
                                 esp_timer_get_time());
    handle->uart_timeouts++;
    if (handle->config.allow_gpio_fallback && handle->gpio_ready &&
        handle->uart_timeouts >= IOT_LD2410C_UART_TIMEOUTS_BEFORE_FALLBACK) {
        ESP_LOGW(TAG, "UART silent for %lu read(s); using GPIO OUT fallback",
                 (unsigned long)handle->uart_timeouts);
        handle->transport = IOT_LD2410C_TRANSPORT_GPIO;
        {
            esp_err_t err = ld2410c_read_gpio(handle, out);
            if (err == ESP_OK) {
                iot_sensor_health_on_success(&handle->health,
                                             esp_timer_get_time(), true);
            }
            return err;
        }
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t iot_ld2410c_read(iot_ld2410c_handle_t handle,
                           iot_ld2410c_sample_t *out, uint32_t timeout_ms)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (timeout_ms == 0U) {
        timeout_ms = handle->config.timeout_ms;
    }
    if (timeout_ms > IOT_LD2410C_TIMEOUT_MS_MAX) {
        return ESP_ERR_INVALID_ARG;
    }

    if (handle->transport == IOT_LD2410C_TRANSPORT_GPIO) {
        esp_err_t err = ld2410c_read_gpio(handle, out);
        if (err == ESP_OK) {
            iot_sensor_health_on_success(&handle->health,
                                         esp_timer_get_time(), true);
        }
        return err;
    }
    return ld2410c_read_uart(handle, out, timeout_ms);
}

static void ld2410c_record_recover_failure(iot_ld2410c_handle_t handle,
                                           esp_err_t err)
{
    iot_sensor_error_t error = (err == ESP_ERR_TIMEOUT)
                                   ? IOT_SENSOR_ERR_TIMEOUT
                                   : IOT_SENSOR_ERR_BUS;

    handle->health.online = false;
    handle->health.last_error = error;
    handle->health.consecutive_failures++;
    handle->health.last_error_us = esp_timer_get_time();
    if (error == IOT_SENSOR_ERR_TIMEOUT) {
        handle->health.timeout_errors++;
    } else {
        handle->health.bus_errors++;
    }
}

esp_err_t iot_ld2410c_recover(iot_ld2410c_handle_t handle)
{
    esp_err_t err;

    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    iot_sensor_health_on_recover_attempt(&handle->health);

    if (handle->config.transport == IOT_LD2410C_TRANSPORT_UART) {
        ld2410c_uart_stop(handle);
        iot_ld2410c_parser_reset(&handle->parser);
        err = ld2410c_uart_start(handle);
        if (err == ESP_OK) {
            handle->transport = IOT_LD2410C_TRANSPORT_UART;
            iot_sensor_health_on_recover_result(&handle->health, true,
                                                esp_timer_get_time());
            return ESP_OK;
        }
        if (handle->config.allow_gpio_fallback) {
            err = ld2410c_gpio_start(handle);
            if (err == ESP_OK) {
                handle->transport = IOT_LD2410C_TRANSPORT_GPIO;
                iot_sensor_health_on_recover_result(&handle->health, true,
                                                    esp_timer_get_time());
                return ESP_OK;
            }
        }
        ld2410c_record_recover_failure(handle, err);
        iot_sensor_health_on_recover_result(&handle->health, false,
                                            esp_timer_get_time());
        return err;
    }

    ld2410c_gpio_stop(handle);
    err = ld2410c_gpio_start(handle);
    if (err != ESP_OK) {
        ld2410c_record_recover_failure(handle, err);
    }
    iot_sensor_health_on_recover_result(&handle->health, err == ESP_OK,
                                        esp_timer_get_time());
    return err;
}

esp_err_t iot_ld2410c_get_health(iot_ld2410c_handle_t handle,
                                 iot_driver_health_t *out)
{
    if (handle == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = handle->health;
    return ESP_OK;
}

esp_err_t iot_ld2410c_deinit(iot_ld2410c_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    ld2410c_uart_stop(handle);
    ld2410c_gpio_stop(handle);
    iot_sensor_health_mark_deinitialized(&handle->health);
    free(handle);
    return ESP_OK;
}
