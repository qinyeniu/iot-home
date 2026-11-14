#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_AHT21_I2C_ADDR_DEFAULT 0x38U
#define IOT_AHT21_FRAME_SIZE       7U

#define IOT_AHT21_STATUS_BUSY      0x80U
#define IOT_AHT21_STATUS_CALIBRATED 0x08U

#define IOT_AHT21_TEMP_MIN_C   (-40.0f)
#define IOT_AHT21_TEMP_MAX_C   85.0f
#define IOT_AHT21_HUM_MIN_PCT  0.0f
#define IOT_AHT21_HUM_MAX_PCT  100.0f

typedef struct {
    float temperature_c;
    float humidity_pct;
} iot_aht21_sample_t;

/*
 * CRC-8：多项式 0x31，初值 0xFF，覆盖帧内除末字节外的全部字节。
 * data 为 NULL 且 len 非 0 时返回 0。
 */
uint8_t iot_aht21_crc8(const uint8_t *data, size_t len);

/* 校验 7 字节测量帧：前 6 字节参与 CRC，末字节为 CRC。 */
bool iot_aht21_frame_crc_valid(
    const uint8_t frame[IOT_AHT21_FRAME_SIZE]);

/*
 * 解码并校验一帧 AHT20/AHT21 数据。
 * 失败时不修改 out，成功时 out 才发布温度/湿度。
 * 错误映射：忙/未校准 -> NOT_READY，CRC -> CRC，量程 -> RANGE。
 */
iot_sensor_error_t iot_aht21_decode_frame(
    const uint8_t frame[IOT_AHT21_FRAME_SIZE], iot_aht21_sample_t *out);

#ifdef __cplusplus
}
#endif
