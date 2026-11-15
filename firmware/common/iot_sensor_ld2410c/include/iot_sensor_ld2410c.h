#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_LD2410C_BODY_LEN_BASIC 13U
#define IOT_LD2410C_BODY_LEN_ENGINEERING 35U
#define IOT_LD2410C_MAX_BODY_LEN 56U
#define IOT_LD2410C_MAX_FRAME_LEN (10U + IOT_LD2410C_MAX_BODY_LEN)

#define IOT_LD2410C_TYPE_ENGINEERING 0x01U
#define IOT_LD2410C_TYPE_BASIC 0x02U

#define IOT_LD2410C_BAUD_DEFAULT 256000U
#define IOT_LD2410C_TIMEOUT_MS_DEFAULT 200U
#define IOT_LD2410C_TIMEOUT_MS_MAX 5000U

#define IOT_LD2410C_TX_PIN_DEFAULT 20
#define IOT_LD2410C_RX_PIN_DEFAULT 14
#define IOT_LD2410C_OUT_GPIO_DEFAULT GPIO_NUM_0

#define IOT_LD2410C_UART_TIMEOUTS_BEFORE_FALLBACK 3U

typedef enum {
    IOT_LD2410C_TRANSPORT_UART = 0,
    IOT_LD2410C_TRANSPORT_GPIO,
} iot_ld2410c_transport_t;

typedef struct {
    iot_ld2410c_transport_t transport;
    int tx_pin;
    int rx_pin;
    gpio_num_t out_gpio;
    bool active_high;
    uint32_t baud_rate;
    uint32_t timeout_ms;
    bool allow_gpio_fallback;
} iot_ld2410c_config_t;

typedef struct {
    bool present; /* true 表示本次读取得到有效样本，不代表有人 */
    uint8_t target_state;
    uint16_t moving_dist_cm;
    uint8_t moving_energy;
    uint16_t static_dist_cm;
    uint8_t static_energy;
    uint16_t detect_dist_cm;
    bool gpio_fallback;
} iot_ld2410c_sample_t;

/* 流式分帧器；buf/len/state 由驱动维护，测试可直接检查边界行为。 */
typedef struct {
    uint8_t buf[IOT_LD2410C_MAX_FRAME_LEN];
    uint16_t len;
    uint16_t body_len;
    uint8_t state;
    uint32_t frames_ok;
    uint32_t frames_discarded;
} iot_ld2410c_parser_t;

typedef struct iot_ld2410c_device *iot_ld2410c_handle_t;

void iot_ld2410c_parser_reset(iot_ld2410c_parser_t *parser);

/* 喂入一个字节；返回 true 表示 parser->buf 中已有一帧。 */
bool iot_ld2410c_parser_feed(iot_ld2410c_parser_t *parser, uint8_t byte);

/*
 * 解析完整帧。支持普通帧（0x02，23 字节）和工程帧（0x01，更长），
 * 但两者都要求包含完整目标基本信息。帧头、长度、数据头、帧尾、
 * 0x55 0x00 尾/校验和状态范围任一非法均失败，失败时不修改 out。
 */
iot_sensor_error_t iot_ld2410c_decode_frame(const uint8_t *frame,
                                            size_t frame_len,
                                            iot_ld2410c_sample_t *out);

esp_err_t iot_ld2410c_init(const iot_ld2410c_config_t *config,
                           iot_ld2410c_handle_t *out);
esp_err_t iot_ld2410c_probe(iot_ld2410c_handle_t handle);
esp_err_t iot_ld2410c_read(iot_ld2410c_handle_t handle,
                           iot_ld2410c_sample_t *out, uint32_t timeout_ms);
esp_err_t iot_ld2410c_recover(iot_ld2410c_handle_t handle);
esp_err_t iot_ld2410c_get_health(iot_ld2410c_handle_t handle,
                                 iot_driver_health_t *out);
esp_err_t iot_ld2410c_deinit(iot_ld2410c_handle_t handle);

#ifdef __cplusplus
}
#endif
