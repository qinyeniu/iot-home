#include "ld2410c_uart.h"

#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "driver/uart.h"

#define LD2410C_UART_NUM      UART_NUM_0
#define LD2410C_UART_BUF_SIZE (1024)
#define LD2410C_UART_TAG       "ld2410c_uart"

/* 数据帧内固定字段偏移（相对帧头后第一个字节） */
#define LD2410C_UART_OFF_TARGET_STATE   8
#define LD2410C_UART_OFF_MOVING_DIST 9
#define LD2410C_UART_OFF_MOVING_ENERGY 11
#define LD2410C_UART_OFF_STATIC_DIST   12
#define LD2410C_UART_OFF_STATIC_ENERGY 14
#define LD2410C_UART_OFF_DETECT_DIST   15

/* 帧解析状态机 */
typedef enum {
    LD2410C_STATE_WAIT_HEAD0 = 0,
    LD2410C_STATE_WAIT_HEAD1,
    LD2410C_STATE_WAIT_HEAD2,
    LD2410C_STATE_WAIT_HEAD3,
    LD2410C_STATE_BODY,
    LD2410C_STATE_WAIT_TAIL0,
    LD2410C_STATE_WAIT_TAIL1,
    LD2410C_STATE_WAIT_TAIL2,
    LD2410C_STATE_WAIT_TAIL3,
} ld2410c_parse_state_t;

/* 解析上下文 */
typedef struct {
    uint8_t  buf[LD2410C_UART_FRAME_LEN];
    int      len;
    ld2410c_parse_state_t state;
} ld2410c_parser_t;

/* 环形缓冲（static，避免大数组进任务栈） */
static uint8_t s_ring[LD2410C_UART_BUF_SIZE];
static volatile int s_ring_head = 0;
static volatile int s_ring_tail = 0;

static ld2410c_parser_t s_parser;
static bool s_parser_valid = false;
static bool s_uart_installed = false;

static int ld2410c_uart_ring_byte_available(void)
{
    int head = s_ring_head;
    int tail = s_ring_tail;
    if (head >= tail) {
        return head - tail;
    }
    return (int)sizeof(s_ring) - tail + head;
}

static int ld2410c_uart_ring_read_byte(void)
{
    if (ld2410c_uart_ring_byte_available() == 0) {
        return -1;
    }
    int b = s_ring[s_ring_tail];
    s_ring_tail++;
    if (s_ring_tail >= (int)sizeof(s_ring)) {
        s_ring_tail = 0;
    }
    return b;
}

/*
 * 重同步时不能直接丢弃当前字节：噪声或串口丢字节会让下一帧的帧头
 * 恰好落在任意中间状态，丢掉这个 0xF4 会连带吞掉整帧。
 */
static void ld2410c_parser_resync(uint8_t byte)
{
    if (byte == LD2410C_UART_FRAME_HEAD0) {
        s_parser.buf[0] = byte;
        s_parser.len = 1;
        s_parser.state = LD2410C_STATE_WAIT_HEAD1;
    } else {
        s_parser.len = 0;
        s_parser.state = LD2410C_STATE_WAIT_HEAD0;
    }
}

