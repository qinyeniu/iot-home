#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* LD2410C 数据帧头/帧尾（目标上报帧） */
#define LD2410C_UART_FRAME_HEAD0    0xF4
#define LD2410C_UART_FRAME_HEAD1    0xF3
#define LD2410C_UART_FRAME_HEAD2    0xF2
#define LD2410C_UART_FRAME_HEAD3    0xF1
#define LD2410C_UART_FRAME_TAIL0    0xF8
#define LD2410C_UART_FRAME_TAIL1    0xF7
#define LD2410C_UART_FRAME_TAIL2    0xF6
#define LD2410C_UART_FRAME_TAIL3    0xF5

/* LD2410C 出厂默认波特率 256000 */
#define LD2410C_UART_BAUD_DEFAULT   256000

/* ESP32-C6 侧默认引脚：雷达 UART_Tx -> IO14(RX)，雷达 UART_Rx -> IO20(TX) */
#define LD2410C_UART_RX_PIN_DEFAULT  14
#define LD2410C_UART_TX_PIN_DEFAULT  20

/* 数据帧长度：长度字段(2) + 数据区(13)，不含帧头帧尾；总帧长=头4+15+尾4=23 */
#define LD2410C_UART_FRAME_BODY_LEN 15
#define LD2410C_UART_FRAME_LEN      (4 + LD2410C_UART_FRAME_BODY_LEN + 4)

/* 一帧解析结果 */
typedef struct {
    bool          present;          /* 是否收到过合法帧 */
    uint8_t       target_state;     /* 0 无人 1 运动 2 静止 3 运动+静止 */
    uint16_t      moving_dist_cm;
    uint8_t       moving_energy;
    uint16_t      static_dist_cm;
    uint8_t       static_energy;
    uint16_t      detect_dist_cm;
} ld2410c_sample_t;

/* 初始化 UART（环形缓冲 + 状态机）。tx_pin/rx_pin 为 ESP32 侧引脚。 */
esp_err_t ld2410c_uart_init(int tx_pin, int rx_pin);

/*
 * 读取一帧。
 * - timeout_ms 内等合法帧；成功返回 ESP_OK 并填充 out
 * - 超时返回 ESP_ERR_TIMEOUT（out->present 保持 false）
 * - 参数错误返回 ESP_ERR_INVALID_ARG
 */
esp_err_t ld2410c_uart_read(ld2410c_sample_t *out, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
