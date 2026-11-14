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

#define IOT_AHT21_I2C_ADDR_DEFAULT 0x38U
#define IOT_AHT21_FRAME_SIZE       7U

#define IOT_AHT21_SCL_SPEED_DEFAULT 100000U
#define IOT_AHT21_TIMEOUT_MS_DEFAULT 100U
#define IOT_AHT21_TIMEOUT_MS_MAX     1000U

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

typedef struct {
    iot_i2c_bus_t *bus;
    uint8_t address;
    uint32_t scl_speed_hz;
    uint32_t timeout_ms;
} iot_aht21_config_t;

typedef struct iot_aht21_device *iot_aht21_handle_t;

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

/*
 * 初始化 AHT20/AHT21 并注册到总线。address 为 0 时使用 0x38，
 * scl_speed_hz 为 0 时使用 100 kHz，timeout_ms 为 0 时使用 100 ms。
 * 初始化会发送软复位/校准命令并探测地址；任一步失败都会回滚设备注册。
 */
esp_err_t iot_aht21_init(const iot_aht21_config_t *config,
                         iot_aht21_handle_t *out);

/* 探测 7 位地址；成功只表示设备 ACK，不代表样本有效。 */
esp_err_t iot_aht21_probe(iot_aht21_handle_t handle);

/*
 * 触发一次测量并读取 7 字节帧。忙位最多重试 10 次（50 ms 间隔），
 * 未校准、CRC 错误或超量程返回对应错误且不发布样本。
 */
esp_err_t iot_aht21_read(iot_aht21_handle_t handle, iot_aht21_sample_t *out);

/* 复位总线、重新发送初始化命令并探测；不改变已注册的设备句柄。 */
esp_err_t iot_aht21_recover(iot_aht21_handle_t handle);

esp_err_t iot_aht21_get_health(iot_aht21_handle_t handle,
                               iot_driver_health_t *out);

/* 从总线移除设备并释放句柄；移除失败时保留句柄供重试。 */
esp_err_t iot_aht21_deinit(iot_aht21_handle_t handle);

#ifdef __cplusplus
}
#endif
