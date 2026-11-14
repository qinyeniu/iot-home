#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_BH1750_I2C_ADDR_DEFAULT 0x23U
#define IOT_BH1750_FRAME_SIZE       2U

#define IOT_BH1750_CMD_CONT_H       0x10U
#define IOT_BH1750_CMD_ONE_H        0x20U

#define IOT_BH1750_RAW_SATURATED    0xFFFFU
#define IOT_BH1750_LUX_MAX          54612.5f

typedef struct {
    float lux;
    bool saturated;
} iot_bh1750_sample_t;

/*
 * 把 16 位原始计数换算为照度：lux = raw / 1.2。
 * raw == 0xFFFF 表示传感器饱和，样本仍返回 OK，但 saturated=true。
 */
iot_sensor_error_t iot_bh1750_decode_raw(uint16_t raw,
                                         iot_bh1750_sample_t *out);

/* 解析 2 字节大端测量帧，再按 decode_raw 的规则换算。 */
iot_sensor_error_t iot_bh1750_decode_frame(
    const uint8_t frame[IOT_BH1750_FRAME_SIZE], iot_bh1750_sample_t *out);

#ifdef __cplusplus
}
#endif