/* 状态机处理单个字节；返回 true 表示收到一帧完整帧 */
static bool ld2410c_uart_feed_byte(uint8_t byte)
{
    if (!s_parser_valid) {
        return false;
    }

    switch (s_parser.state) {
    case LD2410C_STATE_WAIT_HEAD0:
        if (byte == LD2410C_UART_FRAME_HEAD0) {
            s_parser.buf[0] = byte;
            s_parser.len = 1;
            s_parser.state = LD2410C_STATE_WAIT_HEAD1;
        }
        break;
    case LD2410C_STATE_WAIT_HEAD1:
        if (byte == LD2410C_UART_FRAME_HEAD1) {
            s_parser.buf[1] = byte;
            s_parser.len = 2;
            s_parser.state = LD2410C_STATE_WAIT_HEAD2;
        } else {
            ld2410c_parser_resync(byte);
        }
        break;
    case LD2410C_STATE_WAIT_HEAD2:
        if (byte == LD2410C_UART_FRAME_HEAD2) {
            s_parser.buf[2] = byte;
            s_parser.len = 3;
            s_parser.state = LD2410C_STATE_WAIT_HEAD3;
        } else {
            ld2410c_parser_resync(byte);
        }
        break;
    case LD2410C_STATE_WAIT_HEAD3:
        if (byte == LD2410C_UART_FRAME_HEAD3) {
            s_parser.buf[3] = byte;
            s_parser.len = 4;
            s_parser.state = LD2410C_STATE_BODY;
        } else {
            ld2410c_parser_resync(byte);
        }
        break;
    case LD2410C_STATE_BODY:
        s_parser.buf[s_parser.len++] = byte;
        if (s_parser.len >= LD2410C_UART_FRAME_LEN - 4) {
            s_parser.state = LD2410C_STATE_WAIT_TAIL0;
        }
        break;
    case LD2410C_STATE_WAIT_TAIL0:
        if (byte == LD2410C_UART_FRAME_TAIL0) {
            s_parser.buf[s_parser.len++] = byte;
            s_parser.state = LD2410C_STATE_WAIT_TAIL1;
        } else {
            /* 帧尾错误：丢弃整帧，重新同步 */
            ld2410c_parser_resync(byte);
        }
        break;
    case LD2410C_STATE_WAIT_TAIL1:
        if (byte == LD2410C_UART_FRAME_TAIL1) {
            s_parser.buf[s_parser.len++] = byte;
            s_parser.state = LD2410C_STATE_WAIT_TAIL2;
        } else {
            ld2410c_parser_resync(byte);
        }
        break;
    case LD2410C_STATE_WAIT_TAIL2:
        if (byte == LD2410C_UART_FRAME_TAIL2) {
            s_parser.buf[s_parser.len++] = byte;
            s_parser.state = LD2410C_STATE_WAIT_TAIL3;
        } else {
            ld2410c_parser_resync(byte);
        }
        break;
    case LD2410C_STATE_WAIT_TAIL3:
        if (byte == LD2410C_UART_FRAME_TAIL3) {
            s_parser.buf[s_parser.len++] = byte;
            s_parser.state = LD2410C_STATE_WAIT_HEAD0;
            return true;
        }
        ld2410c_parser_resync(byte);
        break;
    default:
        s_parser.state = LD2410C_STATE_WAIT_HEAD0;
        break;
    }
    return false;
}

/* 从环形缓冲读入状态机，返回收到的帧数 */
static int ld2410c_uart_drain(void)
{
    int frames = 0;
    while (ld2410c_uart_ring_byte_available() > 0) {
        int b = ld2410c_uart_ring_read_byte();
        if (b < 0) {
            break;
        }
        if (ld2410c_uart_feed_byte((uint8_t)b)) {
            frames++;
        }
    }
    return frames;
}

static void ld2410c_uart_parse_frame(const uint8_t *buf, ld2410c_sample_t *out)
{
    memset(out, 0, sizeof(*out));
    if (buf[0] != LD2410C_UART_FRAME_HEAD0) {
        return;
    }
    out->present = true;
    out->target_state    = buf[LD2410C_UART_OFF_TARGET_STATE];
    out->moving_dist_cm  = (uint16_t)buf[LD2410C_UART_OFF_MOVING_DIST] |
                           ((uint16_t)buf[LD2410C_UART_OFF_MOVING_DIST + 1] << 8);
    out->moving_energy   = buf[LD2410C_UART_OFF_MOVING_ENERGY];
    out->static_dist_cm = (uint16_t)buf[LD2410C_UART_OFF_STATIC_DIST] |
                           ((uint16_t)buf[LD2410C_UART_OFF_STATIC_DIST + 1] << 8);
    out->static_energy  = buf[LD2410C_UART_OFF_STATIC_ENERGY];
    out->detect_dist_cm = (uint16_t)buf[LD2410C_UART_OFF_DETECT_DIST] |
                          ((uint16_t)buf[LD2410C_UART_OFF_DETECT_DIST + 1] << 8);
}

