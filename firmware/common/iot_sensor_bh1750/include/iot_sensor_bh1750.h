#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_BH1750_I2C_ADDR_DEFAULT 0x23U
#define IOT_BH1750_FRAME_SIZE       2U

#define IOT_BH1750_CMD_CONT_H       0x10U
#define IOT_BH1750_CMD_ONE_H        0x20U

#define IOT_BH1750_SCL_SPEED_DEFAULT    100000U
#define IOT_BH1750_TIMEOUT_MS_DEFAULT   100U
#define IOT_BH1750_TIMEOUT_MS_MAX       1000U
#define IOT_BH1750_CONVERSION_TIME_MS   180U

#define IOT_BH1750_RAW_SATURATED    0xFFFFU
#define IOT_BH1750_LUX_MAX          54612.5f

typedef struct {
    float lux;
    bool saturated;
} iot_bh1750_sample_t;

typedef enum {
    IOT_BH1750_MODE_CONTINUOUS_H = 0,
    IOT_BH1750_MODE_ONE_SHOT_H,
} iot_bh1750_mode_t;

typedef struct {
    iot_i2c_bus_t *bus;
    uint8_t address;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
    iot_bh1750_mode_t mode;
} iot_bh1750_config_t;

typedef struct iot_bh1750_device *iot_bh1750_handle_t;

/*
 * 把 16 位原始计数换算为照度：lux = raw / 1.2。
 * raw == 0xFFFF 表示传感器饱和，样本仍返回 OK，但 saturated=true。
 */
iot_sensor_error_t iot_bh1750_decode_raw(uint16_t raw,
                                         iot_bh1750_sample_t *out);

/* 解析 2 字节大端测量帧，再按 decode_raw 的规则换算。 */
iot_sensor_error_t iot_bh1750_decode_frame(
    const uint8_t frame[IOT_BH1750_FRAME_SIZE], iot_bh1750_sample_t *out);

/*
 * 初始化 BH1750 并注册到总线。address 为 0 时使用 0x23，
 * scl_speed_hz 为 0 时使用 100 kHz，timeout_ms 为 0 时使用 100 ms，
 * mode 默认连续 H 分辨率模式。
 *
 * BH1750 没有芯片 ID 寄存器，init 只能验证地址 ACK，不能识别接错的
 * 其他 I2C 芯片；这一点由接线检查和后续有效样本共同约束。
 */
esp_err_t iot_bh1750_init(const iot_bh1750_config_t *config,
                          iot_bh1750_handle_t *out);

/* 探测 7 位地址；成功只表示设备 ACK，不代表样本有效。 */
esp_err_t iot_bh1750_probe(iot_bh1750_handle_t handle);

/*
 * 触发一次测量：连续模式发送 0x10，one-shot 模式发送 0x20；
 * 等待 180 ms 后读取 2 字节大端帧。失败时不修改 out。
 * raw == 0xFFFF 仍返回 ESP_OK，但样本 saturated=true。
 */
esp_err_t iot_bh1750_read(iot_bh1750_handle_t handle,
                          iot_bh1750_sample_t *out);

/* 复位总线并重新探测；下一次 read 会重新发送测量命令。 */
esp_err_t iot_bh1750_recover(iot_bh1750_handle_t handle);

esp_err_t iot_bh1750_get_health(iot_bh1750_handle_t handle,
                                iot_driver_health_t *out);

/* 从总线移除设备并释放句柄；移除失败时保留句柄供重试。 */
esp_err_t iot_bh1750_deinit(iot_bh1750_handle_t handle);

#ifdef __cplusplus
}
#endif