esp_err_t ld2410c_uart_init(int tx_pin, int rx_pin)
{
    if (tx_pin < 0 || rx_pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_uart_installed) {
        return ESP_OK;
    }

    uart_config_t uart_cfg = {
        .baud_rate = LD2410C_UART_BAUD_DEFAULT,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(LD2410C_UART_NUM, LD2410C_UART_BUF_SIZE * 2,
                                        0, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(LD2410C_UART_TAG, "UART install failed: %s", esp_err_to_name(err));
        return err;
    }
    err = uart_param_config(LD2410C_UART_NUM, &uart_cfg);
    if (err != ESP_OK) {
        uart_driver_delete(LD2410C_UART_NUM);
        return err;
    }
    err = uart_set_pin(LD2410C_UART_NUM, tx_pin, rx_pin,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        uart_driver_delete(LD2410C_UART_NUM);
        return err;
    }

    memset(s_ring, 0, sizeof(s_ring));
    s_ring_head = 0;
    s_ring_tail = 0;
    memset(&s_parser, 0, sizeof(s_parser));
    s_parser.state = LD2410C_STATE_WAIT_HEAD0;
    s_parser_valid = true;
    s_uart_installed = true;

    ESP_LOGI(LD2410C_UART_TAG, "UART0 configured on TX=IO%d RX=IO%d baud=%u",
             tx_pin, rx_pin, LD2410C_UART_BAUD_DEFAULT);
    return ESP_OK;
}

esp_err_t ld2410c_uart_read(ld2410c_sample_t *out, uint32_t timeout_ms)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_uart_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_parser_valid && s_parser.len == LD2410C_UART_FRAME_LEN) {
        /* 状态机里已有一整帧缓存 */
        ld2410c_uart_parse_frame(s_parser.buf, out);
        s_parser.len = 0;
        s_parser.state = LD2410C_STATE_WAIT_HEAD0;
        return ESP_OK;
    }

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    int frames = 0;

    /* 先消费环形缓冲里已有的数据 */
    frames = ld2410c_uart_drain();
    if (frames > 0) {
        ld2410c_uart_parse_frame(s_parser.buf, out);
        s_parser.len = 0;
        s_parser.state = LD2410C_STATE_WAIT_HEAD0;
        return ESP_OK;
    }

    while (1) {
        TickType_t now = xTaskGetTickCount();
        int32_t remaining = (int32_t)(deadline - now);
        if (remaining <= 0) {
            break;
        }

        uint8_t tmp[128];
        int n = uart_read_bytes(LD2410C_UART_NUM, tmp, sizeof(tmp),
                               pdMS_TO_TICKS(remaining));
        if (n <= 0) {
            continue;
        }

        /* 写入环形缓冲 */
        for (int i = 0; i < n; i++) {
            int next = (s_ring_head + 1) % (int)sizeof(s_ring);
            if (next == s_ring_tail) {
                /* 缓冲满：丢最旧字节（覆盖策略） */
                s_ring_tail = (s_ring_tail + 1) % (int)sizeof(s_ring);
            }
            s_ring[s_ring_head] = tmp[i];
            s_ring_head = next;
        }

        frames = ld2410c_uart_drain();
        if (frames > 0) {
            ld2410c_uart_parse_frame(s_parser.buf, out);
            s_parser.len = 0;
            s_parser.state = LD2410C_STATE_WAIT_HEAD0;
            return ESP_OK;
        }
    }

    /* 半帧不能跨读取周期复用，否则下一帧会被拼进上一帧的数据区。 */
    s_parser.len = 0;
    s_parser.state = LD2410C_STATE_WAIT_HEAD0;
    return ESP_ERR_TIMEOUT;
}
